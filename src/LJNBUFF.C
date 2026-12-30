/***************************************************************************
 *                                                                         *
 *   LJNBUFF.C                                                             *
 *                                                                         *
 *   MajorMUD record caches.  The game keeps the records it uses most in   *
 *   memory instead of reading Btrieve for every look-up: rooms, items,    *
 *   active monsters, known monsters, spells, classes, races, shops,       *
 *   bankbooks, game messages and gangs each have a cache of fixed-size    *
 *   slots (sized by the ROOMBUF..GANGBUF options and allocated by         *
 *   allocate_buffers()), and every channel has one player record.  The    *
 *   get_xxx_data() functions find a record in its cache or load it from   *
 *   disk, the save_xxx_from_buffer() functions write changed records      *
 *   back (a few per cycle from the background routines, or everything at  *
 *   shutdown), and preload_and_generate_buffers() runs the start-up       *
 *   cycle, which counts the active monsters, resets the rooms and         *
 *   regenerates their permanent monsters, including the recovery after    *
 *   an abnormal shutdown (the sysop can start it again with               *
 *   reinitialize_buffers()).  The file also keeps the free list of        *
 *   text block buffers, lists a player's bankbooks and the top gangs,     *
 *   and has the sysop's cache statistics and active-monster dump.         *
 *   Nearly every other file reaches the game's records through it.        *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#ifndef GCWINNT
#include "plstuff.h"
#endif
#include "majormud.h"

/* states of the start-up cycle (initstate), shown by the sysop status */
#define INIT_START  0              /* not started: set up, then known      */
                                   /*   monsters                           */
#define INIT_KNOWN  1              /* counting active monsters per known   */
                                   /*   monster ("(Known Monsters)")       */
#define INIT_ROOMS  2              /* resetting rooms, regenerating their  */
                                   /*   monsters ("(Rooms)")               */
#define INIT_ACTIVE 3              /* checking the active monsters         */
                                   /*   ("(Active Monsters)")              */
#define INIT_DONE   4              /* cycle finished ("(Finished)")        */

/* caches swept by save_next_buffer(), in its order (savestage)        */
#define SAVE_ROOMS    0            /* rooms                                */
#define SAVE_ACTMONS  1            /* active monsters                      */
#define SAVE_KNOWN    2            /* known monsters                       */
#define SAVE_SPELLS   3            /* spells                               */
#define SAVE_CLASSES  4            /* classes                              */
#define SAVE_RACES    5            /* races                                */
#define SAVE_SHOPS    6            /* shops                                */
#define SAVE_BANKS    7            /* bankbooks                            */
#define SAVE_MSGS     8            /* game messages                        */
#define SAVE_GANGS    9            /* gangs                                */
#define SAVE_ITEMS    10           /* items (last; then the sweep ends)    */

/* limits of the start-up cycle and of the save routines               */
#define MAXACTMONS   40000L        /* most active monster numbers allowed  */
                                   /*   ("Please reset your WCCACMSR.DAT") */
#define MAXMISSROOMS 50            /* missing rooms in a row that end a    */
                                   /*   map                                */
#define MAXMISSMAPS  100           /* empty maps in a row that end the     */
                                   /*   room scan                          */
#define MINRATE      10            /* lowest records-per-kick rate         */
                                   /*   (INITRATE)                         */
#define MAXRATE      20000         /* highest records-per-kick rate        */
#define SLOWRATE     200           /* below this rate the cycle also       */
                                   /*   yields to the disk saves           */
#define NRESTOCK     200           /* shops checked for restocking at      */
                                   /*   start-up                           */
#define DEFMAXSAVE   200000L       /* save_buffers() limit when called     */
                                   /*   with 0 or less                     */
#define MAXPENDING   10            /* records waiting to be written back   */
                                   /*   (btvsaves) above which a slice     */
                                   /*   of a slow cycle ends early         */
#define NEXTSLICE    2             /* fast ticks until the next slice of   */
                                   /*   the cycle                          */
#define WAITCYCLE    4             /* fast ticks to wait for a system      */
                                   /*   cycle at a low rate                */
#define MAXBOOKS     30            /* bankbooks of one player that the     */
                                   /*   bankbook functions look at         */
#define MAXITEMNUM   50000L        /* highest item number reported by      */
                                   /*   get_last_item_number()             */
#define TOPGANGSCAN  200           /* gang records display_top_gangs()     */
                                   /*   looks at                           */
#define MONFREE      65535L        /* actmon.number of a freed (deleted)   */
                                   /*   monster slot                       */

/* key 0 of WCCBANKS (bankbooks), as the bankbook functions build it   */
struct bankkey {                   /* 34 bytes (setmem() size 0x22)        */
     char userid[30];              /*   owner's user-id                    */
     long bank;                    /*   bank's shop number                 */
};

/* record counters, one per cache (display_buffer_statistics())        */
STATIC int count_modified_rooms(void);
STATIC int count_modified_items(void);
STATIC int count_modified_monsters(void);
STATIC int count_modified_known_monsters(void);
STATIC int count_modified_spells(void);
STATIC int count_modified_classes(void);
STATIC int count_modified_races(void);
STATIC int count_modified_shops(void);
STATIC int count_modified_bankbooks(void);
STATIC int count_modified_messages(void);
STATIC int count_modified_gangs(void);

/*
The file's variables, in the order of its data segment (seg42:0000-0111;
the string literals follow at seg42:0112). The order and the initial
values are fixed by the bytes of the original.  Variables that other files
use are declared extern in majormud.h and have no "static" here.  Non-char
variables start on an even offset (BC 4.52 aligns them), so there are
unused gap bytes at seg42:0001, 00D3 and 00DB.
*/

static char initdone=0;            /* ds42:0000  1 = start-up cycle        */
                                   /*   finished; until then               */
                                   /*   reinitialize_buffers() only shows  */
                                   /*   the progress                       */
int btvsaves=0;                    /* ds42:0002  records written back by   */
                                   /*   the save_xxx_from_buffer()         */
                                   /*   functions since it was last reset. */
                                   /*   The start-up cycle zeroes it at    */
                                   /*   each slice and ends a slow slice   */
                                   /*   early when it passes MAXPENDING;   */
                                   /*   background_slow() (LJNBKGND)       */
                                   /*   raises or lowers the polling rate  */
                                   /*   by it, then zeroes it              */
static unsigned long statstart=0L; /* ds42:0004  hrtval() when the cache   */
                                   /*   statistics were last cleared       */
#ifdef GCWINNT
static void *playertile=NULL;      /* ds42:0008  alcblok() region of       */
#else
static void *playertile=NULL;      /* ds42:0008  alctile() region of       */
#endif
                                   /*   nterms player records, one per     */
                                   /*   channel (get_player())             */

#ifdef GCWINNT
/*
The eleven record caches.  Each one is an alcblok() region of (xxxbuf+1)
record slots plus its counters (struct bufcache in majormud.h); the slot
counts are the ROOMBUF..GANGBUF options in LJNGLOBL.C.
*/
#else
/*
The eleven record caches.  Each one is an alctile() region of (xxxbuf+1)
record slots plus its counters (struct bufcache in majormud.h); the slot
counts are the ROOMBUF..GANGBUF options in LJNGLOBL.C.
*/
#endif
static struct bufcache roomcache={NULL};
                                   /* ds42:000C  rooms (struct room)       */
static struct bufcache itemcache={NULL};
                                   /* ds42:001A  items (struct item)       */
static struct bufcache actmoncache={NULL};
                                   /* ds42:0028  active monsters (struct   */
                                   /*   actmon)                            */
struct bufcache knowncache={NULL}; /* ds42:0036  known monsters (struct    */
                                   /*   monster); also LJNUPDT             */
static struct bufcache spellcache={NULL};
                                   /* ds42:0044  spells (struct spell)     */
static struct bufcache classcache={NULL};
                                   /* ds42:0052  classes (struct class)    */
static struct bufcache racecache={NULL};
                                   /* ds42:0060  races (struct race)       */
static struct bufcache shopcache={NULL};
                                   /* ds42:006E  shops (struct shop)       */
struct bufcache bankcache={NULL};  /* ds42:007C  bankbooks (struct         */
                                   /*   bankbook); also LJNPRMPT           */
static struct bufcache msgcache={NULL};
                                   /* ds42:008A  game messages (struct     */
                                   /*   mudmsg)                            */
static struct bufcache gangcache={NULL};
                                   /* ds42:0098  gangs (struct gang)       */

/*
Progress of the start-up cycle (preload_and_generate_buffers()), kept
between its kicks.  The record cursors are copied to and from locals that
the code compares unsigned (10:10EE, 10:111E), hence unsigned long;
reinitialize_buffers() resets them to 1 and prints their low words in its
status line.
*/
static unsigned long curmap=1L;    /* ds42:00A6  map being scanned (state  */
                                   /*   INIT_ROOMS)                        */
static unsigned long curroom=1L;   /* ds42:00AA  room being scanned in     */
                                   /*   that map                           */
static unsigned long curactmon=1L; /* ds42:00AE  active monster being      */
                                   /*   checked (state INIT_ACTIVE)        */
static unsigned long curknown=1L;  /* ds42:00B2  known monster being       */
                                   /*   counted (state INIT_KNOWN)         */
static unsigned long maxactive=0L; /* ds42:00B6  last active monster       */
                                   /*   number in WCCACMSR, capped at      */
                                   /*   MAXACTMONS (unsigned compares at   */
                                   /*   10:0322)                           */
static unsigned long maxknown=0L;  /* ds42:00BA  last known monster number */
                                   /*   in WCCKNMSR (unsigned compares at  */
                                   /*   10:06AE)                           */
static unsigned long nrooms=0L;    /* ds42:00BE  rooms found so far        */
                                   /*   ("Rooms: %lu" in development mode) */
static unsigned long nmaps=0L;     /* ds42:00C2  maps found so far ("Maps: */
                                   /*   %lu")                              */
static int missrooms=0;            /* ds42:00C6  missing rooms in a row in */
                                   /*   this map; the map ends at          */
                                   /*   MAXMISSROOMS                       */
static int missmaps=0;             /* ds42:00C8  empty maps in a row; the  */
                                   /*   scan ends at MAXMISSMAPS           */
static int actcount=0;             /* ds42:00CA  active monsters counted   */
                                   /*   for the current known monster      */
                                   /*   (stored in its +0xA3 count)        */
static unsigned long actcursor=1L; /* ds42:00CC  active monster reached by */
                                   /*   that count; restarts at 1 for each */
                                   /*   known monster                      */
static char reinit=0;              /* ds42:00D0  1 = cycle started by      */
                                   /*   reinitialize_buffers(); it then    */
                                   /*   skips the cold-start reset of the  */
                                   /*   rooms' run-time fields (10:0BDE).  */
                                   /*   Never cleared                      */
static char initstate=INIT_START;  /* ds42:00D1  INIT_xxx state of the     */
                                   /*   cycle                              */
static char permfound=0;           /* ds42:00D2  the room's permanent      */
                                   /*   monster was found among the active */
                                   /*   monsters (state INIT_ROOMS)        */
static int actlistok=0;            /* ds42:00D4  set to 1 once             */
                                   /*   build_free_monster_list() has      */
                                   /*   succeeded, so that it is not run   */
                                   /*   again                              */
char recovering=0;                 /* ds42:00D6  1 = recovery mode         */
                                   /*   (abnormal shutdown detected, or    */
                                   /*   recovery requested by the sysop);  */
                                   /*   saved and briefly cleared around   */
                                   /*   the room fix-ups (10:0B13-0BDB),   */
                                   /*   cleared when the cycle finishes    */
                                   /*   (10:16E3)                          */
char needrecov=0;                  /* ds42:00D7  1 = a monster could not   */
                                   /*   be placed, so an offline recovery  */
                                   /*   is needed at shutdown (set in      */
                                   /*   LJNMONST, LJNGAME, LJNSUPP)        */
static int restocked=0;            /* ds42:00D8  1 = the NRESTOCK shops    */
                                   /*   have had their start-up restock    */
                                   /*   check                              */

/* background write-back (save_next_buffer())                          */
static char savestage=SAVE_ROOMS;  /* ds42:00DA  SAVE_xxx cache being      */
                                   /*   swept                              */
static int saveslot=0;             /* ds42:00DC  next slot of that cache   */
int savereqs=0;                    /* ds42:00DE  full sweeps still to do;  */
                                   /*   raised by                          */
                                   /*   background_save_buffers() in       */
                                   /*   LJNBKGND                           */

/*
"Last slot used" memory of each get_xxx_data() look-up: the slot of the
last record found or loaded, which the next load will not evict (-1 = none
yet). Each is used by its own function only, and they lie in the order of
those functions (10:3303 ... 10:53C6, then 10:5816), so in the original
they were most likely "static int" variables inside the functions
*(inferred)*. They are written here at file level, which gives the same
bytes; if they are moved into their functions, txtfree must stay a file-
level variable declared just before allocate_text_block(), because two
functions use it.
*/
static int lastroom=-1;            /* ds42:00E0  slot last used by         */
                                   /*   get_room_data()                    */
static int lastitem=-1;            /* ds42:00E2  slot last used by         */
                                   /*   get_item_data()                    */
static int lastactmon=-1;          /* ds42:00E4  slot last used by         */
                                   /*   get_monster_data()                 */
static int lastknown=-1;           /* ds42:00E6  slot last used by         */
                                   /*   get_known_monster_data()           */
static int lastspell=-1;           /* ds42:00E8  slot last used by         */
                                   /*   get_spell_data()                   */
static int lastclass=-1;           /* ds42:00EA  slot last used by         */
                                   /*   get_class_data()                   */
static int lastrace=-1;            /* ds42:00EC  slot last used by         */
                                   /*   get_race_data()                    */
static int lastshop=-1;            /* ds42:00EE  slot last used by         */
                                   /*   get_shop_data()                    */
static int lastbank=-1;            /* ds42:00F0  slot last used by         */
                                   /*   get_bankbook_data()                */
static int lastmsg=-1;             /* ds42:00F2  slot last used by         */
                                   /*   get_message_data()                 */
static struct txtnode *txtfree=NULL;
                                   /* ds42:00F4  free list of spare text-  */
                                   /*   block buffers                      */
                                   /*   (allocate_text_block(),            */
                                   /*   free_text_block())                 */
static int lastgang=-1;            /* ds42:00F8  slot last used by         */
                                   /*   get_gang_data()                    */

#ifdef GCWINNT
static int spareslots[12];         /* 12 zero words (24 bytes in the       */
                                   /*   16-bit DLL, 48 in this one) that   */
                                   /*   no code reads, writes or           */
#else
static char unk_0x0FA[24];         /* ds42:00FA  24 zero bytes that no     */
                                   /*   code in 1.11p reads, writes or     */
#endif
                                   /*   takes the address of; purpose      */
                                   /*   unknown                            */

/*
Tells the user on the current channel (usrnum) that a recovery is
running.  While recovering is set (after an abnormal shutdown was
detected, or when the sysop asked for SYSOP INITIALIZE ... RECOVER) the
start-up cycle rebuilds the rooms' monster lists, and generate_monster()
refuses to work, so some monsters do not come back until it has
finished.  Called from the input handler, ljngame_sttrou() in LJNGAME
(3:625C), as the player enters the game: right after the welcome text
and just before the game's polling routine is started (CONFIRMED by the
code around the call).
*/
void EXPORT
display_recovery_mode_status(void) /* note that a recovery is running      */
{
     if (recovering) {
          prf("Please note: Recovery mode in progress.  Some monsters may "
              "not regenerate.\r");
          tell_user(usrnum);
     }
}

/*
The sysop command SYSOP INITIALIZE {rate} [RECOVER] (cmd_sysop() in
LJNCMDB).  While a start-up cycle is still running, or when rate is
negative, it only shows how far the cycle has come: the cursors of the
last kick, the number of active and known monsters, the state, whether
it is a recovery and the rate.  Otherwise it starts the cycle again
from the beginning: it resets every cursor and counter of the start-up
cycle, takes the new rate (records handled per kick, clamped to
MINRATE..MAXRATE; 0 keeps the current INITRATE), turns recovery mode on
or off as asked, announces the restart on the console and to the sysop,
and has the kernel call preload_and_generate_buffers() after one
second.  A restarted cycle sets reinit, which keeps the rooms' run-time
fields (last kill, found hidden items, placed items, exit states) as
they are, presumably because players are in the game (inferred).  The
text goes to the sysop on the current channel (usrnum).
*/
void EXPORT
reinitialize_buffers(              /* restart or show the start-up cycle   */
int rate,                          /*   records per kick, 0 = keep, <0 =   */
                                   /*   only show the status               */
char recover)                      /*   1 = run in recovery mode           */
{
     if (!initdone || rate < 0) {
          /* a cycle is running (or only the status was asked for)         */
          if (rate > 0) {
               prf("You may not re-initialize during another "
                   "initialization cycle.\r");
          }
          /* the format has %d: only the low words of the cursors print    */
          prf("Last Cycle:  Map %d, Room %d, Monster %d, Known %d/%d\r",
              (int)curmap,(int)curroom,(int)curactmon,(int)curknown,
              (int)actcursor);
          prf("Active Monsters: %d, Known Monsters: %d\r",(int)maxactive,
              (int)maxknown);
          /* the state number and its name                                 */
          prf("State: %d %s ",initstate,initstate == INIT_DONE
              ? "(Finished)" : initstate == INIT_ACTIVE
              ? "(Active Monsters)" : initstate == INIT_ROOMS
              ? "(Rooms)" : initstate == INIT_KNOWN
              ? "(Known Monsters)" : "");
          if (recovering) {
               prf(" -- Recovery Mode");
          }
          prf(" (Rate %d)",initrate);
          prf("\r");
          tell_user(usrnum);
     }
     else {
          /* start the cycle again from the beginning                      */
          initdone=0;
          reinit=1;
          if (recover) {
               recovflag=1;
               recovering=1;
          }
          else {
               recovflag=0;
          }
          initstate=INIT_START;
          /* new rate, kept within MINRATE..MAXRATE                        */
          if (rate != 0) {
               initrate=rate;
          }
          if (initrate < MINRATE) {
               initrate=MINRATE;
          }
          if (initrate > MAXRATE) {
               initrate=MAXRATE;
          }
          /* every cursor back to the first record, every count to zero    */
          curmap=1L;
          curroom=1L;
          curactmon=1L;
          curknown=1L;
          maxactive=0L;
          maxknown=0L;
          nrooms=0L;
          nmaps=0L;
          missrooms=0;
          missmaps=0;
          /* tell the console and the sysop, then start the first kick     */
          shocst("MajorMUD Notice","Reinitialize Requested");
          prf("Reinitializing of MajorMUD started.\r");
          prf("Rate: %d   Recover Mode: %s\r",rate,recover ? "Yes" : "No");
          tell_user(usrnum);
          rtkick(1,preload_and_generate_buffers);
     }
}

/*
The start-up cycle.  It runs once when the module starts (the first
call comes from the module's init routine in LJNGAME) and again
whenever the sysop restarts it with reinitialize_buffers().  Because it
walks every known monster, every room of every map and every active
monster, which would stall the BBS if done in one go, it does a slice
of the work per call and then re-kicks itself through the module's own
timer, my_rtkick() (delays in fast ticks of about a second).  Each
record it handles counts one; when the count reaches the rate
(INITRATE, records per kick; half of it for the active monsters) it
saves its cursors in the file's variables and returns.  At a low rate
(below SLOWRATE) it also yields while more than MAXPENDING records are
waiting to be written back (btvsaves), and only works on a call that
follows a system cycle (bit 0 of cycflags, set by the module's
system-cycle routine), so that play goes on smoothly meanwhile.  At
MAXRATE there is no limit: the whole cycle runs in one call.

Every call first detects a recovery and, until they are known, finds
the last active and known monster numbers and builds the free list of
active monster numbers.  It keeps a running database update going, and
restocks the first NRESTOCK shops once per module run.  Then come the
states (initstate):
  INIT_START   once per cycle: check that a database update file
               exists, check development mode, choose the next state.
  INIT_KNOWN   (recovery only) count how many active monsters belong to
               each known monster and correct its "alive now" count.
  INIT_ROOMS   walk every room of every map (a map ends after
               MAXMISSROOMS missing rooms in a row, the scan after
               MAXMISSMAPS empty maps in a row): reset the run-time
               fields, check the room's monster list (recovery), find or
               regenerate its specific monster, generate the lair
               monsters, put the placed items back, reset the doors,
               traps, hidden exits and timed exits.
  INIT_ACTIVE  walk every active monster: (recovery) put it back into
               its room's monster list, and copy the values of its known
               monster record that may have changed.
  INIT_DONE    finished: announce it and start the background saves.

The states follow each other within one call while the slice lasts
(at a low rate the rooms start on a new kick).  Records are changed in
their caches and marked as changed; the background saves write them
back later.

Notes on the original code: the cursors of the active monster loops are
passed to get_monster_data() cut to 16 bits (see the (sic) comments);
roomfound and mapmissed are set only at the start of a map, so after a
kick that stopped in the middle of a map they hold whatever the stack
held; and the order and form of some statements (the goto into the
rooms state, the case lists of the exit switch) are the ones that give
the original's code.
*/
void EXPORT
preload_and_generate_buffers(void) /* start-up cycle, one slice per kick   */
{
     unsigned long cur;            /* known monster, room or active mon.   */
     unsigned long mapcur;         /* map being scanned (INIT_ROOMS)       */
     unsigned long actcur;         /* active monster of an inner search    */
     struct room *rm;              /* the room being reset                 */
     struct room *ctl;             /* its controlling room (INIT_ACTIVE)   */
     int i;                        /* slot or exit index                   */
     char roomfound;               /* this map has at least one room       */
     char mapmissed;               /* this map was counted as empty        */
     char found;                   /* placed item is already in the room   */
     struct actmon *mon;           /* active monster being looked at       */
     struct monster *kmon;         /* known monster being looked at        */
     long count;                   /* records handled in this slice        */
     char saverecov;               /* recovering, kept while generating    */
     int k;                        /* shop number for the restock          */
#ifdef GCWINNT
     ctl=NULL;
#else

#endif
     /* the cycle has already finished: nothing to do                      */
     if (initstate == INIT_DONE) {
          return;
     }
     /* at a low rate, wait for a kick that follows a system cycle         */
     if (!(cycflags&1) && initrate < SLOWRATE) {
          /* try again in WAITCYCLE (4) fast ticks                         */
          my_rtkick(WAITCYCLE,preload_and_generate_buffers);
          return;
     }
     cycflags&=~1;                 /* this system cycle is used up         */
     /* a new slice: nothing handled yet; show the channel as starting up  */
     count=0L;
     update_sysop_status(UST_STARTUP);
     /* a recovery was asked for (abnormal shutdown detected at start-up,  */
     /*   or SYSOP INITIALIZE ... RECOVER): this cycle is a recovery       */
     if (recovflag && initstate == INIT_START) {
          recovering=1;
          shocst("MajorMUD - Recovery Mode",
                 "Detected Abnormal system shutdown");
     }
     /* count the records written back during this slice from zero        */
     btvsaves=0;
     /* find the highest active monster number, at most MAXACTMONS         */
     if (maxactive == 0L) {
          maxactive=get_last_active_monster_number();
          /* (the long is printed with %d: the activity log shows the low  */
          /*   16 bits only)                                               */
#ifdef GCWINNT
          MMLog("Max Active: %d\n",maxactive);
#else
          mmlog("Max Active: %d\n",maxactive);
#endif
          if (maxactive > MAXACTMONS) {
               /* too many: use only the first MAXACTMONS and tell the     */
               /*   sysop to reset the active monster file                 */
               maxactive=MAXACTMONS;
#ifdef GCWINNT
               shocst("MajorMUD - Warning",
                      spr("Please reset your %s","WCCACMS2.DAT"));
#else
               shocst("MajorMUD - Warning",
                      spr("Please reset your %s","WCCACMSR.DAT"));
#endif
          }
     }
     /* build the list of free active monster numbers (once)               */
     if (maxactive != 0L && !actlistok) {
          if (build_free_monster_list(maxactive) != 0) {
               /* it failed: warn, and try again on the next slice         */
#ifdef GCWINNT
               shocst("MajorMUD - Warning Unable to build the active list",
                      spr("Please reset your %s","WCCACMS2.DAT"));
#else
               shocst("MajorMUD - Warning Unable to build the active list",
                      spr("Please reset your %s","WCCACMSR.DAT"));
#endif
          }
          else {
               actlistok=1;
          }
     }
     /* find the highest known monster number                              */
     if (maxknown == 0L) {
          maxknown=get_last_known_monster_number();
     }
     /*
     State INIT_START: the checks made once per cycle, before the first
     record is touched.
     */
     if (initstate == INIT_START) {
          /* a database update file must exist, here or in the data path   */
          /*   (datapath is an spr() format that adds the directory)       */
#ifdef GCWINNT
          if (!check_begin_updating("wccupda2.dat")) {
               if (!check_begin_updating(spr(datapath,"wccupda2.dat"))) {
#else
          if (!check_begin_updating("wccupdat.dat")) {
               if (!check_begin_updating(spr(datapath,"wccupdat.dat"))) {
#endif
                    /* without it nobody may play                          */
                    licusers=0;
                    maxingame=0;
                    shocst("MajorMUD - Error",
                           "No database update found - Game not started");
               }
          }
          /* development mode needs the file DREAMUDS.WCC                  */
          if (devmode) {
               char name[13];      /* "DREAMUDS.WCC"                       */
#ifndef GCWINNT

#endif
               /*
               The name is built a character at a time, so that it does
               not appear as a string in the DLL (inferred purpose).
               */
               name[0]='D';
               name[1]='R';
               name[2]='E';
               name[3]='A';
               name[4]='M';
               name[5]='U';
               name[6]='D';
               name[7]='S';
               name[8]='.';
               name[9]='W';
               name[10]='C';
               name[11]='C';
               name[12]='\0';
               if (access(name,0) != 0) {
                    /* the file is missing: development mode off           */
                    devmode=0;
               }
          }
          /* a recovery first recounts the known monsters                  */
          if (recovflag) {
               initstate=INIT_KNOWN;
          }
          else {
               initstate=INIT_ROOMS;
          }
     }
     /* a database update is in progress                                   */
     if (upddbopen) {
          if (dbcorrupt) {
               /* the database is corrupt: run the update to the end now   */
               /*   to repair it, then write every cache back              */
               shocst("MajorMUD - Corruption Please wait",
                      "Corrupt database detected - attempting to fix");
               while (upddbopen) {
                    automatic_update_polling_routine();
               }
               save_buffers(0);
          }
          else {
               /* otherwise let it go on at its normal polling pace        */
               pace_automatic_update(pollrate);
          }
     }
     /* restock the first NRESTOCK shops once                              */
     if (!restocked) {
          /* (shop numbers 0 to NRESTOCK-1)                                */
          for (k=0 ; k < NRESTOCK ; k++) {
               check_initiate_restocking(k);
          }
          restocked=1;
     }
     if (initstate == INIT_KNOWN) {
          /*
          State INIT_KNOWN (recovery only): recount the active monsters
          of each known monster.  For every known monster with a limit
          on how many may be alive at once, walk all active monsters,
          count those that belong to it, and store the true count in
          its "alive now" field.  Each known monster and each active
          monster looked at counts one record of the slice.
          */
          for (cur=curknown ; cur <= maxknown ; cur++) {
               /*
               The slice check used in every loop of the cycle: one
               more record; stop when INITRATE records have been
               handled (never at MAXRATE), or, at a low rate, when more
               than MAXPENDING (10) records are waiting to be written
               back.
               */
               count++;
               if (initrate != MAXRATE
                && (count >= initrate || (btvsaves > MAXPENDING
                 && initrate < SLOWRATE))) {
                    /* slice done: continue here on the next kick          */
                    curknown=cur;
                    my_rtkick(NEXTSLICE,preload_and_generate_buffers);
                    update_sysop_status(UST_IDLE);
                    return;
               }
               /* only known monsters with an "alive at once" limit        */
               kmon=get_known_monster_data(cur);
               if (kmon != NULL && kmon->maxalive != 0) {
                    /* count its active monsters (actcursor resumes a      */
                    /*   count that a slice cut short)                     */
                    for (actcur=actcursor ; actcur <= maxactive ; actcur++) {
                         count++;
                         if (initrate != MAXRATE
                          && (count >= initrate || (btvsaves > MAXPENDING
                           && initrate < SLOWRATE))) {
                              /* slice done in the middle of the count     */
                              curknown=cur;
                              actcursor=actcur;
                              my_rtkick(NEXTSLICE,
                                        preload_and_generate_buffers);
                              update_sysop_status(UST_IDLE);
                              return;
                         }
                         /* (sic) the number is cut to 16 bits, then       */
                         /*   sign-extended                                */
                         mon=get_monster_data((int)actcur);
                         if (mon != NULL && mon->knownnum == cur) {
                              actcount++;
                         }
                    }
                    /* store the true count                                */
                    if (kmon->curalive != actcount) {
                         kmon->curalive=actcount;
                         kmon->dirty=1;
                    }
                    /* the next known monster counts from the start        */
                    actcount=0;
                    actcursor=1L;
               }
          }
          /* all known monsters checked: on to the rooms                   */
          shocst("MajorMUD - Recovery Mode","Known Monsters checked");
          initstate=INIT_ROOMS;
          /* a slow cycle starts the rooms on the next kick, a fast one    */
          /*   goes straight on                                            */
          if (initrate < SLOWRATE) {
               my_rtkick(NEXTSLICE,preload_and_generate_buffers);
               update_sysop_status(UST_IDLE);
               return;
          }
          goto rooms;
     }
     /*
     State INIT_ROOMS: walk the rooms of every map, map 1 room 1 first.
     There is no list of the maps or rooms, so the numbers are simply
     tried in turn: a map ends after MAXMISSROOMS missing rooms in a row,
     and the scan ends after MAXMISSMAPS maps in a row without a room.
     */
     if (initstate == INIT_ROOMS) {
rooms:
          /* a new scan of the maps starts with no empty maps              */
          if (curmap == 1L) {
               missmaps=0;
          }
          /* (0x7FFFFFFF, the largest long, is no real limit)              */
          for (mapcur=curmap ; missmaps < MAXMISSMAPS
            && mapcur <= 0x7FFFFFFFL ; mapcur++) {
               if (curroom == 1L) {
                    /* first room of a new map                             */
                    missrooms=0;
                    roomfound=0;
                    mapmissed=0;
                    nmaps++;
               }
               /*
               (sic) roomfound and mapmissed are set only above, at the
               first room of a map; when a slice resumes in the middle
               of a map they are left uninitialised.
               */
               for (cur=curroom ; missrooms < MAXMISSROOMS
                 && cur <= 0x7FFFFFFFL ; cur++) {
                    /* the slice check (see INIT_KNOWN)                    */
                    count++;
                    if (initrate != MAXRATE
                     && (count >= initrate || (btvsaves > MAXPENDING
                      && initrate < SLOWRATE))) {
                         /* slice done: continue at this room              */
                         curroom=cur;
                         curmap=mapcur;
                         my_rtkick(NEXTSLICE,preload_and_generate_buffers);
                         update_sysop_status(UST_IDLE);
                         return;
                    }
                    rm=get_room_data(cur,mapcur);
                    if (rm != NULL) {
                         /* a room: count it                               */
                         roomfound=1;
                         nrooms++;
                         /* the area monster count cannot be negative      */
                         if (rm->areacount < 0) {
                              rm->areacount=0;
                              rm->changed=1;
                         }
                         if (recovflag == 1) {
                              /*
                              Recovery: drop every monster in the room's
                              list that does not exist or is not in this
                              room, and start the counts of generated
                              monsters again from zero (INIT_ACTIVE
                              counts them again).
                              */
                              for (i=0 ; i < NROOMMONS ; i++) {
                                   if (rm->monsters[i] != 0L) {
                                        mon=get_monster_data(rm->monsters[i]);
#ifdef GCWINNT
                                        if (mon != NULL) {
                                             if (mon->room != rm->roomnum
                                             || mon->map != rm->mapnum) {
                                                  rm->monsters[i]=0L;
                                                  rm->changed=1;
                                             }
                                        }
                                        else {
#else
                                        if (mon == NULL
                                         || mon->room != rm->roomnum
                                         || mon->map != rm->mapnum) {
#endif
                                             rm->monsters[i]=0L;
                                             rm->changed=1;
                                        }
                                   }
                              }
                              if (rm->nummonsters != 0) {
                                   rm->changed=1;
                                   rm->nummonsters=0;
                              }
                              if (rm->areacount != 0) {
                                   rm->changed=1;
                                   rm->areacount=0;
                              }
                         }
                         /* no specific monster: it cannot be alive        */
                         if ((rm->flags&RF_SPECALIVE) && rm->specmon == 0L) {
                              rm->changed=1;
                              rm->flags&=~RF_SPECALIVE;
                         }
                         /*
                         The room's specific monster (a known monster
                         number; typically a boss that lives here,
                         inferred): make sure it is alive, and in a
                         recovery that only one copy of it is.
                         */
                         if (rm->specmon != 0L) {
                              if (rm->flags&RF_SPECALIVE) {
                                   /*
                                   The room says its specific monster is
                                   alive: look for it among the active
                                   monsters (that known monster, generated
                                   in this room of this map).  Normally the
                                   search stops at the first copy; in a
                                   recovery the whole list is searched and
                                   every further copy is killed.
                                   */
                                   for (actcur=actcursor ; (recovflag
                                     || !permfound)
                                     && actcur <= maxactive ; actcur++) {
                                        /* the slice check                 */
                                        count++;
                                        if (initrate != MAXRATE
                                         && (count >= initrate
                                         || (btvsaves > MAXPENDING
                                         && initrate < SLOWRATE))) {
                                             /* slice done in the search   */
                                             curroom=cur;
                                             curmap=mapcur;
                                             actcursor=actcur;
                                             my_rtkick(NEXTSLICE,
                                                preload_and_generate_buffers);
                                             update_sysop_status(UST_IDLE);
                                             return;
                                        }
                                        /* (sic) cut to 16 bits, as above  */
                                        mon=get_monster_data((int)actcur);
                                        if (mon != NULL
                                         && mon->knownnum == rm->specmon
                                         && mon->map == rm->mapnum
                                         && mon->genroom == rm->roomnum) {
                                             if (permfound) {
                                                  /* a duplicate: kill it  */
                                                  mon->hp=-1;
                                                  check_kill_monster(mon,-1);
                                                  rm=get_room_data(cur,
                                                                   mapcur);
                                                  /*
                                                  (sic) The room is read
                                                  again (the kill may have
                                                  evicted it from the
                                                  cache).  If it is gone
                                                  the search goes on with
                                                  rm NULL, and the next
                                                  match test reads
                                                  through it.
                                                  */
                                                  if (rm == NULL) {
                                                       continue;
                                                  }
                                             }
                                             /* (the first copy is kept) */
                                             permfound=1;
                                        }
                                   }
                                   /* the next search starts from the top  */
                                   actcursor=1L;
                                   /* a slow recovery ends the slice after */
                                   /*   the next record (a full search is  */
                                   /*   long)                              */
                                   if (recovflag && initrate < SLOWRATE) {
                                        count=initrate-1;
                                   }
                                   /* not found: it is not alive after all */
                                   if (!permfound) {
                                        rm->changed=1;
                                        rm->flags&=~RF_SPECALIVE;
                                   }
                                   permfound=0;
                              }
                              /*
                              Not alive: generate it now (generation type
                              0, at any level 0..0x7FFF, owned by nobody
                              (-1), not as an ally, spawn rules not
                              forced).  generate_monster() refuses to
                              work while recovering is set, so the flag
                              is cleared for the call.
                              */
                              if (!(rm->flags&RF_SPECALIVE)) {
                                   saverecov=recovering;
                                   recovering=0;
                                   generate_monster(rm->roomnum,rm->mapnum,
                                                    0,rm->specmon,0,0x7FFF,
                                                    -1,0,0);
                                   recovering=saverecov;
                              }
                         }
                         /*
                         Lairs and shops get their monsters now: the
                         room's monster group, monster and level range
                         are generated until generate_monster() fails
                         (room full) or 16 have been made.
                         */
                         if (rm->type == ROOM_LAIR || rm->type == ROOM_SHOP) {
                              int gen;     /* monsters generated - 1       */
#ifndef GCWINNT

#endif
                              gen=0;
                              saverecov=recovering;
                              recovering=0;
                              while (generate_monster(rm->roomnum,rm->mapnum,
                                                      rm->mongroup,
                                                      rm->genmonster,
                                                      rm->minlevel,
                                                      rm->maxlevel,-1,0,
                                                      0) != 0L
                                     && gen < 15) {
                                   gen++;
                              }
                              recovering=saverecov;
                         }
                         /*
                         A cold start (not a sysop restart): reset the
                         room's run-time state, put its placed items back
                         and reset its exits.
                         */
                         if (!reinit) {
                              /* no recent kill, no hidden item found yet  */
                              if (rm->lastkill != 0) {
                                   rm->changed=1;
                                   rm->lastkill=0;
                              }
                              if (rm->foundmask != 0L || rm->searchers != 0) {
                                   rm->changed=1;
                                   rm->foundmask=0L;
                                   rm->searchers=0;
                              }
                              /*
                              Put back the placed items (the room's fixed
                              items) that are no longer lying here,
                              visible or hidden.
                              */
                              for (i=0 ; i < NPLACED ; i++) {
                                   if (rm->placed[i] != 0L) {
                                        struct item *itm;  /* its record   */
                                        int j;     /* room item slot       */
#ifndef GCWINNT

#endif
                                        /* is it among the visible items?  */
                                        found=0;
                                        for (j=0 ; j < NROOMITEMS ; j++) {
                                             if (rm->items[j]
                                              == rm->placed[i]) {
                                                  found=1;
                                             }
                                        }
                                        /* or among the hidden items?      */
                                        if (!found) {
                                             for (j=0 ; j < NHIDITEMS ; j++) {
                                                  if (rm->hiditems[j]
                                                   == rm->placed[i]) {
                                                       found=1;
                                                  }
                                             }
                                        }
                                        /*
                                        Gone: add a new copy with the
                                        item's normal charges.  It lies
                                        in view when the item has the
                                        "Visible Placed Item" ability
                                        or can be picked up; any other
                                        item is put back hidden.
                                        */
                                        if (!found) {
                                             itm=get_item_data(rm->placed[i]);
                                             if (itm != NULL) {
                                                  if (item_has_ability(
                                                       ABL_VISIBLEPLACED,0L,
                                                       itm)) {
                                                       add_item_to_room(
                                                          rm->roomnum,
                                                          rm->mapnum,
                                                          rm->placed[i],0,
                                                          itm->charges);
                                                  }
                                                  else {
                                                       add_item_to_room(
                                                          rm->roomnum,
                                                          rm->mapnum,
                                                          rm->placed[i],
                                                          itm->gettable
                                                          ? 0 : 1,
                                                          itm->charges);
                                                  }
                                             }
                                        }
                                   }
                              }
                              /*
                              Reset the exits to their start state.  The
                              exit types listed first (and the newer
                              ones from EXIT_TICKET on, through default)
                              have no state to reset.
                              */
                              for (i=0 ; i < NDIRS ; i++) {
                                   if (rm->exits[i] != 0L) {
                                        switch (rm->exittypes[i]) {
                                        case EXIT_NORMAL:
                                        case EXIT_SPELL:
                                        case EXIT_ITEM:
                                        case EXIT_TOLL:
                                        case EXIT_ACTION:
                                        case EXIT_MAPCHANGE:
                                        case EXIT_TEXT:
                                        case EXIT_REMOTE:
                                        case EXIT_CLASS:
                                        case EXIT_RACE:
                                        case EXIT_LEVEL:
                                        default:
                                             break;
                                        case EXIT_KEY:
                                             /* locked again (a locked key */
                                             /*   exit has exitpar2s 2, as  */
                                             /*   in LJNEXITS)             */
                                             if (rm->exitpar2s[i] != 2) {
                                                  rm->exitpar2s[i]=2;
                                                  rm->changed=1;
                                             }
                                             break;
                                        case EXIT_TRAP:
                                        case EXIT_SPELLTRAP:
                                             /*
                                             Trap state exitpar2s: 1 goes
                                             back to 0 and 4 back to 3
                                             (what the values mean is not
                                             established; 2 is the trap's
                                             hidden state, see
                                             secret_visible_exit() in
                                             LJNDISP).  The other values
                                             stay as they are.
                                             */
                                             switch (rm->exitpar2s[i]) {
                                             case 0:
                                             case 2:
                                             case 3:
                                             default:
                                                  break;
                                             case 1:
                                                  rm->exitpar2s[i]=0;
                                                  rm->changed=1;
                                                  break;
                                             case 4:
                                                  rm->exitpar2s[i]=3;
                                                  rm->changed=1;
                                             }
                                             break;
                                        case EXIT_TIMED:
                                             /* start its timer: put it on */
                                             /*   the timed exit list      */
                                             add_exit_to_list(rm->roomnum,
                                                rm->mapnum,i,rm->exitpar2s[i]);
                                             break;
                                        case EXIT_HIDDEN:
                                             /*
                                             A hidden exit found by a
                                             search is hidden again.
                                             One that was visible but
                                             blocked gets all its blocks
                                             back: exitpar2s = +-n (n =
                                             1..10) sets the flags
                                             EXF_BLOCKED1 to
                                             EXF_BLOCKEDn together,
                                             i.e. 0x0010, 0x0030,
                                             0x0070 ... 0x3FF0 (the
                                             values are written as
                                             numbers here).
                                             */
                                             if (rm->exitpar1s[i]
                                                 &EXF_VISSEARCHED) {
                                                  rm->changed=1;
                                                  rm->exitpar1s[i]=
                                                     EXF_NEEDSEARCH;
                                             }
#ifdef GCWINNT
                                             else if (rm->exitpar1s[i]
                                                 &EXF_VISBLOCKED) {
#else
                                             else if (rm->exitpar1s[i]
                                                      &EXF_VISBLOCKED) {
#endif
                                                  switch (rm->exitpar2s[i]) {
                                                  case 0:
                                                  default:
                                                       break;
                                                  case -1:
                                                  case 1:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x0010;
                                                       break;
                                                  case -2:
                                                  case 2:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x0030;
                                                       break;
                                                  case -3:
                                                  case 3:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x0070;
                                                       break;
                                                  case -4:
                                                  case 4:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x00F0;
                                                       break;
                                                  case -5:
                                                  case 5:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x01F0;
                                                       break;
                                                  case -6:
                                                  case 6:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x03F0;
                                                       break;
                                                  case -7:
                                                  case 7:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x07F0;
                                                       break;
                                                  case -8:
                                                  case 8:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x0FF0;
                                                       break;
                                                  case -9:
                                                  case 9:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x1FF0;
                                                       break;
                                                  case -10:
                                                  case 10:
                                                       rm->changed=1;
                                                       rm->exitpar1s[i]=
                                                          0x3FF0;
                                                  }
                                             }
                                             break;
                                        case EXIT_DOOR:
                                             /* locked again (exitpar1s 2, */
                                             /*   the state LJNEXITS sets  */
                                             /*   when it relocks a door)  */
                                             if (rm->exitpar1s[i] != 2L) {
                                                  rm->exitpar1s[i]=2L;
                                                  rm->changed=1;
                                             }
                                             break;
                                        case EXIT_GATE:
                                             /* locked again, like a door  */
                                             if (rm->exitpar1s[i] != 2L) {
                                                  rm->exitpar1s[i]=2L;
                                                  rm->changed=1;
                                             }
                                             break;
                                        }
                                   }
                              }
                         }
                    }
                    else {
                         /*
                         A missing room.  The first one in a map that has
                         had no room yet counts the map as empty (and
                         takes it out of the map count again).
                         */
                         missrooms++;
                         if (!roomfound && !mapmissed) {
                              missmaps++;
                              nmaps--;
                              mapmissed=1;
                         }
                    }
               }
               /* the next map starts at its room 1                        */
               curroom=1L;
          }
          /* the room scan is finished: report it                          */
          if (devmode) {
               shocst("Room Counts",spr("Rooms: %lu, Maps: %lu",nrooms,
                                        nmaps));
          }
          else if (recovflag) {
               shocst("MajorMUD - Recovery Mode","Rooms processed");
          }
          /* the active monsters get only half a slice; this one has just  */
          /*   two records left                                            */
          count=initrate/2-2;
          initstate=INIT_ACTIVE;
     }
     if (initstate == INIT_ACTIVE) {
          /*
          State INIT_ACTIVE: walk the active monsters, half a slice (rate
          / 2 records) per kick; at a low rate the slice also ends when
          more than MAXPENDING/2 (5) records are waiting to be written
          back.
          */
          for (cur=curactmon ; cur <= maxactive ; cur++) {
               /* the slice check, with half the rate                      */
               count++;
               if (initrate != MAXRATE
                && (count > initrate/2 || (btvsaves > MAXPENDING/2
                 && initrate < SLOWRATE))) {
                    /* slice done: continue here on the next kick (here    */
                    /*   the status is set before the kick)                */
                    curactmon=cur;
                    update_sysop_status(UST_IDLE);
                    my_rtkick(NEXTSLICE,preload_and_generate_buffers);
                    return;
               }
               /* (sic) the number is cut to 16 bits, then sign-extended   */
               mon=get_monster_data((int)cur);
               if (mon != NULL) {
                    if (recovflag == 1) {
                         /*
                         Recovery: make sure the monster is in its room's
                         monster list.  When its room has no free slot,
                         it is moved back to the room where it was
                         generated and that room is tried.  Once it is
                         listed, it is counted in its generating room
                         (and that room's controlling room).
                         */
#ifdef GCWINNT
                         char listed;
                         int slot;
relocate:
                         rm=get_room_data(mon->room,mon->map);
                         if (rm != NULL) {
#else
                         for (;;) {
                              char listed; /* it is in the room's list     */
                              int slot;    /* first free slot, -1 = none   */

                              rm=get_room_data(mon->room,mon->map);
                              if (rm == NULL) {
                                   break;
                              }
                              /* look for it, and for a free slot          */
#endif
                              listed=0;
                              slot=-1;
                              for (i=0 ; !listed && i < NROOMMONS ; i++) {
                                   if (rm->monsters[i] == mon->number) {
                                        listed=1;
                                   }
#ifdef GCWINNT
                                   else if (rm->monsters[i] == 0L
                                    && slot == -1) {
#else
                                   else if (rm->monsters[i] == 0L
                                         && slot == -1) {
#endif
                                        slot=i;
                                   }
                              }
                              /* missing: put it into the free slot        */
                              if (!listed && slot != -1) {
                                   rm->changed=1;
                                   rm->monsters[slot]=mon->number;
                                   listed=1;
                              }
                              if (!listed) {
                                   /* the room is full: give up if this    */
                                   /*   already is its generating room,    */
                                   /*   else move it there and try again   */
#ifdef GCWINNT
                                   if (mon->room != mon->genroom) {
                                        mon->dirty=1;
                                        mon->room=mon->genroom;
                                        goto relocate;
#else
                                   if (mon->room == mon->genroom) {
                                        break;
#endif
                                   }
#ifndef GCWINNT
                                   mon->dirty=1;
                                   mon->room=mon->genroom;
#endif
                              }
                              else {
                                   /*
                                   Count it among the monsters generated
                                   in its generating room (unless it is
                                   that room's specific monster), and
                                   among the area monsters of the room
                                   that controls it.  (sic) The
                                   generating room is not checked for
                                   NULL.
                                   */
                                   rm=get_room_data(mon->genroom,mon->map);
                                   if (mon->knownnum != rm->specmon) {
                                        rm->changed=1;
                                        rm->nummonsters++;
                                        if (rm->ctlroom != 0L) {
                                             ctl=get_room_data(rm->ctlroom,
                                                               mon->map);
                                             if (ctl != NULL) {
                                                  ctl->changed=1;
                                                  ctl->areacount++;
                                             }
                                        }
                                   }
#ifndef GCWINNT
                                   break;
#endif
                              }
                         }
                    }
                    /* a monster record without a name gets the name       */
                    /*   "killme" (used nowhere else in the DLL)           */
                    if (mon->name[0] == '\0') {
                         strcpy(mon->name,"killme");
                         mon->dirty=1;
                    }
                    /* after a restart it is not fighting anybody          */
                    if (mon->target != -1) {
                         mon->target=-1;
                         mon->dirty=1;
                    }
                    /*
                    Copy the values that come from the known monster
                    record, in case the sysop has edited it: hit points,
                    energy, alignment, follow chance, regeneration,
                    experience, generation type, the three unidentified
                    fields and the group role.  Only real changes mark
                    the record as changed.
                    */
                    kmon=get_known_monster_data(mon->knownnum);
                    if (kmon != NULL) {
                         if (mon->maxhp != kmon->maxhp) {
                              mon->maxhp=kmon->maxhp;
                              mon->dirty=1;
                         }
                         if (mon->maxenergy != kmon->energy) {
                              mon->maxenergy=kmon->energy;
                              mon->dirty=1;
                         }
                         if (mon->alignment != kmon->alignment) {
                              mon->alignment=kmon->alignment;
                              mon->dirty=1;
                         }
                         if (mon->followpct != kmon->followpct) {
                              mon->followpct=kmon->followpct;
                              mon->dirty=1;
                         }
                         if (mon->hpregen != kmon->hpregen) {
                              mon->hpregen=kmon->hpregen;
                              mon->dirty=1;
                         }
                         if (mon->exp != kmon->exp) {
                              mon->exp=kmon->exp;
                              mon->dirty=1;
                         }
                         if (mon->montype != kmon->montype) {
                              mon->montype=kmon->montype;
                              mon->dirty=1;
                         }
#ifdef GCWINNT
                         if (mon->spareeff1 != kmon->spareeff1) {
                              mon->spareeff1=kmon->spareeff1;
#else
                         if (mon->unk_0x12C != kmon->unk_0x19F) {
                              mon->unk_0x12C=kmon->unk_0x19F;
#endif
                              mon->dirty=1;
                         }
#ifdef GCWINNT
                         if (mon->spareeff2 != kmon->spareeff2) {
                              mon->spareeff2=kmon->spareeff2;
#else
                         if (mon->unk_0x12E != kmon->unk_0x1A1) {
                              mon->unk_0x12E=kmon->unk_0x1A1;
#endif
                              mon->dirty=1;
                         }
#ifdef GCWINNT
                         if (mon->spareeff3 != kmon->spareeff3) {
                              mon->spareeff3=kmon->spareeff3;
#else
                         if (mon->unk_0x130 != kmon->unk_0x1A3) {
                              mon->unk_0x130=kmon->unk_0x1A3;
#endif
                              mon->dirty=1;
                         }
#ifdef GCWINNT
                         if (mon->spareeff4 != kmon->spareeff4) {
                              mon->spareeff4=kmon->spareeff4;
#else
                         if (mon->unk_0x131 != kmon->unk_0x1A4) {
                              mon->unk_0x131=kmon->unk_0x1A4;
#endif
                              mon->dirty=1;
                         }
                         if (mon->grouprole != kmon->grouprole) {
                              mon->grouprole=kmon->grouprole;
                              mon->dirty=1;
                         }
                    }
               }
          }
     }
     /* the cycle is finished; a recovery tells everybody in the game      */
     initdone=1;
     initstate=INIT_DONE;
     if (recovering) {
          prf("Recovery mode has now completed.\r");
          tell_game(-1,TGM_ALL,TELL_PROMPT,TELL_NOCOLOR);
     }
     recovering=0;
     shocst("MajorMUD Initialized","Maps updated");
     /* from now on the caches are written back in the background, every  */
     /*   secbuff fast ticks                                               */
     my_rtkick(secbuff,background_save_buffers);
     update_sysop_status(UST_IDLE);
}

/*
Returns the highest item number in the item file WCCITEMS, capped at
MAXITEMNUM (50000).  The last record by key 0 (the item number) is read
with the Btrieve "get highest" operation; an empty file gives 0.  Callers
use the result as the upper end of a scan over all item numbers: the
item name search get_item_from_name() (LJNUTIL), the sysop's list of all
items (LJNDISP) and the limited-item refresh (LJNUPDT).  The cap keeps
those scans bounded *(inferred)*; item numbers above MAXITEMNUM are never
visited.
*/
unsigned long EXPORT
get_last_item_number(void)         /* highest item number, at most 50000   */
{
     unsigned long last=0L;
     struct item itm;

     /* read the last item record by key 0 and take its number            */
#ifdef GCWINNT
     dfaSetBlk(itembb);
     if (dfaAcqHI(&itm,0)) {
#else
     setbtv(itembb);
     if (ahibtv(&itm,0)) {
#endif
          /* read the same record again through its physical position     */
#ifdef GCWINNT
          dfaAbsRec(&itm,0);
#else
          gcrbtv(&itm,0);
#endif
          last=itm.number;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /* never report more than 50000 items                                 */
     if (last > MAXITEMNUM) {
          last=MAXITEMNUM;
     }
     return(last);
}

/*
Returns the highest known-monster number in WCCKNMSR (the monster
definitions), or 0 when the file is empty.  Used as the end of a scan
over all monster definitions by find_user_name() (LJNGAME) and the
sysop's monster list (LJNDISP).  Unlike get_last_item_number() there is
no cap.
*/
unsigned long EXPORT
get_last_known_monster_number(void) /* highest known-monster number       */
{
     unsigned long last=0L;
     struct monster kmon;

     /* read the last monster definition by key 0 and take its number     */
#ifdef GCWINNT
     dfaSetBlk(knmonbb);
     if (dfaAcqHI(&kmon,0)) {
          dfaAbsRec(&kmon,0);
#else
     setbtv(knmonbb);
     if (ahibtv(&kmon,0)) {
          gcrbtv(&kmon,0);
#endif
          last=kmon.number;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(last);
}

/*
Returns the room number of the last record in the room file WCCMP001.
Key 0 of a room is its map number followed by its room number, so this
is the highest room number of the highest map, not a count of rooms.
Returns 0 when the file is empty.  Nothing in this DLL calls it (it is
an export, so another module could).
*/
unsigned long EXPORT
get_last_room_number(void)         /* room number of the last room record  */
{
     unsigned long last=0L;
     struct room rm;

     /* read the last room by key 0 (map, room) and take its room number  */
#ifdef GCWINNT
     dfaSetBlk(roombb);
     if (dfaAcqHI(&rm,0)) {
          dfaAbsRec(&rm,0);
#else
     setbtv(roombb);
     if (ahibtv(&rm,0)) {
          gcrbtv(&rm,0);
#endif
          last=rm.roomnum;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(last);
}

/*
Returns the highest spell number in WCCSPELS, or 0 when the file is
empty.  Spell numbers are 16-bit, so the result is an unsigned int.
Used as the end of a scan over all spells by the spell name search
(get_spell_from_name), by the Kai power cache builder (both in LJNUTIL)
and by the sysop's spell list (LJNDISP).
*/
unsigned EXPORT
get_last_spell_number(void)        /* highest spell number                 */
{
     unsigned last=0;
     struct spell spl;

     /* read the last spell by key 0 and take its number                  */
#ifdef GCWINNT
     dfaSetBlk(spellbb);
     if (dfaAcqHI(&spl,0)) {
          dfaAbsRec(&spl,0);
#else
     setbtv(spellbb);
     if (ahibtv(&spl,0)) {
          gcrbtv(&spl,0);
#endif
          last=spl.number;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(last);
}

/*
Returns the highest active-monster number in WCCACMSR (the monsters
currently spawned in the world), or 0 when the file is empty.  The
start-up cycle uses it to size its scan of the active monsters;
get_unique_active_monster_number() and dump_active_monster_stats()
(LJNMONST), the automatic update (LJNUPDT) and the sysop's list of all
active monsters (LJNDISP) use it too.
*/
unsigned long EXPORT
get_last_active_monster_number(void) /* highest active-monster number     */
{
     unsigned long last=0L;
     struct actmon mon;

     /* read the last active monster by key 0 and take its number         */
#ifdef GCWINNT
     dfaSetBlk(acmonbb);
     if (dfaAcqHI(&mon,0)) {
          dfaAbsRec(&mon,0);
#else
     setbtv(acmonbb);
     if (ahibtv(&mon,0)) {
          gcrbtv(&mon,0);
#endif
          last=mon.number;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(last);
}

/*
Resets the hit and miss counters of all eleven record caches, tells the
sysop "Cleared", and restarts the statistics clock, so that the next
call of display_buffer_statistics() shows the cache performance since
this moment.  Called from the sysop command that clears them (cmd_sysop
in LJNCMDB), and, in development mode with the debug level DBG_BUFFERS
(SYSOP DEBUG), before each command that a player or the autoplay
enters (execute_input() in LJNPEND, do_autocombat_for_user() in
LJNACMB), so that display_buffer_statistics() can then show what that
one command cost.
*/
void EXPORT
clear_statistics(void)             /* reset the cache hit/miss counters    */
{
     /* zero the look-up counters of every cache                          */
     roomcache.hits=roomcache.misses=0;
     itemcache.hits=itemcache.misses=0;
     actmoncache.hits=actmoncache.misses=0;
     knowncache.hits=knowncache.misses=0;
     spellcache.hits=spellcache.misses=0;
     classcache.hits=classcache.misses=0;
     racecache.hits=racecache.misses=0;
     shopcache.hits=shopcache.misses=0;
     bankcache.hits=bankcache.misses=0;
     msgcache.hits=msgcache.misses=0;
     gangcache.hits=gangcache.misses=0;
     /* confirm it to the user in normal colours                          */
     prf(ANSI_NORMAL);
     prf("Cleared\r");
     tell_user(usrnum);
     /* the statistics period starts now                                  */
     statstart=hrtval();
}

/*
The eleven count_modified_xxx() functions below count the slots of one
cache whose record has been changed in memory and not yet written back
to its Btrieve file (the record's "modified" flag).  They walk every slot
of the cache, 0 to xxxbuf inclusive (a cache has xxxbuf+1 slots), and
are used only for the "Mod:" column of display_buffer_statistics().
*/
STATIC int
count_modified_rooms(void)         /* rooms changed but not yet saved      */
{
     int i,cnt=0;
     struct room *rm;

     for (i=0 ; i <= roombuf ; i++) {
          rm=mem_get_room(i);
          if (rm->changed) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the item cache slots waiting to be saved (see above).
*/
STATIC int
count_modified_items(void)         /* items changed but not yet saved      */
{
     int i,cnt=0;
     struct item *itm;

     for (i=0 ; i <= itembuf ; i++) {
          itm=mem_get_item(i);
          if (itm->dirty) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the active-monster cache slots waiting to be saved.
*/
STATIC int
count_modified_monsters(void)      /* active monsters not yet saved        */
{
     int i,cnt=0;
     struct actmon *mon;

     for (i=0 ; i <= monsbuf ; i++) {
          mon=mem_get_monster(i);
          if (mon->dirty) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the known-monster (monster definition) cache slots waiting to be
saved.
*/
STATIC int
count_modified_known_monsters(void) /* known monsters not yet saved       */
{
     int i,cnt=0;
     struct monster *kmon;

     for (i=0 ; i <= kmonsbuf ; i++) {
          kmon=mem_get_known_monster(i);
          if (kmon->dirty) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the spell cache slots waiting to be saved.
*/
STATIC int
count_modified_spells(void)        /* spells changed but not yet saved     */
{
     int i,cnt=0;
     struct spell *spl;

     for (i=0 ; i <= spelbuf ; i++) {
          spl=mem_get_spell(i);
          if (spl->modified) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the class cache slots waiting to be saved.
*/
STATIC int
count_modified_classes(void)       /* classes changed but not yet saved    */
{
     int i,cnt=0;
     struct class *cls;

     for (i=0 ; i <= classbuf ; i++) {
          cls=mem_get_class(i);
          if (cls->modified) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the race cache slots waiting to be saved.
*/
STATIC int
count_modified_races(void)         /* races changed but not yet saved      */
{
     int i,cnt=0;
     struct race *rac;

     for (i=0 ; i <= racebuf ; i++) {
          rac=mem_get_race(i);
          if (rac->modified) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the shop cache slots waiting to be saved.
*/
STATIC int
count_modified_shops(void)         /* shops changed but not yet saved      */
{
     int i,cnt=0;
     struct shop *shp;

     for (i=0 ; i <= shopbuf ; i++) {
          shp=mem_get_shop(i);
          if (shp->dirty) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the bankbook cache slots waiting to be saved.
*/
STATIC int
count_modified_bankbooks(void)     /* bankbooks changed but not yet saved  */
{
     int i,cnt=0;
     struct bankbook *bnk;

     for (i=0 ; i <= bankbuf ; i++) {
          bnk=mem_get_bankbook(i);
          if (bnk->dirty) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the game-message cache slots waiting to be saved.
*/
STATIC int
count_modified_messages(void)      /* messages changed but not yet saved   */
{
     int i,cnt=0;
     struct mudmsg *msg;

     for (i=0 ; i <= messbuf ; i++) {
          msg=mem_get_message(i);
          if (msg->modified) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Counts the gang cache slots waiting to be saved.
*/
STATIC int
count_modified_gangs(void)         /* gangs changed but not yet saved      */
{
     int i,cnt=0;
     struct gang *gng;

     for (i=0 ; i <= gangbuf ; i++) {
          gng=mem_get_gang(i);
          if (gng->modified) {
               cnt++;
          }
     }
     return(cnt);
}

/*
Shows the user (normally the sysop) how well the record caches are
working: one line per cache with its size in slots, the slots in use,
the look-ups answered from memory (hits) and from disk (misses) since
the last clear_statistics(), and the records changed but not yet saved.
The heading gives the length of that period twice: first as the raw
difference of two hrtval() readings, in 1/65536 seconds, then in whole
seconds (its high word).  Called from the sysop command that shows them
(cmd_sysop in LJNCMDB) and, in development mode with the debug level
DBG_BUFFERS, after each command (execute_input() in LJNPEND,
do_autocombat_for_user() in LJNACMB, cmd_buy() in LJNCMDA).
*/
void EXPORT
display_buffer_statistics(void)    /* show the record cache statistics     */
{
     unsigned long elapsed;

     /* time since the counters were cleared, in 1/65536 seconds          */
     elapsed=hrtval()-statstart;
     /* heading: raw ticks, then whole seconds                            */
     prf(ANSI_NORMAL);
     prf("Buffer Statistics: (%s - %s Sec)\r",spr("%ld",elapsed),
         spr("%ld",elapsed>>16));
     /*
     One line per cache.  Size is xxxbuf+1 because slots 0..xxxbuf exist;
     the modified count walks the whole cache, so it is evaluated (as the
     last argument, first by the compiler) before the line is printed.
     */
     /* rooms                                                          */
     prf("Rooms:           Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",roombuf+1,roomcache.used,roomcache.hits,
         roomcache.misses,count_modified_rooms());
     /* items                                                          */
     prf("Items:           Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",itembuf+1,itemcache.used,itemcache.hits,
         itemcache.misses,count_modified_items());
     /* active (spawned) monsters                                         */
     prf("Active Monsters: Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",monsbuf+1,actmoncache.used,actmoncache.hits,
         actmoncache.misses,count_modified_monsters());
     /* known monsters (monster definitions)                              */
     prf("Known Monsters:  Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",kmonsbuf+1,knowncache.used,knowncache.hits,
         knowncache.misses,count_modified_known_monsters());
     /* spells                                                         */
     prf("Spells:          Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",spelbuf+1,spellcache.used,spellcache.hits,
         spellcache.misses,count_modified_spells());
     /* classes                                                        */
     prf("Classes:         Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",classbuf+1,classcache.used,classcache.hits,
         classcache.misses,count_modified_classes());
     /* races                                                          */
     prf("Races:           Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",racebuf+1,racecache.used,racecache.hits,
         racecache.misses,count_modified_races());
     /* shops                                                          */
     prf("Shops:           Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",shopbuf+1,shopcache.used,shopcache.hits,
         shopcache.misses,count_modified_shops());
     /* bankbooks                                                      */
     prf("Bankbooks:       Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",bankbuf+1,bankcache.used,bankcache.hits,
         bankcache.misses,count_modified_bankbooks());
     /* game messages                                                  */
     prf("Messages:        Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",messbuf+1,msgcache.used,msgcache.hits,
         msgcache.misses,count_modified_messages());
     /* gangs                                                          */
     prf("Gangs:           Size: %-5u Used: %-5u Hits: %-5u Miss: %-5u "
         "Mod: %-5u\r",gangbuf+1,gangcache.used,gangcache.hits,
         gangcache.misses,count_modified_gangs());
     /* send the whole report to the user                                 */
     tell_user(usrnum);
}

/*
The clear_xxx() functions below wipe one cache slot (or, for the
player version, one channel's player record) to all zero bytes.  A slot
pointer of NULL means the cache was never allocated; the function then
reports the problem on the sysop's console with shocst() instead.  They
are used by the clear_xxx_to_null() functions at start-up, and the
player version also when a player logs off, dies or is reset.
*/
void EXPORT
clear_room(                        /* wipe one room cache slot             */
int slot)                          /*   slot 0..roombuf                    */
{
     struct room *rm;

     rm=mem_get_room(slot);
     if (rm != NULL) {
          setmem(rm,sizeof(struct room),0);
     }
     else {
          shocst("Error with a room","Room NULL");
     }
}

/*
Wipes the player record of one channel (see above).  Called wherever a
channel's character has to be emptied: by LJNGAME at logon, logoff and
hang-up and in its input handler, by check_kill_user() (death) and
commit_suicide(), by fast_update_character() (LJNBKGND), and by several
add-on functions (LJNADDON).
*/
void EXPORT
clear_player(                      /* wipe one channel's player record     */
int unum)                          /*   channel (user number)              */
{
     struct player *plr;

     plr=get_player(unum);
     if (plr != NULL) {
          setmem(plr,sizeof(struct player),0);
     }
     else {
          shocst("Error with a player","Player NULL");
     }
}

/*
Wipes one item cache slot.
*/
void EXPORT
clear_item(                        /* wipe one item cache slot             */
int slot)                          /*   slot 0..itembuf                    */
{
     struct item *itm;

     itm=mem_get_item(slot);
     if (itm != NULL) {
          setmem(itm,sizeof(struct item),0);
     }
     else {
          shocst("Error with an item","Item NULL");
     }
}

/*
Wipes one active-monster cache slot.  Unlike the other caches, an empty
active-monster slot is not left at number 0: it gets the number 65535,
evidently as a "no monster here" marker *(inferred)*.
*/
void EXPORT
clear_monster(                     /* wipe one active-monster cache slot   */
int slot)                          /*   slot 0..monsbuf                    */
{
     struct actmon *mon;

     mon=mem_get_monster(slot);
     if (mon != NULL) {
          setmem(mon,sizeof(struct actmon),0);
          mon->number=MONFREE;       /* slot holds no monster               */
     }
     else {
          shocst("Error with a monster","Monster NULL");
     }
}

/*
Wipes one known-monster (monster definition) cache slot.
*/
void EXPORT
clear_known_monster(               /* wipe one known-monster cache slot    */
int slot)                          /*   slot 0..kmonsbuf                   */
{
     struct monster *kmon;

     kmon=mem_get_known_monster(slot);
     if (kmon != NULL) {
          setmem(kmon,sizeof(struct monster),0);
     }
     else {
          shocst("Error with a known monster","Known Monster NULL");
     }
}

/*
Wipes one spell cache slot.
*/
void EXPORT
clear_spell(                       /* wipe one spell cache slot            */
int slot)                          /*   slot 0..spelbuf                    */
{
     struct spell *spl;

     spl=mem_get_spell(slot);
     if (spl != NULL) {
          setmem(spl,sizeof(struct spell),0);
     }
     else {
          shocst("Error with spell","Spell NULL");
     }
}

/*
Wipes one class cache slot.
*/
void EXPORT
clear_class(                       /* wipe one class cache slot            */
int slot)                          /*   slot 0..classbuf                   */
{
     struct class *cls;

     cls=mem_get_class(slot);
     if (cls != NULL) {
          setmem(cls,sizeof(struct class),0);
     }
     else {
          shocst("Error with class","Class NULL");
     }
}

/*
Wipes one race cache slot.
*/
void EXPORT
clear_race(                        /* wipe one race cache slot             */
int slot)                          /*   slot 0..racebuf                    */
{
     struct race *rac;

     rac=mem_get_race(slot);
     if (rac != NULL) {
          setmem(rac,sizeof(struct race),0);
     }
     else {
          shocst("Error with race","Race NULL");
     }
}

/*
Wipes one shop cache slot.
*/
void EXPORT
clear_shop(                        /* wipe one shop cache slot             */
int slot)                          /*   slot 0..shopbuf                    */
{
     struct shop *shp;

     shp=mem_get_shop(slot);
     if (shp != NULL) {
          setmem(shp,sizeof(struct shop),0);
     }
     else {
          shocst("Error with shop","Shop NULL");
     }
}

/*
Wipes one bankbook cache slot.
*/
void EXPORT
clear_bankbook(                    /* wipe one bankbook cache slot         */
int slot)                          /*   slot 0..bankbuf                    */
{
     struct bankbook *bnk;

     bnk=mem_get_bankbook(slot);
     if (bnk != NULL) {
          setmem(bnk,sizeof(struct bankbook),0);
     }
     else {
          shocst("Error with Bankbook","Bankbook NULL");
     }
}

/*
Wipes one game-message cache slot.
*/
void EXPORT
clear_message(                     /* wipe one message cache slot          */
int slot)                          /*   slot 0..messbuf                    */
{
     struct mudmsg *msg;

     msg=mem_get_message(slot);
     if (msg != NULL) {
          setmem(msg,sizeof(struct mudmsg),0);
     }
     else {
          shocst("Error with message","Message NULL");
     }
}

/*
Wipes one gang cache slot.
*/
void EXPORT
clear_gang(                        /* wipe one gang cache slot             */
int slot)                          /*   slot 0..gangbuf                    */
{
     struct gang *gng;

     gng=mem_get_gang(slot);
     if (gng != NULL) {
          setmem(gng,sizeof(struct gang),0);
     }
     else {
          shocst("Error with Gang","Gang NULL");
     }
}

/*
The clear_xxx_to_null() functions below wipe every slot of one cache
(every channel's player record for clear_players_to_null()).  The
start-up routine allocate_buffers() calls all of them once, right after
it has allocated the caches, so the game starts with empty caches.
*/
void EXPORT
clear_players_to_null(void)        /* wipe every channel's player record   */
{
     int i;

     /* one player record per channel: 0..nterms-1                        */
     for (i=0 ; i < nterms ; i++) {
          clear_player(i);
     }
}

/*
Wipes every room cache slot.  The caches have xxxbuf+1 slots, so these
loops run from 0 to xxxbuf inclusive.
*/
void EXPORT
clear_rooms_to_null(void)          /* empty the room cache                 */
{
     int i;

     for (i=0 ; i <= roombuf ; i++) {
          clear_room(i);
     }
}

/*
Wipes every item cache slot.
*/
void EXPORT
clear_items_to_null(void)          /* empty the item cache                 */
{
     int i;

     for (i=0 ; i <= itembuf ; i++) {
          clear_item(i);
     }
}

/*
Wipes every active-monster cache slot (each gets the free number 65535).
*/
void EXPORT
clear_monsters_to_null(void)       /* empty the active-monster cache       */
{
     int i;

     for (i=0 ; i <= monsbuf ; i++) {
          clear_monster(i);
     }
}

/*
Wipes every known-monster cache slot.
*/
void EXPORT
clear_known_monsters_to_null(void) /* empty the known-monster cache        */
{
     int i;

     for (i=0 ; i <= kmonsbuf ; i++) {
          clear_known_monster(i);
     }
}

/*
Wipes every spell cache slot.
*/
void EXPORT
clear_spells_to_null(void)         /* empty the spell cache                */
{
     int i;

     for (i=0 ; i <= spelbuf ; i++) {
          clear_spell(i);
     }
}

/*
Wipes every class cache slot.
*/
void EXPORT
clear_classes_to_null(void)        /* empty the class cache                */
{
     int i;

     for (i=0 ; i <= classbuf ; i++) {
          clear_class(i);
     }
}

/*
Wipes every race cache slot.
*/
void EXPORT
clear_races_to_null(void)          /* empty the race cache                 */
{
     int i;

     for (i=0 ; i <= racebuf ; i++) {
          clear_race(i);
     }
}

/*
Wipes every shop cache slot.
*/
void EXPORT
clear_shops_to_null(void)          /* empty the shop cache                 */
{
     int i;

     for (i=0 ; i <= shopbuf ; i++) {
          clear_shop(i);
     }
}

/*
Wipes every bankbook cache slot.
*/
void EXPORT
clear_bankbooks_to_null(void)      /* empty the bankbook cache             */
{
     int i;

     for (i=0 ; i <= bankbuf ; i++) {
          clear_bankbook(i);
     }
}

/*
Wipes every game-message cache slot.
*/
void EXPORT
clear_messages_to_null(void)       /* empty the message cache              */
{
     int i;

     for (i=0 ; i <= messbuf ; i++) {
          clear_message(i);
     }
}

/*
Wipes every gang cache slot.
*/
void EXPORT
clear_gangs_to_null(void)          /* empty the gang cache                 */
{
     int i;

     for (i=0 ; i <= gangbuf ; i++) {
          clear_gang(i);
     }
}

#ifdef GCWINNT
/*
Allocates the eleven record caches and the per-channel player records
at start-up (called once by init__wccmmud() in LJNGAME), then empties
them all.  Each cache gets xxxbuf+1 slots, with xxxbuf taken from the
sysop's ROOMBUF..GANGBUF options.  (The 16-bit DOS build also compares
each cache with the free memory and shrinks it; this one does not.)
*/
#else
/*
Allocates the eleven record caches and the per-channel player records
at start-up (called once by init__wccmmud() in LJNGAME), then empties
them all.  Each cache gets xxxbuf+1 slots, with xxxbuf taken from the
sysop's ROOMBUF..GANGBUF options.  Before each allocation the size is
checked against the free memory (farcoreleft()) and, while it does not
fit, the option value is lowered step by step down to a floor: rooms by
25 to 50, active monsters by 10 to 25, known monsters by 10 to 40,
items, spells, shops, messages and gangs by 10 to 50.  Classes and races
are first capped at 20 and then lowered by 1 to 10; bankbooks are first
capped at the number of channels and then lowered by 5 to 20.  The
lowered values stay in the option variables, so the rest of the game
sees the real cache sizes.

(sic) The size is computed as (xxxbuf+1)*sizeof(record) in 16-bit
unsigned arithmetic (10:262A, imul ax,ax,0x5F8), so it wraps above 65535
bytes: 2001 rooms of 1528 bytes give 42872 instead of 3057528.  The
check therefore rarely sees the true size of a large cache, and
alctile() is asked for the full number of slots anyway; the original
evidently meant a long multiplication.
*/
#endif
void EXPORT
allocate_buffers(void)             /* allocate and empty the record caches */
{
#ifdef GCWINNT
     /* rooms */
     roomcache.tile=alcblok(roombuf+1,sizeof(struct room));
     /* active monsters */
     actmoncache.tile=alcblok(monsbuf+1,sizeof(struct actmon));
     /* known monsters (definitions) */
     knowncache.tile=alcblok(kmonsbuf+1,sizeof(struct monster));
     /* items */
     itemcache.tile=alcblok(itembuf+1,sizeof(struct item));
     /* spells */
     spellcache.tile=alcblok(spelbuf+1,sizeof(struct spell));
     /* classes */
     classcache.tile=alcblok(classbuf+1,sizeof(struct class));
     /* races */
     racecache.tile=alcblok(racebuf+1,sizeof(struct race));
     /* shops */
     shopcache.tile=alcblok(shopbuf+1,sizeof(struct shop));
     /* bankbooks */
     bankcache.tile=alcblok(bankbuf+1,sizeof(struct bankbook));
     /* game messages */
     msgcache.tile=alcblok(messbuf+1,sizeof(struct mudmsg));
     /* gangs */
     gangcache.tile=alcblok(gangbuf+1,sizeof(struct gang));
     /* one player record per channel                                     */
     playertile=alcblok(nterms,sizeof(struct player));
#else
     long avail;
     int roomslots,monslots,knownslots,itemslots,spellslots,classslots;
     int raceslots,shopslots,bankslots,msgslots,gangslots;

     /* rooms: shrink by 25 down to 50 while they do not fit              */
     avail=farcoreleft();
     while ((roomslots=roombuf+1)*sizeof(struct room) > avail
         && roombuf > 50) {
          roombuf-=25;
     }
     roomcache.tile=alctile(roomslots,sizeof(struct room));
     /* active monsters: shrink by 10 down to 25                          */
     avail=farcoreleft();
     while ((monslots=monsbuf+1)*sizeof(struct actmon) > avail
         && monsbuf > 25) {
          monsbuf-=10;
     }
     actmoncache.tile=alctile(monslots,sizeof(struct actmon));
     /* known monsters (definitions): shrink by 10 down to 40             */
     avail=farcoreleft();
     while ((knownslots=kmonsbuf+1)*sizeof(struct monster) > avail
         && kmonsbuf > 40) {
          kmonsbuf-=10;
     }
     knowncache.tile=alctile(knownslots,sizeof(struct monster));
     /* items: shrink by 10 down to 50                                    */
     avail=farcoreleft();
     while ((itemslots=itembuf+1)*sizeof(struct item) > avail
         && itembuf > 50) {
          itembuf-=10;
     }
     itemcache.tile=alctile(itemslots,sizeof(struct item));
     /* spells: shrink by 10 down to 50                                   */
     avail=farcoreleft();
     while ((spellslots=spelbuf+1)*sizeof(struct spell) > avail
         && spelbuf > 50) {
          spelbuf-=10;
     }
     spellcache.tile=alctile(spellslots,sizeof(struct spell));
     /* classes: at most 20, then shrink by 1 down to 10                  */
     avail=farcoreleft();
     if (classbuf > 20) {
          classbuf=20;
     }
     while ((classslots=classbuf+1)*sizeof(struct class) > avail
         && classbuf > 10) {
          classbuf--;
     }
     classcache.tile=alctile(classslots,sizeof(struct class));
     /* races: at most 20, then shrink by 1 down to 10                    */
     avail=farcoreleft();
     if (racebuf > 20) {
          racebuf=20;
     }
     while ((raceslots=racebuf+1)*sizeof(struct race) > avail
         && racebuf > 10) {
          racebuf--;
     }
     racecache.tile=alctile(raceslots,sizeof(struct race));
     /* shops: shrink by 10 down to 50                                    */
     avail=farcoreleft();
     while ((shopslots=shopbuf+1)*sizeof(struct shop) > avail
         && shopbuf > 50) {
          shopbuf-=10;
     }
     shopcache.tile=alctile(shopslots,sizeof(struct shop));
     /* bankbooks: at most one per channel, then shrink by 5 down to 20   */
     avail=farcoreleft();
     if (bankbuf > nterms) {
          bankbuf=nterms;
     }
     while ((bankslots=bankbuf+1)*sizeof(struct bankbook) > avail
         && bankbuf > 20) {
          bankbuf-=5;
     }
     bankcache.tile=alctile(bankslots,sizeof(struct bankbook));
     /* game messages: shrink by 10 down to 50                            */
     avail=farcoreleft();
     while ((msgslots=messbuf+1)*sizeof(struct mudmsg) > avail
         && messbuf > 50) {
          messbuf-=10;
     }
     msgcache.tile=alctile(msgslots,sizeof(struct mudmsg));
     /* gangs: shrink by 10 down to 50                                    */
     avail=farcoreleft();
     while ((gangslots=gangbuf+1)*sizeof(struct gang) > avail
         && gangbuf > 50) {
          gangbuf-=10;
     }
     gangcache.tile=alctile(gangslots,sizeof(struct gang));
     /* one player record per channel, with no memory check               */
     playertile=alctile(nterms,sizeof(struct player));
#endif
     /* start with every slot empty                                       */
     clear_players_to_null();
     clear_rooms_to_null();
     clear_monsters_to_null();
     clear_known_monsters_to_null();
     clear_items_to_null();
     clear_spells_to_null();
     clear_classes_to_null();
     clear_races_to_null();
     clear_shops_to_null();
     clear_bankbooks_to_null();
     clear_messages_to_null();
     clear_gangs_to_null();
}

/*
Writes back one cache slot per call, sweeping all caches in turn, so
that changed records reach the disk a little at a time instead of all
at once.  It does nothing unless a full sweep has been requested
(savereqs > 0, raised by background_save_buffers() in LJNBKGND; it is
also called from the user polling routine in LJNGAME).  savestage says
which cache is being swept (SAVE_xxx) and saveslot which slot is next.
Each save_xxx_from_buffer() writes the slot only if it was modified.
When a cache's last slot is done the sweep moves on to the next cache
from slot 0; after the item cache, the last one, the sweep is complete
and one request is taken off savereqs.
*/
void EXPORT
save_next_buffer(void)             /* write back the next cache slot       */
{
     /* work only while a full sweep is requested                         */
     if (savereqs > 0) {
          switch (savestage) {
          case SAVE_ROOMS:
               /* write back the next room slot (if changed)              */
               save_room_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > roombuf) {
#else
               if (roombuf < saveslot) {
#endif
                    /* cache done: go on to the active monsters           */
                    savestage=SAVE_ACTMONS;
                    saveslot=0;
               }
               break;
          case SAVE_ACTMONS:
               /* write back the next active monster slot (if changed)    */
               save_monster_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > monsbuf) {
#else
               if (monsbuf < saveslot) {
#endif
                    /* cache done: go on to the known monsters            */
                    savestage=SAVE_KNOWN;
                    saveslot=0;
               }
               break;
          case SAVE_KNOWN:
               /* write back the next known monster slot (if changed)     */
               save_known_monster_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > kmonsbuf) {
#else
               if (kmonsbuf < saveslot) {
#endif
                    /* cache done: go on to the spells                    */
                    savestage=SAVE_SPELLS;
                    saveslot=0;
               }
               break;
          case SAVE_SPELLS:
               /* write back the next spell slot (if changed)             */
               save_spell_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > spelbuf) {
#else
               if (spelbuf < saveslot) {
#endif
                    /* cache done: go on to the classes                   */
                    savestage=SAVE_CLASSES;
                    saveslot=0;
               }
               break;
          case SAVE_CLASSES:
               /* write back the next class slot (if changed)             */
               save_class_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > classbuf) {
#else
               if (classbuf < saveslot) {
#endif
                    /* cache done: go on to the races                     */
                    savestage=SAVE_RACES;
                    saveslot=0;
               }
               break;
          case SAVE_RACES:
               /* write back the next race slot (if changed)              */
               save_race_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > racebuf) {
#else
               if (racebuf < saveslot) {
#endif
                    /* cache done: go on to the shops                     */
                    savestage=SAVE_SHOPS;
                    saveslot=0;
               }
               break;
          case SAVE_SHOPS:
               /* write back the next shop slot (if changed)              */
               save_shop_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > shopbuf) {
#else
               if (shopbuf < saveslot) {
#endif
                    /* cache done: go on to the bankbooks                 */
                    savestage=SAVE_BANKS;
                    saveslot=0;
               }
               break;
          case SAVE_BANKS:
               /* write back the next bankbook slot (if changed)          */
               save_bankbook_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > bankbuf) {
#else
               if (bankbuf < saveslot) {
#endif
                    /* cache done: go on to the game messages             */
                    savestage=SAVE_MSGS;
                    saveslot=0;
               }
               break;
          case SAVE_MSGS:
               /* write back the next game message slot (if changed)      */
               save_message_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > messbuf) {
#else
               if (messbuf < saveslot) {
#endif
                    /* cache done: go on to the gangs                     */
                    savestage=SAVE_GANGS;
                    saveslot=0;
               }
               break;
          case SAVE_GANGS:
               /* write back the next gang slot (if changed)              */
               save_gang_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > gangbuf) {
#else
               if (gangbuf < saveslot) {
#endif
                    /* cache done: go on to the items                     */
                    savestage=SAVE_ITEMS;
                    saveslot=0;
               }
               break;
          case SAVE_ITEMS:
               /* write back the next item slot (items come last)         */
               save_item_from_buffer(saveslot);
               saveslot++;
#ifdef GCWINNT
               if (saveslot > itembuf) {
#else
               if (itembuf < saveslot) {
#endif
                    /* sweep complete: start again at the                 */
                    /* rooms, one requested sweep is done                 */
                    savestage=SAVE_ROOMS;
                    saveslot=0;
                    savereqs--;
               }
               break;
          }
     }
}

/*
Writes the changed records of every cache back to disk, one cache after
the other: rooms, items, active monsters, known monsters, spells, classes,
races, shops, bankbooks, game messages and gangs.  It runs when the module
shuts down (ljngame_finrou), at the midnight cleanup (ljngame_mcurou),
from the sysop's save command (cmd_sysop) and from the start-up cycle,
which saves everything after repairing a corrupt database.

maxsave limits how many records are written from each cache (the count
starts again at 0 for each one); 0 or less means DEFMAXSAVE, which is more
slots than any cache has, so in practice "all of them".  Only slots whose
"modified" flag is set count, because the save_xxx_from_buffer() functions
return 1 only when they actually wrote something.  A cache that was never
allocated is reported on the sysop's audit trail as a "Saving error".
*/
void EXPORT
save_buffers(                      /* write all changed records to disk    */
int maxsave)                       /*   records per cache, <= 0 = all      */
{
     int i;
     long total;

     /* rooms                                                          */
     total=0L;
     if (roomcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= roombuf ; i++) {
               total+=save_room_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No rooms");
     }
     /* items                                                          */
     total=0L;
     if (itemcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= itembuf ; i++) {
               total+=save_item_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No items");
     }
     /* active monsters                                                */
     total=0L;
     if (actmoncache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= monsbuf ; i++) {
               total+=save_monster_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No monsters");
     }
     /* known monsters                                                 */
     total=0L;
     if (knowncache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= kmonsbuf ; i++) {
               total+=save_known_monster_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No known monsters");
     }
     /* spells                                                         */
     total=0L;
     if (spellcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= spelbuf ; i++) {
               total+=save_spell_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No spells");
     }
     /* classes                                                        */
     total=0L;
     if (classcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= classbuf ; i++) {
               total+=save_class_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No classes");
     }
     /* races                                                          */
     total=0L;
     if (racecache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= racebuf ; i++) {
               total+=save_race_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No races");
     }
     /* shops                                                          */
     total=0L;
     if (shopcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= shopbuf ; i++) {
               total+=save_shop_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No shops");
     }
     /* bankbooks                                                      */
     total=0L;
     if (bankcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= bankbuf ; i++) {
               total+=save_bankbook_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No bankbooks");
     }
     /* game messages                                                  */
     total=0L;
     if (msgcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= messbuf ; i++) {
               total+=save_message_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No messages");
     }
     /* gangs                                                          */
     total=0L;
     if (gangcache.tile != NULL) {
          for (i=0 ; (maxsave > 0 ? (long)maxsave : DEFMAXSAVE) > total
            && i <= gangbuf ; i++) {
               total+=save_gang_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No gangs");
     }
}

/*
Returns the address of room cache slot number "slot" (0..roombuf).  The
slot may be empty (roomnum 0).
*/
struct room * EXPORT
mem_get_room(                      /* address of a room cache slot         */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return((struct room *)ptrblok(roomcache.tile,slot));
#else
     return((struct room *)ptrtile(roomcache.tile,slot));
#endif
}

/*
Writes one room cache slot back to WCCMP001 if it holds a room and its
"changed" flag is set.  The record is updated when it already exists in
the file and inserted when it does not (a room created while the game
runs).  A failed write is reported through internal_error().  Returns 1
when the room was written, 0 when there was nothing to write.
*/
char EXPORT                        /*   returns 1 if written               */
save_room_from_buffer(             /* write a changed room back to disk    */
int slot)                          /*   room cache slot                    */
{
     struct room *rm;
     struct roomkey key;

     /* nothing to do for an empty slot or an unchanged room               */
     rm=mem_get_room(slot);
     if (rm->roomnum == 0L || !rm->changed) {
          return(0);
     }
#ifdef GCWINNT
     dfaSetBlk(roombb);
#else
     setbtv(roombb);
#endif
     /* the room's key: map and room number                                */
     key.roomnum=rm->roomnum;
     key.mapnum=rm->mapnum;
     rm->changed=0;
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
#ifdef GCWINNT
     if (dfaQueryEQ(&key,0)) {
#else
     if (qeqbtv(&key,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(rm)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(rm)) {
#endif
               internal_error("Failupdroom",-1);
          }
     }
     else {
          /* a new room: insert it                                         */
#ifdef GCWINNT
          if (!dfaInsertDup(rm)) {
#else
          if (!dinsbtv(rm)) {
#endif
               internal_error("Failinsroom",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

#ifdef GCWINNT
/*
Reads room "roomnum" of map "mapnum" from WCCMP001 into room cache slot
"slot", replacing whatever the slot held (get_room_data() has already
written that back).  The cache's "used" count is kept up to date.  Returns
the slot's address, or NULL when the room does not exist; the slot then
keeps its old contents.  Two original defects are kept (see the (sic)
notes in the code): when the room is missing from the file, the function
returns without calling dfaRstBlk(), and without counting the slot's old
room back into "used".
*/
#else
/*
Reads room "roomnum" of map "mapnum" from WCCMP001 into room cache slot
"slot", replacing whatever the slot held (get_room_data() has already
written that back).  The cache's "used" count is kept up to date.  Returns
the slot's address, or NULL when the room does not exist; the slot then
keeps its old contents.  Two original defects are kept (see the (sic)
notes in the code): when the room is missing from the file, the function
returns without calling rstbtv(), and without counting the slot's old
room back into "used".
*/
#endif
struct room * EXPORT               /*   returns the room or NULL           */
load_room_into_buffer(             /* read a room into a cache slot        */
unsigned long mapnum,              /*   map number                         */
unsigned long roomnum,             /*   room number                        */
int slot)                          /*   room cache slot to fill            */
{
     struct room *rm;
     struct roomkey key;

     /* the slot's old room no longer counts as cached                     */
     rm=mem_get_room(slot);
     if (rm->roomnum != 0L) {
          roomcache.used--;
     }
     key.roomnum=roomnum;
     key.mapnum=mapnum;
#ifdef GCWINNT
     dfaSetBlk(roombb);
     /*
     Look for the room first, so that a missing room leaves the slot
     untouched.  (sic) When the room is not found, the function returns
     without calling dfaRstBlk(), so the dfaSetBlk() above is never undone and
     the kernel's file stack keeps one stale entry; and the old room that
     was taken out of the "used" count above is not counted back, so the
     count drifts down by one for every look-up of a missing room (it is
     only shown in the cache statistics).
     */
     if (dfaQueryEQ(&key,0)) {
          if (dfaAcqEQ(rm,&key,0)) {
#else
     setbtv(roombb);
     /*
     Look for the room first, so that a missing room leaves the slot
     untouched.  (sic) When the room is not found, the function returns
     without calling rstbtv(), so the setbtv() above is never undone and
     the kernel's file stack keeps one stale entry; and the old room that
     was taken out of the "used" count above is not counted back, so the
     count drifts down by one for every look-up of a missing room (it is
     only shown in the cache statistics).
     */
     if (qeqbtv(&key,0)) {
          if (acqbtv(rm,&key,0)) {
#endif
               /* loaded: the slot holds a room again                      */
               roomcache.used++;
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               return(rm);
          }
          /* the read failed: the slot still holds its old room            */
          if (rm->roomnum != 0L) {
               roomcache.used++;
          }
#ifdef GCWINNT
          dfaRstBlk();
               return(NULL);
          }
          return(NULL);
#else
          rstbtv();
     }
     return(NULL);
#endif
}

/*
Finds room "roomnum" of map "mapnum" and returns its record in the room
cache, reading it from WCCMP001 if it is not cached.  This is how the
whole game looks up rooms.

The cache is a hash table with linear probing: the search starts at slot
roomnum % roombuf and runs up to the last slot, stopping at the first
empty slot.  On a miss the room goes into that empty slot or, if there
was none, into the hashed slot (its old room is written back first).  The
slot used by the previous load (lastroom) is never reused straight away,
most likely so that two rooms a caller holds at once cannot evict each
other *(inferred)*.  The hits and misses counters feed the sysop's
buffer statistics.  Returns NULL when the room does not exist.
*/
struct room * EXPORT               /*   returns the room or NULL           */
get_room_data(                     /* find a room, loading it if needed    */
unsigned long roomnum,             /*   room number                        */
unsigned long mapnum)              /*   map number                         */
{
     int i;
     int slot;
     struct room *rm;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
     for (i=(int)(roomnum%roombuf) ; i <= roombuf && slot == -1 ; i++) {
          rm=mem_get_room(i);
          if (rm->roomnum == roomnum && rm->mapnum == mapnum) {
               /* found in the cache                                       */
               lastroom=i;
               roomcache.hits++;
               return(rm);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && rm->roomnum == 0L) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     roomcache.misses++;
     if (slot == -1) {
          slot=(int)(roomnum%roombuf);
     }
     /* never evict the room loaded last; take the next slot instead       */
     if (slot == lastroom) {
          slot++;
          if (slot > roombuf) {
               slot=(int)(roomnum%roombuf);
          }
     }
     /* write back the slot's old room, then read the new one              */
     save_room_from_buffer(slot);
     rm=load_room_into_buffer(mapnum,roomnum,slot);
     if (rm != NULL) {
          lastroom=slot;
     }
     return(rm);
}

/*
Returns the in-memory player record of channel "unum".  Each channel has
one record, in the playertile region set up at start-up.  An out-of-range
channel number is reported through internal_error(), with the current
channel and its user-id for context, and NULL is returned.
*/
struct player * EXPORT             /*   returns the record or NULL         */
get_player(                        /* player record of a channel           */
int unum)                          /*   channel (user number)              */
{
#ifdef GCWINNT
     /*
     (sic) The check lets unum == nterms through, one past the last
     channel, so ptrblok() is then asked for a record beyond the end of
     the region.  The intended test was unum >= nterms.  In the error
     text, the second usaptr test repeats the first: userid is an array
     at offset 0 of the account record, so its address is usaptr itself
     (10:347E and 10:348E test the same pointer twice).
     */
#else
     /*
     (sic) The check lets unum == nterms through, one past the last
     channel, so ptrtile() is then asked for a record beyond the end of
     the region.  The intended test was unum >= nterms.  In the error
     text, the second usaptr test repeats the first: userid is an array
     at offset 0 of the account record, so its address is usaptr itself
     (10:347E and 10:348E test the same pointer twice).
     */
#endif
     if (unum > nterms || unum < 0) {
          internal_error(spr("get_player: %d(%d) (usrnum: %d [%s])",unum,
                         nterms,usrnum,
                         (usrnum >= 0 && usrnum < nterms && usaptr != NULL
                          && usaptr->userid != NULL) ? usaptr->userid : "N/A"),
                         -1);
          return(NULL);
     }
#ifdef GCWINNT
     return((struct player *)ptrblok(playertile,unum));
#else
     return((struct player *)ptrtile(playertile,unum));
#endif
}

/*
Returns the address of item cache slot number "slot" (0..itembuf).  The
slot may be empty (number 0).
*/
struct item * EXPORT
mem_get_item(                      /* address of an item cache slot        */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return((struct item *)ptrblok(itemcache.tile,slot));
#else
     return((struct item *)ptrtile(itemcache.tile,slot));
#endif
}

/*
Writes one item cache slot back to WCCITEMS if it holds an item and its
"dirty" flag is set: an update when the item is already in the file, an
insert when it is new.  A failed write is reported through
the internal_error() function.  Returns 1 when the item was written, 0
when there was nothing to write.
*/
char EXPORT                        /*   returns 1 if written               */
save_item_from_buffer(             /* write a changed item back to disk    */
int slot)                          /*   item cache slot                    */
{
     struct item *itm;

     /* nothing to do for an empty slot or an unchanged item               */
     itm=mem_get_item(slot);
     if (itm->number == 0L || !itm->dirty) {
          return(0);
     }
     itm->dirty=0;
#ifdef GCWINNT
     dfaSetBlk(itembb);
#else
     setbtv(itembb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the item number)                   */
#ifdef GCWINNT
     if (dfaQueryEQ(itm,0)) {
#else
     if (qeqbtv(itm,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(itm)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(itm)) {
#endif
               internal_error("Failupditem",-1);
          }
     }
     else {
          /* a new item: insert it                                         */
#ifdef GCWINNT
          if (!dfaInsertDup(itm)) {
#else
          if (!dinsbtv(itm)) {
#endif
               internal_error("Failinsitem",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads item "itemnum" from WCCITEMS into item cache slot "slot", keeping
the cache's "used" count up to date.  Returns the slot's address, or NULL
when the item does not exist (the slot then keeps its old contents).
*/
struct item * EXPORT               /*   returns the item or NULL           */
load_item_into_buffer(             /* read an item into a cache slot       */
unsigned long itemnum,             /*   item number                        */
int slot)                          /*   item cache slot to fill            */
{
     struct item *itm;
     int rc;
     unsigned long key;

     itm=mem_get_item(slot);
     key=itemnum;
     /* the slot's old item no longer counts as cached                     */
     if (itm->number != 0L) {
          itemcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(itembb);
     rc=dfaAcqEQ(itm,&key,0);
#else
     setbtv(itembb);
     rc=acqbtv(itm,&key,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds an item again                          */
          itemcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(itm);
     }
     /* not found: the slot still holds its old item                       */
     if (itm->number != 0L) {
          itemcache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds item "itemnum" and returns its record in the item cache, reading it
from WCCITEMS if it is not cached.  The cache works like the room cache
(get_room_data()): linear probing from slot itemnum % itembuf up to the
first empty slot, and the slot loaded last (lastitem) is not reused at
once.  Returns NULL when the item does not exist.
*/
struct item * EXPORT               /*   returns the item or NULL           */
get_item_data(                     /* find an item, loading it if needed   */
unsigned long itemnum)             /*   item number                        */
{
     int i;
     int slot;
     struct item *itm;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
     for (i=(int)(itemnum%itembuf) ; i <= itembuf && slot == -1 ; i++) {
          itm=mem_get_item(i);
          if (itm->number == itemnum) {
               /* found in the cache                                       */
               lastitem=i;
               itemcache.hits++;
               return(itm);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && itm->number == 0L) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     itemcache.misses++;
     if (slot == -1) {
          slot=(int)(itemnum%itembuf);
     }
     /* never evict the item loaded last; take the next slot instead       */
     if (slot == lastitem) {
          slot++;
          if (slot > itembuf) {
               slot=(int)(itemnum%itembuf);
          }
     }
     /* write back the slot's old item, then read the new one              */
     save_item_from_buffer(slot);
     itm=load_item_into_buffer(itemnum,slot);
     if (itm != NULL) {
          lastitem=slot;
     }
     return(itm);
}

/*
Returns the address of active-monster cache slot number "slot"
(0..monsbuf).  A slot is empty when its number is 0, and free for reuse
when its number is 65535 (a monster that was deleted, see
the delete_monster() function).
*/
struct actmon * EXPORT
mem_get_monster(                   /* address of a monster cache slot      */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return((struct actmon *)ptrblok(actmoncache.tile,slot));
#else
     return((struct actmon *)ptrtile(actmoncache.tile,slot));
#endif
}

/*
Writes one active-monster cache slot back to WCCACMSR if it holds a live
monster (not empty, not the deleted marker 65535) and its "dirty" flag is
set: an update when the monster is already in the file, an insert when
it is new.  A failed write is reported through internal_error().
Returns 1 when the monster was written, 0 when there was nothing to
write.
*/
char EXPORT                        /*   returns 1 if written               */
save_monster_from_buffer(          /* write a changed monster to disk      */
int slot)                          /*   active-monster cache slot          */
{
     struct actmon *mon;

     /* nothing to do for an empty or freed slot or an unchanged monster  */
     mon=mem_get_monster(slot);
     if (mon->number == 0L || mon->number == MONFREE || !mon->dirty) {
          return(0);
     }
     mon->dirty=0;
#ifdef GCWINNT
     dfaSetBlk(acmonbb);
#else
     setbtv(acmonbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the active monster number)         */
#ifdef GCWINNT
     if (dfaQueryEQ(mon,0)) {
#else
     if (qeqbtv(mon,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(mon)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(mon)) {
#endif
               internal_error("Failupdmonst",-1);
          }
     }
     else {
          /* a new monster: insert it                                      */
#ifdef GCWINNT
          if (!dfaInsertDup(mon)) {
#else
          if (!dinsbtv(mon)) {
#endif
               internal_error("Failinsactmons",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads active monster "monnum" from WCCACMSR into monster cache slot
"slot", keeping the cache's "used" count up to date.  Returns the slot's
address, or NULL when the monster is not in the file.  In that case a
slot that held no live monster is cleared and marked free (65535), while
a slot with a live monster keeps it.
*/
struct actmon * EXPORT             /*   returns the monster or NULL        */
load_monster_into_buffer(          /* read a monster into a cache slot     */
unsigned long monnum,              /*   active monster number              */
int slot)                          /*   monster cache slot to fill         */
{
     struct actmon *mon;
     int rc;
     unsigned long key;

     mon=mem_get_monster(slot);
     key=monnum;
     /* the slot's old monster no longer counts as cached                  */
     if (mon->number != 0L && mon->number != MONFREE) {
          actmoncache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(acmonbb);
     rc=dfaAcqEQ(mon,&key,0);
     dfaRstBlk();
#else
     setbtv(acmonbb);
     rc=acqbtv(mon,&key,0);
     rstbtv();
#endif
     if (rc != 0) {
          /* loaded: the slot holds a monster again                        */
          actmoncache.used++;
          return(mon);
     }
     if (mon->number != 0L && mon->number != MONFREE) {
          /* not found: the slot still holds its old monster               */
          actmoncache.used++;
     }
     else {
          /* not found and nothing live in the slot: mark it free          */
          setmem(mon,sizeof(struct actmon),0);
          mon->number=MONFREE;
     }
     return(NULL);
}

/*
Finds active monster "monnum" and returns its record in the monster
cache, reading it from WCCACMSR if it is not cached.  The probing works
like get_room_data(), with one difference: a freed slot (number 65535)
met on the way is preferred over an empty one for the load, so that
freed slots are recycled first.  The slot loaded last (lastactmon) is not
reused at once.  Returns NULL when the monster does not exist.
*/
struct actmon * EXPORT             /*   returns the monster or NULL        */
get_monster_data(                  /* find a monster, loading if needed    */
unsigned long monnum)              /*   active monster number              */
{
     int i;
     int slot;
     int freed;
     struct actmon *mon;

     /*
     Probe from the hashed slot until an empty slot turns up.  The
     modulus is taken with monsbuf as unsigned (10:3999 pushes 0 as its
     high word, where the other caches sign-extend).
     */
     slot=-1;
     freed=-1;
     for (i=(int)(monnum%(unsigned)monsbuf) ; i <= monsbuf && slot == -1
       ; i++) {
          mon=mem_get_monster(i);
          if (mon->number == monnum) {
               /* found in the cache                                       */
               lastactmon=i;
               actmoncache.hits++;
               return(mon);
          }
          /* remember the first freed slot and the first empty slot        */
          if (freed == -1 && mon->number == MONFREE) {
               freed=i;
          }
          if (slot == -1 && mon->number == 0L) {
               slot=i;
          }
     }
     /* not cached: choose the slot, a freed one first                     */
     actmoncache.misses++;
     if (freed != -1) {
          slot=freed;
     }
     if (slot == -1) {
          slot=(int)(monnum%(unsigned)monsbuf);
     }
     /* never evict the monster loaded last; take the next slot instead    */
     if (slot == lastactmon) {
          slot++;
          if (slot > monsbuf) {
               slot=(int)(monnum%(unsigned)monsbuf);
          }
     }
     /* write back the slot's old monster, then read the new one           */
     save_monster_from_buffer(slot);
     mon=load_monster_into_buffer(monnum,slot);
     if (mon != NULL) {
          lastactmon=slot;
     }
     return(mon);
}

/*
Removes active monster "monnum" from the game: deletes its WCCACMSR
record and frees its cache slot (cleared and marked MONFREE, 65535, so
that the get_monster_data() look-up can recycle it).  Called when a
monster is killed (check_kill_monster) or taken out of play
(remove_active_monster) in LJNMONST.  Returns 0 on success.  When the
monster cannot be found at all, the sysop's audit trail and the MMLOG
get a "Couldn't find delete monster" line and 1 is returned.
*/
int EXPORT                         /*   returns 0 = deleted, 1 = not found */
delete_monster(                    /* delete an active monster             */
unsigned long monnum)              /*   active monster number              */
{
     struct actmon *mon;
     unsigned long key;

     mon=get_monster_data(monnum);
     key=monnum;
     if (mon != NULL) {
          /* delete the record if it is in the file                        */
#ifdef GCWINNT
          dfaSetBlk(acmonbb);
          if (dfaAcqEQ(mon,&key,0)) {
#else
          setbtv(acmonbb);
          if (acqbtv(mon,&key,0)) {
#endif
               actmoncache.used--;
#ifdef GCWINNT
               dfaDelete();
#else
               delbtv();
#endif
          }
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          /* free the cache slot for reuse                                 */
          setmem(mon,sizeof(struct actmon),0);
          mon->number=MONFREE;
          return(0);
     }
     /* the monster is neither cached nor on disk: report it               */
     shocst("Couldn't find delete monster","Monster Number: %lu",key);
#ifdef GCWINNT
     MMLog("Couldn't find delete monster %lu\n",monnum);
#else
     mmlog("Couldn't find delete monster %lu\n",monnum);
#endif
     return(1);
}

/*
Looks through the active-monster cache for a live monster whose name
contains "name" anywhere (samein(): case-insensitive substring test, so
"orc" matches "large orc").  Used by find_any_action_target() (LJNFIND)
to aim social actions at monsters.  Returns the first such monster's
number, or 0 when none matches.  Only monsters that are in the cache are
found.
*/
unsigned long EXPORT               /*   returns the number or 0            */
find_monster_in_memory(            /* find a cached monster by name        */
char *name)                        /*   name or part of a name             */
{
     int i;
     struct actmon *mon;

     for (i=0 ; i <= monsbuf ; i++) {
          mon=mem_get_monster(i);
          /* skip empty and freed slots                                    */
          if (mon != NULL && mon->number != 0L && mon->number != MONFREE
           && samein(name,mon->name)) {
               return(mon->number);
          }
     }
     return(0L);
}

/*
Sysop debugging aid (cmd_sysop): writes the file dumpmem.txt with one
line per active-monster cache slot (slot, number, known-monster number,
level, map, room, name), a blank line, and then the same fields (without
the slot) for every record of WCCACMSR.

(sic) Both formats print the level, an unsigned long, with %d, so every
field after it is read from the wrong place: the map and room columns
show mixed halves of level, map and room, and %s is handed a far pointer
made of the high word of the room number (as its offset) and the name's
offset (as its segment) instead of the name.  Depending on those values
the name column shows garbage, or the dump reads memory it should not
(and may fault, inferred).  The intent was clearly
"%d|%lu|%lu|%lu|%lu|%lu|%s\n".  Only the sysop can start the dump, and
its input is the game's own data.  Slot 0 is not listed (the loop
starts at 1), although the cache uses slots 0..monsbuf.
*/
void
dump_active_monsters(void)         /* dump active monsters to dumpmem.txt  */
{
     int i;
     struct actmon *mon;
     FILE *fp;
     struct actmon rec;

     fp=fopen("dumpmem.txt","w");
     /* first the monster cache, slot by slot                              */
     for (i=1 ; i <= monsbuf ; i++) {
          mon=mem_get_monster(i);
          fprintf(fp,"%d|%lu|%lu|%d|%lu|%lu|%s\n",i,mon->number,
                  mon->knownnum,mon->level,mon->map,mon->room,mon->name);
     }
     fprintf(fp,"\n\n");
     /* then every record of WCCACMSR, in key order                        */
#ifdef GCWINNT
     dfaSetBlk(acmonbb);
     dfaStepLO(&rec);
#else
     setbtv(acmonbb);
     slobtv(&rec);
#endif
     do {
          fprintf(fp,"%lu|%lu|%d|%lu|%lu|%s\n",rec.number,rec.knownnum,
                  rec.level,rec.map,rec.room,rec.name);
#ifdef GCWINNT
     } while (dfaStepNX(&rec));
     dfaRstBlk();
#else
     } while (snxbtv(&rec));
     rstbtv();
#endif
     fclose(fp);
}

/*
Returns the address of known-monster cache slot number "slot"
(0..kmonsbuf).  The slot may be empty (number 0).
*/
struct monster * EXPORT
mem_get_known_monster(             /* address of a known-monster slot      */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return((struct monster *)ptrblok(knowncache.tile,slot));
#else
     return((struct monster *)ptrtile(knowncache.tile,slot));
#endif
}

/*
Writes one known-monster cache slot back to WCCKNMSR if it holds a
monster (not empty, not MONFREE) and its "dirty" flag is set: an update
when the record exists, an insert when it is new.  A failed write is
reported through internal_error().  (MONFREE is the freed-slot marker of
the active monsters; nothing in this file sets it on a known monster, so
that test is probably a copy of the active-monster code, inferred.)  Also
called by the automatic update poller (LJNUPDT) after it changes a
monster.  Returns 1 when the record was written, 0 when there was
nothing to write.
*/
char EXPORT                        /*   returns 1 if written               */
save_known_monster_from_buffer(    /* write a changed known monster        */
int slot)                          /*   known-monster cache slot           */
{
     struct monster *kmon;

     /* nothing to do for an empty or freed slot or an unchanged record   */
     kmon=mem_get_known_monster(slot);
     if (kmon->number == 0L || kmon->number == MONFREE || !kmon->dirty) {
          return(0);
     }
     kmon->dirty=0;
#ifdef GCWINNT
     dfaSetBlk(knmonbb);
#else
     setbtv(knmonbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the known-monster number)          */
#ifdef GCWINNT
     if (dfaQueryEQ(kmon,0)) {
#else
     if (qeqbtv(kmon,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(kmon)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(kmon)) {
#endif
               internal_error("Failupdknmonst",-1);
          }
     }
     else {
          /* a new known monster: insert it                                */
#ifdef GCWINNT
          if (!dfaInsertDup(kmon)) {
#else
          if (!dinsbtv(kmon)) {
#endif
               internal_error("Failinsknmons",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads known monster "monnum" from WCCKNMSR into known-monster cache slot
"slot", keeping the cache's "used" count up to date.  Returns the slot's
address, or NULL when the monster does not exist (the slot then keeps its
old contents).
*/
struct monster * EXPORT            /*   returns the monster or NULL        */
load_known_monster_into_buffer(    /* read a known monster into a slot     */
unsigned long monnum,              /*   known-monster number               */
int slot)                          /*   known-monster cache slot to fill   */
{
     struct monster *kmon;
     int rc;

     kmon=mem_get_known_monster(slot);
     /* the slot's old known monster no longer counts as cached            */
     if (kmon->number != 0L) {
          knowncache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(knmonbb);
#else
     setbtv(knmonbb);
#endif
     /* the parameter itself serves as the key                             */
#ifdef GCWINNT
     rc=dfaAcqEQ(kmon,&monnum,0);
#else
     rc=acqbtv(kmon,&monnum,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a known monster again                  */
          knowncache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(kmon);
     }
     /* not found: the slot still holds its old known monster              */
     if (kmon->number != 0L) {
          knowncache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds known monster "monnum" and returns its record in the known-monster
cache, reading it from WCCKNMSR if it is not cached.  Works like the
room look-up get_room_data(): linear probing from slot monnum %
kmonsbuf up to the first empty slot, and the slot loaded last
(lastknown) is not reused at once.  Returns NULL when the monster does
not exist.
*/
struct monster * EXPORT            /*   returns the monster or NULL        */
get_known_monster_data(            /* find a known monster, load if needed */
unsigned long monnum)              /*   known-monster number               */
{
     int i;
     int slot;
     struct monster *kmon;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
     for (i=(int)(monnum%kmonsbuf) ; i <= kmonsbuf && slot == -1 ; i++) {
          kmon=mem_get_known_monster(i);
          if (kmon->number == monnum) {
               /* found in the cache                                       */
               lastknown=i;
               knowncache.hits++;
               return(kmon);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && kmon->number == 0L) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     knowncache.misses++;
     if (slot == -1) {
          slot=(int)(monnum%kmonsbuf);
     }
     /* never evict the record loaded last; take the next slot instead     */
     if (slot == lastknown) {
          slot++;
          if (slot > kmonsbuf) {
               slot=(int)(monnum%kmonsbuf);
          }
     }
     /* write back the slot's old record, then read the new one            */
     save_known_monster_from_buffer(slot);
     kmon=load_known_monster_into_buffer(monnum,slot);
     if (kmon != NULL) {
          lastknown=slot;
     }
     return(kmon);
}

/*
Returns the address of spell cache slot number "slot" (0..spelbuf).  The
slot may be empty (number 0).
*/
struct spell * EXPORT
mem_get_spell(                     /* address of a spell cache slot        */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return((struct spell *)ptrblok(spellcache.tile,slot));
#else
     return((struct spell *)ptrtile(spellcache.tile,slot));
#endif
}

/*
Writes one spell cache slot back to WCCSPELS if it holds a spell and its
"modified" flag is set: an update when the record exists, an insert when
it is new.  Returns 1 when the spell was written, 0 when there was
nothing to write.
*/
char EXPORT                        /*   returns 1 if written               */
save_spell_from_buffer(            /* write a changed spell back to disk   */
int slot)                          /*   spell cache slot                   */
{
     struct spell *spl;

     /* nothing to do for an empty slot or an unchanged spell             */
     spl=mem_get_spell(slot);
     if (spl->number == 0 || !spl->modified) {
          return(0);
     }
     spl->modified=0;
#ifdef GCWINNT
     dfaSetBlk(spellbb);
#else
     setbtv(spellbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the spell number)                  */
#ifdef GCWINNT
     if (dfaQueryEQ(spl,0)) {
#else
     if (qeqbtv(spl,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(spl)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(spl)) {
#endif
               internal_error("Failupdspell",-1);
          }
     }
     else {
          /* a new spell: insert it                                        */
#ifdef GCWINNT
          if (!dfaInsertDup(spl)) {
#else
          if (!dinsbtv(spl)) {
#endif
               internal_error("Failinsspell",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads spell "spellnum" from WCCSPELS into spell cache slot "slot",
keeping the cache's "used" count up to date.  Returns the slot's address,
or NULL when the spell does not exist (the slot then keeps its old
contents).
*/
struct spell * EXPORT              /*   returns the spell or NULL          */
load_spell_into_buffer(            /* read a spell into a cache slot       */
unsigned spellnum,                 /*   spell number                       */
int slot)                          /*   spell cache slot to fill           */
{
     struct spell *spl;
     int rc;

     spl=mem_get_spell(slot);
     /* the slot's old spell no longer counts as cached                    */
     if (spl->number != 0) {
          spellcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(spellbb);
#else
     setbtv(spellbb);
#endif
     /* the parameter itself serves as the key                             */
#ifdef GCWINNT
     rc=dfaAcqEQ(spl,&spellnum,0);
#else
     rc=acqbtv(spl,&spellnum,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a spell again                          */
          spellcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(spl);
     }
     /* not found: the slot still holds its old spell                      */
     if (spl->number != 0) {
          spellcache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds spell "spellnum" and returns its record in the spell cache, reading
it from WCCSPELS if it is not cached.  Works like get_room_data(): linear
probing from slot spellnum % spelbuf (computed in long arithmetic) up to
the first empty slot, and the slot loaded last (lastspell) is not reused
at once.  Returns NULL when the spell does not exist.
*/
struct spell * EXPORT              /*   returns the spell or NULL          */
get_spell_data(                    /* find a spell, loading it if needed   */
unsigned spellnum)                 /*   spell number                       */
{
     int i;
     int slot;
     struct spell *spl;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
#ifdef GCWINNT
     for (i=spellnum%spelbuf ; i <= spelbuf && slot == -1
       ; i++) {
#else
     for (i=(int)((long)spellnum%spelbuf) ; i <= spelbuf && slot == -1
       ; i++) {
#endif
          spl=mem_get_spell(i);
          if (spl->number == spellnum) {
               /* found in the cache                                       */
               lastspell=i;
               spellcache.hits++;
               return(spl);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && spl->number == 0) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     spellcache.misses++;
     if (slot == -1) {
#ifdef GCWINNT
          slot=spellnum%spelbuf;
#else
          slot=(int)((long)spellnum%spelbuf);
#endif
     }
     /* never evict the spell loaded last; take the next slot instead      */
     if (slot == lastspell) {
          slot++;
          if (slot > spelbuf) {
#ifdef GCWINNT
               slot=spellnum%spelbuf;
#else
               slot=(int)((long)spellnum%spelbuf);
#endif
          }
     }
     /* write back the slot's old spell, then read the new one             */
     save_spell_from_buffer(slot);
     spl=load_spell_into_buffer(spellnum,slot);
     if (spl != NULL) {
          lastspell=slot;
     }
     return(spl);
}

/*
Returns the address of class cache slot number "slot" (0..classbuf).  The
slot may be empty (number 0).
*/
struct class * EXPORT
mem_get_class(                     /* address of a class cache slot        */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return((struct class *)ptrblok(classcache.tile,slot));
#else
     return((struct class *)ptrtile(classcache.tile,slot));
#endif
}

/*
Writes one class cache slot back to WCCCLASS if it holds a class and its
"modified" flag is set: an update when the record exists, an insert when
it is new.  Returns 1 when the class was written, 0 when there was
nothing to write.
*/
char EXPORT                        /*   returns 1 if written               */
save_class_from_buffer(            /* write a changed class back to disk   */
int slot)                          /*   class cache slot                   */
{
     struct class *cls;

     /* nothing to do for an empty slot or an unchanged class             */
     cls=mem_get_class(slot);
     if (cls->number == 0 || !cls->modified) {
          return(0);
     }
     cls->modified=0;
#ifdef GCWINNT
     dfaSetBlk(classbb);
#else
     setbtv(classbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the class number)                  */
#ifdef GCWINNT
     if (dfaQueryEQ(cls,0)) {
#else
     if (qeqbtv(cls,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(cls)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(cls)) {
#endif
               internal_error("Failupdclass",-1);
          }
     }
     else {
          /* a new class: insert it                                        */
#ifdef GCWINNT
          if (!dfaInsertDup(cls)) {
#else
          if (!dinsbtv(cls)) {
#endif
               internal_error("Failinsclass",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads class "classnum" from WCCCLASS into class cache slot "slot",
keeping the cache's "used" count up to date.  Returns the slot's address,
or NULL when the class does not exist (the slot then keeps its old
contents).
*/
struct class * EXPORT              /*   returns the class or NULL          */
load_class_into_buffer(            /* read a class into a cache slot       */
unsigned classnum,                 /*   class number                       */
int slot)                          /*   class cache slot to fill           */
{
     struct class *cls;
     int rc;

     cls=mem_get_class(slot);
     /* the slot's old class no longer counts as cached                    */
     if (cls->number != 0) {
          classcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(classbb);
#else
     setbtv(classbb);
#endif
     /* the parameter itself serves as the key                             */
#ifdef GCWINNT
     rc=dfaAcqEQ(cls,&classnum,0);
#else
     rc=acqbtv(cls,&classnum,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a class again                          */
          classcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(cls);
     }
     /* not found: the slot still holds its old class                      */
     if (cls->number != 0) {
          classcache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds class "classnum" and returns its record in the class cache, reading
it from WCCCLASS if it is not cached.  The game asks for a class wherever
it needs a character's class: experience and levels, secondary stats,
spells, item and shop restrictions, the character editor.  The cache
works like the room cache (get_room_data()): linear probing from slot
classnum % classbuf (computed in long arithmetic) up to the first empty
slot, and the slot loaded last (lastclass) is not reused at once.
Returns NULL when the class does not exist.
*/
struct class * EXPORT
get_class_data(                    /* find or load a class record          */
unsigned classnum)                 /*   class number                       */
{
     int i;
     int slot;
     struct class *cls;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
#ifdef GCWINNT
     for (i=classnum%classbuf ;
          i <= classbuf && slot == -1 ; i++) {
#else
     for (i=(int)((long)classnum%classbuf) ;
          i <= classbuf && slot == -1 ; i++) {
#endif
          cls=mem_get_class(i);
          if (cls->number == classnum) {
               /* found in the cache                                       */
               lastclass=i;
               classcache.hits++;
               return(cls);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && cls->number == 0) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     classcache.misses++;
     if (slot == -1) {
#ifdef GCWINNT
          slot=classnum%classbuf;
#else
          slot=(int)((long)classnum%classbuf);
#endif
     }
     /* never evict the class loaded last; take the next slot instead      */
     if (slot == lastclass) {
          slot++;
          if (slot > classbuf) {
#ifdef GCWINNT
               slot=classnum%classbuf;
#else
               slot=(int)((long)classnum%classbuf);
#endif
          }
     }
     /* write back the slot's old class, then read the new one             */
     save_class_from_buffer(slot);
     cls=load_class_into_buffer(classnum,slot);
     if (cls != NULL) {
          lastclass=slot;
     }
     return(cls);
}

/*
Returns the address of race cache slot number "slot" (0..racebuf).  The
slot may be empty (number 0).
*/
struct race * EXPORT
mem_get_race(                      /* address of a race cache slot         */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return(ptrblok(racecache.tile,slot));
#else
     return(ptrtile(racecache.tile,slot));
#endif
}

/*
Writes one race cache slot back to WCCRACE if it holds a race and its
"modified" flag is set: an update when the record exists, an insert when
it is new.  A failed write is reported through internal_error().  Returns
1 when the race was written, 0 when there was nothing to write.
*/
char EXPORT
save_race_from_buffer(             /* write a changed race back to disk    */
int slot)                          /*   cache slot                         */
{
     struct race *rac;

     /* nothing to do for an empty slot or an unchanged race               */
     rac=mem_get_race(slot);
     if (rac->number == 0 || !rac->modified) {
          return(0);
     }
     rac->modified=0;
#ifdef GCWINNT
     dfaSetBlk(racebb);
#else
     setbtv(racebb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the race number)                   */
#ifdef GCWINNT
     if (dfaQueryEQ(rac,0)) {
#else
     if (qeqbtv(rac,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(rac)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(rac)) {
#endif
               internal_error("Failupdrace",-1);
          }
     }
     else {
          /* a new race: insert it                                         */
#ifdef GCWINNT
          if (!dfaInsertDup(rac)) {
#else
          if (!dinsbtv(rac)) {
#endif
               internal_error("Failinsrace",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads race "racenum" from WCCRACE into race cache slot "slot", keeping
the cache's "used" count up to date.  The slot's old record has already
been written back by get_race_data().  Returns the slot's address, or
NULL when the race does not exist (the slot then keeps its old contents).
*/
struct race * EXPORT
load_race_into_buffer(             /* read a race into a cache slot        */
unsigned racenum,                  /*   race number (key 0)                */
int slot)                          /*   cache slot                         */
{
     struct race *rac;
     int rc;

     rac=mem_get_race(slot);
     /* the slot's old race no longer counts as cached                     */
     if (rac->number != 0) {
          racecache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(racebb);
#else
     setbtv(racebb);
#endif
     /* the parameter itself serves as the key                             */
#ifdef GCWINNT
     rc=dfaAcqEQ(rac,&racenum,0);
#else
     rc=acqbtv(rac,&racenum,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a race again                           */
          racecache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(rac);
     }
     /* not found: the slot still holds its old race                       */
     if (rac->number != 0) {
          racecache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds race "racenum" and returns its record in the race cache, reading it
from WCCRACE if it is not cached.  The cache works like the room cache
(get_room_data()): linear probing from slot racenum % racebuf (computed
in long arithmetic) up to the first empty slot, and the slot loaded last
(lastrace) is not reused at once.  Returns NULL when the race does not
exist.
*/
struct race * EXPORT
get_race_data(                     /* find or load a race record           */
unsigned racenum)                  /*   race number                        */
{
     int i;
     int slot;
     struct race *rac;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
#ifdef GCWINNT
     for (i=racenum%racebuf ;
          i <= racebuf && slot == -1 ; i++) {
#else
     for (i=(int)((long)racenum%racebuf) ;
          i <= racebuf && slot == -1 ; i++) {
#endif
          rac=mem_get_race(i);
          if (rac->number == racenum) {
               /* found in the cache                                       */
               lastrace=i;
               racecache.hits++;
               return(rac);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && rac->number == 0) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     racecache.misses++;
     if (slot == -1) {
#ifdef GCWINNT
          slot=racenum%racebuf;
#else
          slot=(int)((long)racenum%racebuf);
#endif
     }
     /* never evict the race loaded last; take the next slot instead       */
     if (slot == lastrace) {
          slot++;
          if (slot > racebuf) {
#ifdef GCWINNT
               slot=racenum%racebuf;
#else
               slot=(int)((long)racenum%racebuf);
#endif
          }
     }
     /* write back the slot's old race, then read the new one              */
     save_race_from_buffer(slot);
     rac=load_race_into_buffer(racenum,slot);
     if (rac != NULL) {
          lastrace=slot;
     }
     return(rac);
}

/*
Returns the address of shop cache slot number "slot" (0..shopbuf).  The
slot may be empty (number 0).
*/
struct shop * EXPORT
mem_get_shop(                      /* address of a shop cache slot         */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return(ptrblok(shopcache.tile,slot));
#else
     return(ptrtile(shopcache.tile,slot));
#endif
}

/*
Writes one shop cache slot back to WCCSHOPS if it holds a shop and its
"dirty" flag is set (when the shop's stock or prices change, inferred):
an update when the record exists, an insert when it is new.  A failed
write is reported through internal_error().  Returns 1 when the shop was
written, 0 when there was nothing to write.
*/
char EXPORT
save_shop_from_buffer(             /* write a changed shop back to disk    */
int slot)                          /*   cache slot                         */
{
     struct shop *shp;

     /* nothing to do for an empty slot or an unchanged shop               */
     shp=mem_get_shop(slot);
     if (shp->number == 0L || !shp->dirty) {
          return(0);
     }
     shp->dirty=0;
#ifdef GCWINNT
     dfaSetBlk(shopbb);
#else
     setbtv(shopbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the shop number)                   */
#ifdef GCWINNT
     if (dfaQueryEQ(shp,0)) {
#else
     if (qeqbtv(shp,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(shp)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(shp)) {
#endif
               internal_error("Failupdshop",-1);
          }
     }
     else {
          /* a new shop: insert it                                         */
#ifdef GCWINNT
          if (!dfaInsertDup(shp)) {
#else
          if (!dinsbtv(shp)) {
#endif
               internal_error("Failinsshop",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads shop "shopnum" from WCCSHOPS into shop cache slot "slot", keeping
the cache's "used" count up to date.  The slot's old record has already
been written back by get_shop_data().  Returns the slot's address, or
NULL when the shop does not exist (the slot then keeps its old contents).
*/
struct shop * EXPORT
load_shop_into_buffer(             /* read a shop into a cache slot        */
unsigned long shopnum,             /*   shop number (key 0)                */
int slot)                          /*   cache slot                         */
{
     struct shop *shp;
     int rc;

     shp=mem_get_shop(slot);
     /* the slot's old shop no longer counts as cached                     */
     if (shp->number != 0L) {
          shopcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(shopbb);
#else
     setbtv(shopbb);
#endif
     /* the parameter itself serves as the key                             */
#ifdef GCWINNT
     rc=dfaAcqEQ(shp,&shopnum,0);
#else
     rc=acqbtv(shp,&shopnum,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a shop again                           */
          shopcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(shp);
     }
     /* not found: the slot still holds its old shop                       */
     if (shp->number != 0L) {
          shopcache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds shop "shopnum" and returns its record in the shop cache, reading it
from WCCSHOPS if it is not cached.  The cache works like the room cache
(get_room_data()): linear probing from slot shopnum % shopbuf up to the
first empty slot, and the slot loaded last (lastshop) is not reused at
once.  Returns NULL when the shop does not exist.
*/
struct shop * EXPORT
get_shop_data(                     /* find or load a shop record           */
unsigned long shopnum)             /*   shop number                        */
{
     int i;
     int slot;
     struct shop *shp;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
     for (i=(int)(shopnum%shopbuf) ;
          i <= shopbuf && slot == -1 ; i++) {
          shp=mem_get_shop(i);
          if (shp->number == shopnum) {
               /* found in the cache                                       */
               lastshop=i;
               shopcache.hits++;
               return(shp);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && shp->number == 0L) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     shopcache.misses++;
     if (slot == -1) {
          slot=(int)(shopnum%shopbuf);
     }
     /* never evict the shop loaded last; take the next slot instead       */
     if (slot == lastshop) {
          slot++;
          if (slot > shopbuf) {
               slot=(int)(shopnum%shopbuf);
          }
     }
     /* write back the slot's old shop, then read the new one              */
     save_shop_from_buffer(slot);
     shp=load_shop_into_buffer(shopnum,slot);
     if (shp != NULL) {
          lastshop=slot;
     }
     return(shp);
}

/*
Returns the address of bankbook cache slot number "slot" (0..bankbuf).  The
slot may be empty (no bank number and no user-id).
*/
struct bankbook * EXPORT
mem_get_bankbook(                  /* address of a bankbook cache slot     */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return(ptrblok(bankcache.tile,slot));
#else
     return(ptrtile(bankcache.tile,slot));
#endif
}

/*
Writes one bankbook cache slot back to WCCBANKS if it holds a bankbook and
its "dirty" flag is set (when a balance or loan changes, inferred): an
update when the record exists, an insert when it is new.  A bankbook is
keyed on the owner's user-id and the bank's shop number, so the key is
built on the stack for the look-up.  A failed write is reported through
internal_error().  Also called directly when a gang leader's account is
credited (deposit_gangleaders_account() in LJNPRMPT).  Returns 1 when the
bankbook was written, 0 when there was nothing to write.
*/
char EXPORT
save_bankbook_from_buffer(         /* write a changed bankbook to disk     */
int slot)                          /*   cache slot                         */
{
     struct bankbook *book;
     struct bankkey key;

     /* nothing to do for an empty slot or an unchanged bankbook          */
     book=mem_get_bankbook(slot);
     if (book->bank == 0L || book->userid[0] == '\0' || !book->dirty) {
          return(0);
     }
     book->dirty=0;
#ifdef GCWINNT
     dfaSetBlk(bankbb);
#else
     setbtv(bankbb);
#endif
     /* build key 0: owner and bank                                        */
     setmem(&key,sizeof(struct bankkey),0);
     key.bank=book->bank;
     strcpy(key.userid,book->userid);
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
#ifdef GCWINNT
     if (dfaQueryEQ(&key,0)) {
#else
     if (qeqbtv(&key,0)) {
#endif
          /* already in the file: make it current, then update it         */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(book)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(book)) {
#endif
               internal_error("Failupdbankb",-1);
          }
     }
     else {
          /* a new bankbook: insert it                                     */
#ifdef GCWINNT
          if (!dfaInsertDup(book)) {
#else
          if (!dinsbtv(book)) {
#endif
               internal_error("Failinsbankb",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads the bankbook of user-id "name" at bank "shopnum" from WCCBANKS into
bankbook cache slot "slot".  The slot's old record has already been
written back by get_bankbook_data().  When the player has no bankbook at
that bank yet, the slot is set up as a new, empty one (no balance, no
loan); it is written to disk only once it has been changed.  Always
returns the slot's address.  (sic) A bankbook created this way is not
counted in the cache's "used" count, so the count is too low by one for
each (it is only shown in the cache statistics).
*/
struct bankbook * EXPORT
load_bankbook_into_buffer(         /* read or create a bankbook in a slot  */
char *name,                        /*   owner's user-id                    */
unsigned long shopnum,             /*   bank's shop number                 */
int slot)                          /*   cache slot                         */
{
     struct bankbook *book;
     int rc;
     struct bankkey key;

     book=mem_get_bankbook(slot);
     /* the slot's old bankbook no longer counts as cached                 */
     if (book->bank != 0L) {
          bankcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(bankbb);
#else
     setbtv(bankbb);
#endif
     /* build key 0: owner and bank                                        */
     setmem(&key,sizeof(struct bankkey),0);
     key.bank=shopnum;
     strcpy(key.userid,name);
#ifdef GCWINNT
     rc=dfaAcqEQ(book,&key,0);
#else
     rc=acqbtv(book,&key,0);
#endif
     if (rc != 0) {
#ifndef GCWINNT
          /* loaded: the slot holds a bankbook again                       */
#endif
          bankcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
          return(book);
#endif
     }
#ifdef GCWINNT
     setmem(book,sizeof(struct bankbook),0);
     strcpy(book->userid,name);
     book->bank=shopnum;
     book->balance=0L;
     book->loan=0L;
     dfaRstBlk();
#else
     else {
          /*
          No bankbook on file: start a new one, as the description above
          says.  (sic) "used" is not raised for it, unlike a loaded one,
          *(inferred: an oversight; the count is only shown in the cache
          statistics)*.
          */
          setmem(book,sizeof(struct bankbook),0);
          strcpy(book->userid,name);
          book->bank=shopnum;
          book->balance=0L;
          book->loan=0L;
     }
     rstbtv();
#endif
     return(book);
}

/*
Finds the bankbook of user-id "name" at bank "shopnum" in the bankbook
cache, loading (or creating) it when needed.  Called by the bank commands
(deposit, withdraw, borrow, repay), the balance display and the gang
leader's account.  The cache works like the room cache (get_room_data()):
linear probing from slot shopnum % bankbuf (the bank's number, so all
the books of one bank start in the same place) up to the first empty
slot, and the slot loaded last (lastbank) is not reused at once.  A slot
matches when both the bank and the user-id match, and is empty when it
has neither.  A bankbook that has just been loaded is capped at the
sysop's maximum balance (maxbankbal, 0 = no limit); one found in memory
has been capped already.  Returns the cached bankbook (never NULL in
practice, since a missing one is created).
*/
struct bankbook * EXPORT
get_bankbook_data(                 /* find or load a player's bankbook     */
char *name,                        /*   owner's user-id                    */
unsigned long shopnum)             /*   bank's shop number                 */
{
     int i;
     int slot;
     struct bankbook *book;

     /* probe from the hashed slot until a free slot turns up              */
     slot=-1;
     for (i=(int)(shopnum%bankbuf) ;
          i <= bankbuf && slot == -1 ; i++) {
          book=mem_get_bankbook(i);
          if (book->bank == shopnum && sameas(book->userid,name)) {
               /* found in the cache                                       */
               lastbank=i;
               bankcache.hits++;
               return(book);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && book->bank == 0L
           && book->userid[0] == '\0') {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     bankcache.misses++;
     if (slot == -1) {
          slot=(int)(shopnum%bankbuf);
     }
     /* never evict the bankbook loaded last; take the next slot instead   */
     if (slot == lastbank) {
          slot++;
          if (slot > bankbuf) {
               slot=(int)(shopnum%bankbuf);
          }
     }
     /* write back the slot's old bankbook, then read the new one          */
     save_bankbook_from_buffer(slot);
     book=load_bankbook_into_buffer(name,shopnum,slot);
     if (book != NULL) {
          lastbank=slot;
     }
     /*
     Apply the sysop's balance limit.  The compares are unsigned in the
     original (10:4D90 jb/ja/jbe), hence the cast: maxbankbal is declared
     long by LJNLOG, which reads it with atol().
     */
     if ((unsigned long)maxbankbal > 0L && book->balance > maxbankbal) {
          book->balance=maxbankbal;
     }
     return(book);
}

/*
Deletes all bankbooks of the player on channel unum.  Called when a
character starts over or is lost: from load_player(), check_kill_user()
and commit_suicide().
*/
void EXPORT
remove_users_bankbooks(            /* delete an online player's bankbooks  */
int unum)                          /*   channel number                     */
{
     struct player *plr;

     plr=get_player(unum);
     if (plr != NULL) {
          delete_users_bankbooks(plr->userid);
     }
}

/*
Deletes every bankbook of user-id "name" from WCCBANKS, at most MAXBOOKS
(30; a safety limit, inferred).  Any copy of one of those bankbooks still
in the cache is emptied (no balance, no loan) and marked unchanged, so
that it is not written back.  Called by remove_users_bankbooks() and
for offline characters by delete_offline_mmud_user() (LJNGAME).  The
records are read into recbuf, the module's scratch buffer for any record
(LJNGAME).  Returns nothing; a NULL name does nothing.
*/
void EXPORT
delete_users_bankbooks(            /* delete all bankbooks of a user-id    */
char *name)                        /*   owner's user-id                    */
{
     struct bankbook *rec=(struct bankbook *)recbuf;
     struct bankbook *book;
     int i;
     int cnt;
     struct bankkey key;
     int rc;

     if (name == NULL) {
          return;
     }
#ifdef GCWINNT
     dfaSetBlk(bankbb);
#else
     setbtv(bankbb);
#endif
     /* start at the user's first bankbook (lowest bank number)            */
     setmem(&key,sizeof(struct bankkey),0);
     key.bank=0L;
     strcpy(key.userid,name);
#ifdef GCWINNT
     rc=dfaAcqGE(rec,&key,0);
#else
     rc=agebtv(rec,&key,0);
#endif
     cnt=0;
     while (rc != 0 && cnt < MAXBOOKS && sameas(rec->userid,name)) {
          cnt++;
          /* empty any cached copy of this bankbook                        */
          for (i=0 ; i <= bankbuf ; i++) {
               book=mem_get_bankbook(i);
               if (book->bank == rec->bank
                && sameas(book->userid,rec->userid)) {
                    book->balance=0L;
                    book->loan=0L;
                    book->dirty=0;
               }
          }
          /* delete it on disk, and look for the next one                  */
#ifdef GCWINNT
          dfaDelete();
          rc=dfaAcqGE(rec,&key,0);
#else
          delbtv();
          rc=agebtv(rec,&key,0);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Shows the player on channel "unum" the balance of each of their bankbooks
(called by cmd_bankbook() in LJNCMDB and ljngame_user_polling_routine()
in LJNGAME).  All changed bankbooks are first written back from the
cache, so that the file is up to date; the records are then read from
disk into recbuf, the module's scratch record buffer, one bank after
another, at most MAXBOOKS (30).  A channel with no player shows nothing.
*/
void EXPORT
display_users_bankbooks(           /* list a player's bank balances        */
int unum)                          /*   channel number                     */
{
     struct bankbook *rec=(struct bankbook *)recbuf;
     struct player *plr;
     int i;
     int cnt;
     struct bankkey key;
     int rc;

     plr=get_player(unum);
     if (plr == NULL) {
          return;
     }
     /* flush the bankbook cache to disk                                   */
     if (bankcache.tile != NULL) {
          for (i=0 ; i <= bankbuf ; i++) {
               save_bankbook_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No bankbooks");
     }
#ifdef GCWINNT
     dfaSetBlk(bankbb);
#else
     setbtv(bankbb);
#endif
     /* start at the player's first bankbook (lowest bank number)          */
     setmem(&key,sizeof(struct bankkey),0);
     key.bank=0L;
     strcpy(key.userid,plr->userid);
#ifdef GCWINNT
     rc=dfaAcqGE(rec,&key,0);
#else
     rc=agebtv(rec,&key,0);
#endif
     cnt=0;
     while (rc != 0 && cnt < MAXBOOKS && sameas(rec->userid,plr->userid)) {
          cnt++;
          display_bank_balance(rec->bank,unum);
          /* step on to the next bank of the same player                   */
          key.bank=rec->bank;
#ifdef GCWINNT
          rc=dfaAcqGT(rec,&key,0);
#else
          rc=agtbtv(rec,&key,0);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Adds up the money the player on channel "unum" has in all their bankbooks
(at most MAXBOOKS, 30), stopping short of a 32-bit overflow: a balance
that would wrap the total is left out.  Called when a character is
loaded (load_player() in LJNUTIL).  Like display_users_bankbooks(), it
first writes the cache back and then reads the file.  Returns the total
(in copper, inferred: this file does not show the unit), 0 when the
channel has no player.
*/
unsigned long EXPORT
get_users_bankbook_balance(        /* total of a player's bank balances    */
int unum)                          /*   channel number                     */
{
     struct bankbook *rec=(struct bankbook *)recbuf;
     struct player *plr;
     int i;
     unsigned long total;
     int cnt;
     struct bankkey key;
     int rc;

     plr=get_player(unum);
     total=0L;
     if (plr == NULL) {
          return(0L);
     }
     /* flush the bankbook cache to disk                                   */
     if (bankcache.tile != NULL) {
          for (i=0 ; i <= bankbuf ; i++) {
               save_bankbook_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No bankbooks");
     }
#ifdef GCWINNT
     dfaSetBlk(bankbb);
#else
     setbtv(bankbb);
#endif
     /* start at the player's first bankbook (lowest bank number)          */
     setmem(&key,sizeof(struct bankkey),0);
     key.bank=0L;
     strcpy(key.userid,plr->userid);
#ifdef GCWINNT
     rc=dfaAcqGE(rec,&key,0);
#else
     rc=agebtv(rec,&key,0);
#endif
     cnt=0;
     while (rc != 0 && cnt < MAXBOOKS && sameas(rec->userid,plr->userid)) {
          cnt++;
          /* add the balance unless the sum would overflow                 */
          if (rec->balance+total > total) {
               total+=rec->balance;
          }
          /* step on to the next bank of the same player                   */
          key.bank=rec->bank;
#ifdef GCWINNT
          rc=dfaAcqGT(rec,&key,0);
#else
          rc=agtbtv(rec,&key,0);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(total);
}

/*
Returns the address of game-message cache slot number "slot" (0..messbuf).  The
slot may be empty (number 0).
*/
struct mudmsg * EXPORT
mem_get_message(                   /* address of a message cache slot      */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return(ptrblok(msgcache.tile,slot));
#else
     return(ptrtile(msgcache.tile,slot));
#endif
}

/*
Writes one game-message cache slot back to WCCMSG if it holds a message
and its "modified" flag is set: an update when the record exists, an
insert when it is new.  A failed write is reported through
internal_error().  Returns 1 when the message was written, 0 when there
was nothing to write.
*/
char EXPORT
save_message_from_buffer(          /* write a changed message to disk      */
int slot)                          /*   cache slot                         */
{
     struct mudmsg *msg;

     /* nothing to do for an empty slot or an unchanged message            */
     msg=mem_get_message(slot);
     if (msg->number == 0L || !msg->modified) {
          return(0);
     }
     msg->modified=0;
#ifdef GCWINNT
     dfaSetBlk(msgbb);
#else
     setbtv(msgbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the message number)                */
#ifdef GCWINNT
     if (dfaQueryEQ(msg,0)) {
#else
     if (qeqbtv(msg,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(msg)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(msg)) {
#endif
               internal_error("Failupdmess",-1);
          }
     }
     else {
          /* a new message: insert it                                      */
#ifdef GCWINNT
          if (!dfaInsertDup(msg)) {
#else
          if (!dinsbtv(msg)) {
#endif
               internal_error("Failinsmess",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads game message "msgnum" from WCCMSG into message cache slot "slot",
keeping the cache's "used" count up to date.  The slot's old record has
already been written back by get_message_data().  Returns the slot's
address, or NULL when the message does not exist (the slot then keeps its
old contents).
*/
struct mudmsg * EXPORT
load_message_into_buffer(          /* read a message into a cache slot     */
unsigned long msgnum,              /*   message number (key 0)             */
int slot)                          /*   cache slot                         */
{
     struct mudmsg *msg;
     int rc;

     msg=mem_get_message(slot);
     /* the slot's old message no longer counts as cached                  */
     if (msg->number != 0L) {
          msgcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(msgbb);
#else
     setbtv(msgbb);
#endif
     /* the parameter itself serves as the key                             */
#ifdef GCWINNT
     rc=dfaAcqEQ(msg,&msgnum,0);
#else
     rc=acqbtv(msg,&msgnum,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a message again                        */
          msgcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(msg);
     }
     /* not found: the slot still holds its old message                    */
     if (msg->number != 0L) {
          msgcache.used++;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds game message "msgnum" (the texts shown to the actor, the target and
the room for exits, items, spells and so on) and returns its record in
the message cache, reading it from WCCMSG if it is not cached.  Message
number 0 means "no message" and returns NULL at once.  Otherwise the
cache works like the room cache (get_room_data()): linear probing from
slot msgnum % messbuf up to the first empty slot, and the slot loaded last
(lastmsg) is not reused at once.  Returns NULL when the message does not
exist.
*/
struct mudmsg * EXPORT
get_message_data(                  /* find or load a game message          */
unsigned long msgnum)              /*   message number, 0 = none           */
{
     int i;
     int slot;
     struct mudmsg *msg;

     slot=-1;
     /* message 0 means "no message"                                       */
     if (msgnum == 0L) {
          return(NULL);
     }
     /* probe from the hashed slot until a free slot turns up              */
     for (i=(int)(msgnum%messbuf) ;
          i <= messbuf && slot == -1 ; i++) {
          msg=mem_get_message(i);
          if (msg->number == msgnum) {
               /* found in the cache                                       */
               lastmsg=i;
               msgcache.hits++;
               return(msg);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && msg->number == 0L) {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     msgcache.misses++;
     if (slot == -1) {
          slot=(int)(msgnum%messbuf);
     }
     /* never evict the message loaded last; take the next slot instead    */
     if (slot == lastmsg) {
          slot++;
          if (slot > messbuf) {
               slot=(int)(msgnum%messbuf);
          }
     }
     /* write back the slot's old message, then read the new one           */
     save_message_from_buffer(slot);
     msg=load_message_into_buffer(msgnum,slot);
     if (msg != NULL) {
          lastmsg=slot;
     }
     return(msg);
}

/*
Hands out a WCCTEXT record buffer (struct textblk, 2022 bytes) for
reading a text block.  Buffers given back with free_text_block() are kept
on a free list (txtfree) and reused; only when none is spare is a new one
allocated.  The caller must give it back with free_text_block().
*/
struct textblk *
allocate_text_block(void)          /* get a text-block record buffer       */
{
     struct textblk *blk;
     struct txtnode *node;

     /* reuse a spare buffer from the free list if there is one            */
     for (node=txtfree ; node != NULL ; node=node->next) {
          if (node->buf != NULL) {
               blk=(struct textblk *)node->buf;
               node->buf=NULL;
               return(blk);
          }
     }
     /* none spare: allocate a new, zeroed buffer                          */
     blk=(struct textblk *)alczer(sizeof(struct textblk));
     return(blk);
}

/*
Gives back a buffer obtained from allocate_text_block().  It is parked in
the first empty node of the free list; when every node is full a new node
is added at the front.  Only if that node cannot be allocated is the
buffer really freed.
*/
void
free_text_block(                   /* give back a text-block buffer        */
struct textblk *blk)               /*   buffer from allocate_text_block()  */
{
     struct txtnode *node;

     /* park the buffer in an empty node of the free list                  */
     for (node=txtfree ; node != NULL ; node=node->next) {
          if (node->buf == NULL) {
               node->buf=(char *)blk;
               return;
          }
     }
     /* every node is in use: add a node at the front of the list         */
     node=(struct txtnode *)alczer(sizeof(struct txtnode));
     if (node != NULL) {
          node->buf=(char *)blk;
          node->next=txtfree;
          txtfree=node;
     }
     else {
          free(blk);
     }
}

/*
Reads part "seq" of text block "textid" from WCCTEXT into "blk" and
decodes it (the text is stored with 0x20 added to each byte), making sure
the text is terminated.  Text blocks hold the longer texts of the game
(special commands, random events, monster conversations, class titles;
see the callers in LJNSPEC, LJNBKGND, LJNMONST, LJNUTIL and LJNSUPP); a
long text is stored as several parts.  Returns nonzero when that part
was found (the Btrieve result), 0 when "blk" is NULL or the block does
not exist.  The text is decoded even when the read failed, so the
caller must test the result.
*/
char EXPORT
get_text_block(                    /* read and decode one text-block part  */
unsigned long textid,              /*   text block number                  */
int seq,                           /*   part number, 0 = first             */
struct textblk *blk)               /*   record buffer to read into         */
{
     int rc;

     if (blk == NULL) {
          return(0);
     }
#ifdef GCWINNT
     dfaSetBlk(textbb);
#else
     setbtv(textbb);
#endif
     /* the record buffer doubles as the key: block number and part        */
     blk->number=textid;
     blk->part=seq;
#ifdef GCWINNT
     rc=dfaAcqGE(blk,blk,0);
     dfaRstBlk();
#else
     rc=agebtv(blk,blk,0);
     rstbtv();
#endif
     /* shift the text back down, and make sure that it ends in a '\0'     */
     decode_text_block(blk);
     blk->text[TEXTSIZE-1]='\0';
     /* "greater or equal" may have found the next block: check it         */
     if (blk->number != textid) {
          return(0);
     }
     return(rc);
}

/*
Returns the address of gang cache slot number "slot" (0..gangbuf).  The
slot may be empty (empty key).
*/
struct gang * EXPORT
mem_get_gang(                      /* address of a gang cache slot         */
int slot)                          /*   slot number                        */
{
#ifdef GCWINNT
     return(ptrblok(gangcache.tile,slot));
#else
     return(ptrtile(gangcache.tile,slot));
#endif
}

/*
Writes one gang cache slot back to WCCGANGS if it holds a gang (its key
is not empty) and its "modified" flag is set: an update when the record
exists, an insert when it is new.  A failed write is reported through
internal_error().  Returns 1 when the gang was written, 0 when there was
nothing to write.
*/
char EXPORT
save_gang_from_buffer(             /* write a changed gang back to disk    */
int slot)                          /*   cache slot                         */
{
     struct gang *gng;

     /* nothing to do for an empty slot or an unchanged gang               */
     gng=mem_get_gang(slot);
     if (gng->key[0] == '\0' || !gng->modified) {
          return(0);
     }
     gng->modified=0;
#ifdef GCWINNT
     dfaSetBlk(gangbb);
#else
     setbtv(gangbb);
#endif
     /* count this disk write (see btvsaves)                               */
     btvsaves++;
     /* the record starts with its key (the gang name)                     */
#ifdef GCWINNT
     if (dfaQueryEQ(gng,0)) {
#else
     if (qeqbtv(gng,0)) {
#endif
          /* already in the file: make it current, then update it          */
#ifdef GCWINNT
          dfaAbsRec(NULL,0);
          if (!dfaUpdateDup(gng)) {
#else
          gcrbtv(NULL,0);
          if (!dupdbtv(gng)) {
#endif
               internal_error("Failupdgang",-1);
          }
     }
     else {
          /* a new gang: insert it                                         */
#ifdef GCWINNT
          if (!dfaInsertDup(gng)) {
#else
          if (!dinsbtv(gng)) {
#endif
               internal_error("Failinsgang",-1);
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(1);
}

/*
Reads the gang whose upper-case name is "name" (key 0) from WCCGANGS into
gang cache slot "slot".  The slot's old record has already been written
back by get_gang_data().  Returns the slot's address, or NULL when there
is no such gang.  (sic) Unlike most of the other load functions, a failed
read does not count the slot's old record back into "used", so the count
drifts down by one each time a missing gang replaces a cached one; it is
only shown in the cache statistics.
*/
struct gang * EXPORT
load_gang_into_buffer(             /* read a gang into a cache slot        */
char *name,                        /*   gang name in upper case (key 0)    */
int slot)                          /*   cache slot                         */
{
     struct gang *gng;
     int rc;

     gng=mem_get_gang(slot);
     /* the slot's old gang no longer counts as cached                     */
     if (gng->key[0] != '\0') {
          gangcache.used--;
     }
#ifdef GCWINNT
     dfaSetBlk(gangbb);
#else
     setbtv(gangbb);
#endif
     /* the name itself serves as the key                                  */
#ifdef GCWINNT
     rc=dfaAcqEQ(gng,name,0);
#else
     rc=acqbtv(gng,name,0);
#endif
     if (rc != 0) {
          /* loaded: the slot holds a gang again                           */
          gangcache.used++;
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(gng);
     }
     /* (sic) not found: nothing counts the slot's old gang back          */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(NULL);
}

/*
Finds the gang called "name" and returns its record in the gang cache,
reading it from WCCGANGS if it is not cached.  The name is first turned
into the key form (upper case, at most 19 characters).  Unlike the other
caches this one is not hashed: the search always starts at slot 0 and
stops at the gang or at the first empty slot.  On a miss the gang goes
into that empty slot, or slot 0 when there is none, and the slot loaded
last (lastgang) is not reused at once.  Unlike the other get functions,
lastgang is set to the chosen slot before the load, so it also changes
when the gang does not exist.  Returns NULL when there is no such gang.
*/
struct gang * EXPORT
get_gang_data(                     /* find or load a gang by name          */
char *name)                        /*   gang name, any case                */
{
     int i;
     int slot;
     struct gang *gng;
     char key[20];

     slot=-1;
     /* build the key: the name in upper case, at most 19 characters (the  */
     /*   20-byte key keeps its closing '\0')                              */
     setmem(key,sizeof(key),0);
     for (i=0 ; i < strlen(name) && i < 19 ; i++) {
          key[i]=toupper(name[i]);
     }
     /* look for the gang from the first slot until a free slot turns up   */
     for (i=0 ; i <= gangbuf && slot == -1 ; i++) {
          gng=mem_get_gang(i);
          if (sameas(gng->key,key)) {
               /* found in the cache                                       */
               lastgang=i;
               gangcache.hits++;
               return(gng);
          }
          /* remember the first empty slot                                 */
          if (slot == -1 && gng->key[0] == '\0') {
               slot=i;
          }
     }
     /* not cached: choose the slot to load it into                        */
     gangcache.misses++;
     if (slot == -1) {
          slot=0;
     }
     /* never evict the gang loaded last; take the next slot instead       */
     if (slot == lastgang) {
          slot++;
          if (slot > gangbuf) {
               slot=0;
          }
     }
     /* remember the slot before the load (the other caches do it          */
     /*   only after a successful load)                                    */
     lastgang=slot;
     /* write back the slot's old gang, then read the new one              */
     save_gang_from_buffer(slot);
     gng=load_gang_into_buffer(key,slot);
     return(gng);
}

/*
Lists the top gangs by experience (called by cmd_topten() and by the
main input handler, ljngame_sttrou()): up to count gangs, skipping
disbanded and hidden ones, and looking at no more than 200 records.  The
cached gangs are written back first so that the file order is current.
The gangs are read in key 1 order, which WCCGANGS.VIR defines as the
experience field (+0x028) sorted descending, so the "lowest" key is the
gang with the most experience.  If no gang was shown, the player is told
that there are none.
*/
void EXPORT
display_top_gangs(                 /* list the top gangs                   */
int count)                         /*   how many gangs to show at most     */
{
     int rc;
     int cnt;
     int seen;
     struct gang gng;

     /* flush the gang cache to disk (cnt is the slot counter here)        */
     if (gangcache.tile != NULL) {
          for (cnt=0 ; cnt <= gangbuf ; cnt++) {
               save_gang_from_buffer(cnt);
          }
     }
     else {
          shocst("Saving error","No gangs");
     }
#ifdef GCWINNT
     dfaSetBlk(gangbb);
#else
     setbtv(gangbb);
#endif
     setmem(&gng,sizeof(struct gang),0);
     /* now cnt counts the gangs shown                                     */
     cnt=0;
     /* first gang in key 1 order: the one with the most experience        */
#ifdef GCWINNT
     rc=dfaAcqLO(&gng,1);
#else
     rc=alobtv(&gng,1);
#endif
     seen=0;
     while (rc != 0 && cnt < count && seen < TOPGANGSCAN) {
          seen++;
          if (!(gng.flags&GF_DISBANDED) && !(gng.flags&GF_HIDDEN)) {
               /* a gang to show; the first one brings the header          */
               cnt++;
               if (cnt == 1) {
                    display_top_gang_header();
               }
               display_a_top_gang(&gng,cnt);
          }
          /* step to the next gang in key 1 order                          */
#ifdef GCWINNT
          rc=dfaQueryNX();
#else
          rc=qnxbtv();
#endif
          if (rc != 0) {
#ifdef GCWINNT
               dfaAbsRec(&gng,1);
#else
               gcrbtv(&gng,1);
#endif
          }
     }
     if (cnt == 0) {
          prf("There are no gangs currently established!\r");
          tell_user(usrnum);
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}
