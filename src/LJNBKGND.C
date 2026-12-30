/***************************************************************************
 *                                                                         *
 *   LJNBKGND.C                                                            *
 *                                                                         *
 *   MajorMUD background cycle: everything the game does on its own timers *
 *   rather than in answer to a typed command.  The fast cycle runs on the *
 *   kernel's rtkick() timer and drives the module's own timer queue       *
 *   (my_rtkick(), counted in fast ticks and also used by LJNGAME, LJNBUFF *
 *   and LJNEXITS); that queue starts the energy, slow, medium, monster    *
 *   creation, save, buffer save and inactivity cycles, and each of them   *
 *   re-arms itself.  Together they start each combat round and let the    *
 *   monsters fight in it, regenerate energy, hit points and mana, burn    *
 *   out light sources, charge credits, move and heal monsters, spawn new  *
 *   monsters near players, show random monster texts, restock shops and   *
 *   save characters a few at a time.  The file also holds the sysop's     *
 *   emulation test mode, which types random commands for a chosen         *
 *   channel, and shuffle_mappings(), the random channel order that the    *
 *   monster and event code walks through.                                 *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"
#include "wccmmud.h"

/*--- file-local constants -------------------------------------------------*/

#define NEMULATE     256           /* channels the emulation flags cover   */
#define NOCCROOMS    512           /* entries of the occupied-room table   */
#define KICKBLOCK    100           /* kick nodes allocated at one time     */
#define MAXKICKRUN  1000           /* most kicks run in one fast cycle     */
#define RESTOCKSLOW   20           /* restock once the slow count passes   */
#define MAXMOVERS      3           /* wanderers per medium pass (inferred) */
#define MAXGENERATE    8           /* creation pass ends when count passes */
#define MAXSAVECHK   300           /* channels looked at per save pass     */
#define NOEVENT       95           /* random event roll: 95+ = no event    */
#define PLRFIRST      60           /* % of rounds the players strike first */
#define HEAVYLOAD     66           /* encumbrance % above which a player   */
                                   /* is heavily burdened                  */
#define OUTLAWPTS     40           /* evil points from which guards treat  */
                                   /* a player as an outlaw                */
#define GIVEUPRNDS    15           /* lost rounds before a follower quits  */
#define FREEMON    65535L          /* actmon.number of a free cache slot   */
                                   /* (0 also marks a free slot)           */
#define NOMONSTER  0xFFFF          /* "no monster" in an experience share  */

/*--- file-local structures ------------------------------------------------*/

/*
One entry of the occupied-room table that generate_monsters_near_users()
fills each time it runs: a room that has players in it, how many
players stand there and how many monsters are already in it.  The room
key is copied from the player record (player +0xC8 room, +0xC4 map) and
later passed back to get_room_data().  10 bytes, no padding.
*/
struct occroom {                   /* room with players in it, 10 bytes    */
     long room;                    /* +0x00  room number, 0 = unused entry */
     long map;                     /* +0x04  map number                    */
     char nplayers;                /* +0x08  players counted in the room   */
     char nmons;                   /* +0x09  monsters already in the room  */
};

/*--- file-local functions (code order) ------------------------------------*/

STATIC void generate_autoplay_input(void);
STATIC struct kick *alloc_kick_node(void);
STATIC void free_kick_node(struct kick *node);
STATIC void generate_monsters_near_users(void);
STATIC char monster_can_see_user(struct player *plr,long roomno,long mapno,
     struct actmon *mon);
STATIC void do_monster_combat(void);

/*--- the file's variables, in data-segment order (seg38) ------------------*/

/*
None of these is used outside this file, so all are static.  The whole
data segment before the string literals (seg38:0000-1627) is zero in
the DLL, so whether any of them was written with "=0" cannot be seen;
they are written without initialisers.  Several are used by a single
function and may have been function statics in the original (noted
below); written at file scope they give the same layout.  The string
literals start at seg38:1628.
*/

/* Module timer queue (my_rtkick(), perform_kicks()) */
#ifdef GCWINNT
static unsigned long kicktick=0;   /* ds38:0000 fast cycles since start    */
static struct kick *kickqueue=NULL; /* ds38:0004 pending kicks, soonest 1st */
static struct kick *kickfree=NULL; /* ds38:0008 free list of kick nodes    */
#else
static unsigned long kicktick;     /* ds38:0000 fast cycles since start    */
static struct kick *kickqueue;     /* ds38:0004 pending kicks, soonest 1st */
static struct kick *kickfree;      /* ds38:0008 free list of kick nodes    */
#endif

/* Character passes */
#ifdef GCWINNT
static char altpass=0;             /* ds38:000C flips each medium pass     */
#else
static char altpass;               /* ds38:000C flips each medium pass     */
#endif
                                   /* room spells hit players on the       */
                                   /* passes where it is set (6:22A3)      */

/* Slow cycle (background_slow()) */
#ifdef GCWINNT
static int restockcnt=0;           /* ds38:000E slow cycles since restock  */
#else
static int restockcnt;             /* ds38:000E slow cycles since restock  */
#endif

/* Monster passes: each kind walks the monster cache one slot per call */
#ifdef GCWINNT
static int slowmonslot=0;          /* ds38:0010 next cache slot, slow pass */
static int slowmonpend=0;          /* ds38:0012 slow passes pending (0/1)  */
static long slowmoncycle=0;        /* ds38:0014 slow monster pass number   */
#else
static int slowmonslot;            /* ds38:0010 next cache slot, slow pass */
static int slowmonpend;            /* ds38:0012 slow passes pending (0/1)  */
static long slowmoncycle;          /* ds38:0014 slow monster pass number   */
#endif
                                   /* copied into actmon.lastupd so a      */
                                   /* monster is done once per pass        */
#ifdef GCWINNT
static int mediummoved=0;          /* ds38:0018 monsters moved this pass   */
static int mediummonslot=0;        /* ds38:001A next slot, medium pass     */
static int mediummonpend=0;        /* ds38:001C medium passes pending      */
static int fastmonslot=0;          /* ds38:001E next slot, fast pass       */
static int fastmonpend=0;          /* ds38:0020 fast passes pending        */
#else
static int mediummoved;            /* ds38:0018 monsters moved this pass   */
static int mediummonslot;          /* ds38:001A next slot, medium pass     */
static int mediummonpend;          /* ds38:001C medium passes pending      */
static int fastmonslot;            /* ds38:001E next slot, fast pass       */
static int fastmonpend;            /* ds38:0020 fast passes pending        */
#endif

/* Monster creation near players (generate_monsters_near_users() only) */
static struct occroom occrooms[NOCCROOMS];   /* ds38:0022 occupied rooms   */
#ifdef GCWINNT
static int gennextusr=0;           /* ds38:1422 channel to resume from     */
static int gennextocc=0;           /* ds38:1424 occrooms[] slot to resume  */
#else
static int gennextusr;             /* ds38:1422 channel to resume from     */
static int gennextocc;             /* ds38:1424 occrooms[] slot to resume  */
#endif

/* Round-robin saving (save_characters() only) */
#ifdef GCWINNT
static int savenextusr=0;          /* ds38:1426 next channel to save       */
#else
static int savenextusr;            /* ds38:1426 next channel to save       */
#endif

/* Sysop emulation test mode */
static int emulating[NEMULATE];    /* ds38:1428 1 = channel is emulated    */

/*
Clears the sysop's emulation flags, so that no channel starts out in
the "emulation" test mode.  Called once at start-up by init__wccmmud
(3:1A77).
*/
void EXPORT
init_emulation(void)               /* no channel is emulated at start-up   */
{
     int i;

     /* the compiler turns this loop into one "rep stosw" (6:0012)         */
     for (i=0 ; i < NEMULATE ; i++) {
          emulating[i]=0;
     }
}

/*
Puts a channel into emulation mode: from the next medium cycle on, the
routine generate_autoplay_input() types random game commands for it,
as if the player were at the keyboard.  The sysop starts it with a
SYSOP command (cmd_sysop, 23:4CC2).  The channel number is not range
checked here (emulating[] has NEMULATE entries).
*/
void EXPORT
start_emulation(                   /* start typing commands for a channel  */
int unum)                          /*   channel to emulate                 */
{
     emulating[unum]=1;
}

/*
Takes a channel out of emulation mode (SYSOP command, cmd_sysop
23:4DBA).
*/
void EXPORT
stop_emulation(                    /* stop typing commands for a channel   */
int unum)                          /*   channel to release                 */
{
     emulating[unum]=0;
}

/*
Lists the channels in emulation mode for the sysop who asked (SYSOP
command, cmd_sysop 23:4CD2): one line per channel, "channel -- name",
in light blue.  The colour code is put in the output buffer first and
goes out with the first line; when no channel is emulated nothing is
sent and the code stays in the buffer for the next message (inferred
from the code: nothing flushes it).
*/
void EXPORT
show_current_emulations(void)      /* list the emulated channels           */
{
     int unum;

     /* fresh line, light blue text                                        */
     prf(ANSI_CLRLINE ANSI_LTBLUE);
     for (unum=0 ; unum < nterms ; unum++) {
          if (emulating[unum]) {
               /* "channel -- user name", sent to the sysop at once        */
               prf("%d -- %s\r",unum,get_user_name(unum));
               tell_user(usrnum);
          }
     }
}

/*
The emulation test mode at work.  Called once per medium cycle by the
medium cycle routine, background_medium().  For every channel the sysop
put into emulation mode (start_emulation()) and whose player is in the
realm, it makes up one game command and feeds it to the kernel's input
handler exactly as if the player had typed it.  The kernel's genrdn(a,b)
returns a number from a to b-1 (SDK BBSUTILS.C), so:

  * 5 times in 11 (genrdn(0,11) gives 6..10) one of STATUS, a talk
    line, a yell, INVENTORY, TOPTEN, HIDE, PARTY, or ATTACK on the
    first monster in the room (BREAK when the player is already in
    auto-combat);
  * otherwise a move through one of the room's exits (exit n is taken
    with a chance of 50+5*n percent), or the command EXITS when none
    is chosen.

The command is echoed to the channel as "->AutoPlay<- :command", then
placed in input[] and run with parsin() and hdlinp(), the kernel's input
line routines, with the channel made current.  A channel whose player
has left the realm drops out of emulation mode.

(sic) When the ATTACK roll comes up and the room holds no monster,
input[] is left as it was, so whatever line was typed last on this
channel is run again.
*/
STATIC void
generate_autoplay_input(void)      /* type commands for emulated channels  */
{
     int unum;
     int i;
     struct room *rm;
     struct actmon *mon;
     int rnd;
#ifdef GCWINNT
     unum=0;
     unum=0;
     unum=0;
     unum=0;
     unum=0;
     unum=0;
     unum=0;
     unum=0;
#else

#endif
     /* show "making autoplay input" on the sysop's status line            */
     update_sysop_status(UST_AUTOPLAY);
     for (unum=0 ; unum < nterms ; unum++) {
          /* only channels the sysop put into emulation mode               */
          if (emulating[unum]) {
               if (user_is_in_game(unum)) {
                    /* 6..10 of 0..10: a command; 0..5: a move             */
                    rnd=genrdn(0,11);
                    if (rnd >= 6) {
                         /*
                         One of the commands below.  genrdn(0,8) gives
                         0..7, so the default (LOOK) is never chosen:
                         the code is there, but no roll reaches it.
                         */
                         rnd=genrdn(0,8);
                         switch (rnd) {
                         default:
                              /* look at the room (never reached)          */
                              strcpy(input,"LOOK");
                              break;
                         case 0:
                              /* show the character's statistics           */
                              strcpy(input,"STATUS");
                              break;
                         case 1:
                              /* talkchar is the "say" prefix character    */
                              sprintf(input,"%cHi there, how are you?",
                                      talkchar);
                              break;
                         case 2:
                              /* yellchar is the "yell" prefix character   */
                              sprintf(input,"%cHelp me!  I'm lost!",
                                      yellchar);
                              break;
                         case 3:
                              /* list what the character carries           */
                              sprintf(input,"INVENTORY");
                              break;
                         case 4:
                              /* the top players list                      */
                              sprintf(input,"TOPTEN");
                              break;
                         case 5:
                              /* try to hide in the room                   */
                              sprintf(input,"HIDE");
                              break;
                         case 6:
                              /* show the party                            */
                              sprintf(input,"PARTY");
                              break;
                         case 7:
                              /* fight something, or stop fighting         */
                              if (!is_inside_autocombat(unum)) {
                                   /*
                                   Attack the first monster found in the
                                   player's room.  (sic) The room
                                   pointer is not checked for NULL.
                                   */
                                   rm=get_room_data(get_user_room(unum),
                                                    get_user_map(unum));
                                   for (i=0 ; i < NROOMMONS ; i++) {
                                        if (rm->monsters[i] != 0) {
                                             mon=get_monster_data(
                                                  rm->monsters[i]);
                                             if (mon != NULL) {
                                                  sprintf(input,"ATTACK %s",
                                                          mon->name);
                                                  i=NROOMMONS;
                                             }
                                        }
                                   }
                              }
                              else {
                                   /* already fighting: stop instead       */
                                   sprintf(input,"BREAK");
                              }
                              break;
                         }
                    }
                    else {
                         /*
                         Walk somewhere: try the exits in direction
                         order; exit n is taken with a chance of
                         50+5*n percent.  If no exit is picked, the
                         command is EXITS (list the exits).
                         */
                         rm=get_room_data(get_user_room(unum),
                                          get_user_map(unum));
                         strcpy(input,"EXITS");
                         if (rm != NULL) {
                              for (i=0 ; i < NDIRS ; i++) {
                                   if (rm->exits[i] != 0
                                    && genrdn(0,100) < i*5+50) {
                                        strcpy(input,dirabbrs[i]);
                                        i=NDIRS;
                                   }
                              }
                         }
                    }
                    /* show the channel what is being typed for it, then   */
                    /* run the command as the channel's own input          */
                    prf("->AutoPlay<- :%s\r",input);
                    tell_user(unum);
                    parsin();
                    curusr(unum);
                    hdlinp();
               }
               else {
                    /* the player has left the realm: stop emulating       */
                    emulating[unum]=0;
               }
          }
     }
     update_sysop_status(UST_IDLE);
}

/*
The energy cycle, run every secenergy seconds (5 by default) through the
module's own timer queue; it re-arms itself with my_rtkick().  It starts
a new combat round:

  1. every player in the realm gets a new round of energy
     (energy_update_character());
  2. every active monster in the cache gets its energy back and drops
     its target (energy_update_monster());
  3. the round's combat is fought: backstabs first, then players'
     auto-combat and monster attacks, in an order chosen at random
     (60% players first, 40% monsters first);
  4. every player may cast again (PS_CANCAST), and a player attacked
     in the round just ended (ST2_ATTACKED) is "spotted" for the coming
     one (ST_SPOTTED: hiding and sneaking are harder); everybody else
     loses the spotted mark.

Then it re-arms itself for the next round.
*/
void EXPORT
background_energy(void)            /* energy cycle: start a combat round   */
{
     int unum;
     int slot;
     struct actmon *mon;
     struct player *plr;

     /* show "energy cycle" on the sysop's status line                     */
     update_sysop_status(UST_ENERGY);
     /* new energy for every player in the realm                           */
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               energy_update_character(unum);
          }
     }
     /* and for every monster in the cache (number 0 or 65535 = free slot) */
     for (slot=0 ; slot < monsbuf ; slot++) {
          mon=mem_get_monster(slot);
          if (mon != NULL && mon->number != 0L && mon->number != FREEMON) {
               energy_update_monster(mon);
          }
     }
     /* fight the round: backstabs, then players and monsters in random    */
     /* order                                                              */
     do_backstab_autocombat();
     if (genrdn(0,100) < PLRFIRST) {
          /* 60%: the players' auto-combat first                           */
          do_autocombat();
          do_monster_combat();
     }
     else {
          /* 40%: the monsters strike first                                */
          do_monster_combat();
          do_autocombat();
     }
     /* end of round bookkeeping for every player                          */
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               plr=get_player(unum);
               if (plr != NULL) {
                    plr->settings|=PS_CANCAST;
                    /* attacked last round: spotted in this one            */
                    if (plr->status2&ST2_ATTACKED) {
                         plr->status|=ST_SPOTTED;
                         plr->status2&=~ST2_ATTACKED;
                    }
                    else {
                         plr->status&=~ST_SPOTTED;
                    }
               }
          }
     }
     /* run again after secenergy fast ticks; status line back to idle     */
     my_rtkick(secenergy,background_energy);
     update_sysop_status(UST_IDLE);
}

/*
Gives one player the energy for a new combat round (called for every
player in the realm by background_energy()).  One round's worth
(maxenergy) is added to the energy left over.  Outside auto-combat the
result is then cut back to one round's worth; in auto-combat the left
over energy carries into the new round.  A player whose auto-combat
target has left the room (ST_TARGETGONE) and who still has at least a
round's worth gets nothing.  A player whose encumbrance is over 66%
gets no moves this round (moves meaning inferred).  Finally the
auto-combat state is checked (validate_auto_combat()) and the "just
arrived" mark of the last round is cleared.
*/
void EXPORT
energy_update_character(           /* new round of energy for a player     */
int unum)                          /*   channel of the player              */
{
     struct player *plr;

     plr=get_player(unum);
     if (plr != NULL) {
          /* a new round: no longer "just arrived" in the room             */
          plr->status&=~ST_JUSTARRIVED;
          /* top up, unless the target is gone and energy is still full    */
          if (plr->energy < plr->maxenergy
           || !(plr->status&ST_TARGETGONE)) {
               plr->energy+=plr->maxenergy;
               /* carry-over is capped at one round, except in combat      */
               if (plr->energy > plr->maxenergy
                && !is_inside_autocombat(unum)) {
                    plr->energy=plr->maxenergy;
               }
          }
          /* heavily encumbered (over 66 percent): no moves this round     */
          if (plr->encumpct > HEAVYLOAD) {
               plr->moves=0;
          }
          /* is the player's auto-combat still valid?                      */
          validate_auto_combat(unum);
     }
}

/*
Gives one active monster the energy for a new combat round (called for
every monster in the cache by background_energy()).  A monster below
its round's energy gets one round's worth added (it may end up with up
to two rounds' worth); one above it is cut back to one round.  The
monster also forgets the player it was fighting (target -1), so that a
new target is chosen in the coming round.  Any change marks the cache
slot dirty so that it is written back to WCCACMSR.

The function reads energy and maxenergy into locals first; the fragment
work found that working on the record fields directly does not compile
to the original's bytes.
*/
void EXPORT
energy_update_monster(             /* new round of energy for a monster    */
struct actmon *mon)                /*   monster cache slot                 */
{
     int energy,maxenergy;

     energy=mon->energy;
     maxenergy=mon->maxenergy;
     /* below one round: add a round; above one round: cut back to one     */
     if (energy < maxenergy) {
          mon->dirty=1;
          mon->energy+=maxenergy;
     }
     else if (energy > maxenergy) {
          mon->dirty=1;
          mon->energy=maxenergy;
     }
     /* no current opponent                                                */
     if (mon->target != -1) {
          mon->dirty=1;
          mon->target=-1;
     }
}

/*
Random monster texts ("the orc grunts").  Called once per slow cycle
by the routine background_slow() with a roll of 0..99; on a roll of
NOEVENT (95) or more nothing happens.  Otherwise the players are visited in the
shuffled order of mappings[] (see shuffle_mappings()), and for each
monster in a player's room whose known-monster record names a random
event text block (monster.randtext), that block is read.  Its lines
have the form "chance text": the first line whose chance is greater
than a fresh roll of 0..99 is shown to everybody in the room, and the
cycle ends.  At most 22 monsters are looked at per cycle (the count
test is cnt++ > 20).  A room entry that names a monster which no
longer exists is reported as an internal error and removed from the
room.  A room with several players is visited once for each of them.
*/
void EXPORT
perform_random_event(              /* show a random monster text           */
int roll)                          /*   0..99; 95 and up = no event        */
{
     int unum;
     int i;
#ifdef GCWINNT
     int rnd;
#endif
     int idx;
#ifndef GCWINNT
     int rnd;
#endif
     struct player *plr;
     struct room *rm;
     struct actmon *mon;
     struct monster *kmon;
     struct textblk *blk;
     char *cp;
     int cnt;
     int lines;
#ifdef GCWINNT
     i=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     idx=0;
     rm=NULL;
     rm=NULL;
#else

#endif
     /* a work buffer for the text blocks, given back at the end           */
     blk=allocate_text_block();
     cnt=0;
     if (roll < NOEVENT) {
          for (idx=0 ; idx < nterms ; idx++) {
               /* the next channel in the shuffled order                   */
               unum=mappings[idx];
               /* only players in the realm, standing in a valid room      */
               if (!user_is_in_game(unum)) {
                    continue;
               }
#ifdef GCWINNT
               else {
                    plr=get_player(unum);
                    if (plr == NULL) {
                         continue;
                    }
#else
               plr=get_player(unum);
               if (plr == NULL) {
                    continue;
#endif
               }
               rm=get_room_data(plr->room,plr->map);
               if (rm == NULL) {
                    continue;
               }
               /* every monster standing in the player's room              */
               for (i=0 ; i < NROOMMONS ; i++) {
                    if (rm->monsters[i] == 0) {
                         continue;
                    }
                    mon=get_monster_data(rm->monsters[i]);
                    if (mon != NULL) {
                         /* does its kind have a random-event text block?  */
                         kmon=get_known_monster_data(mon->knownnum);
                         if (kmon != NULL && kmon->randtext != 0
                          && get_text_block(kmon->randtext,0,blk)) {
                              /*
                              Pick the first line whose leading number
                              beats the roll (at most 30 lines are read).
                              Only the low 16 bits of the number are
                              compared.
                              */
                              rnd=genrdn(0,100);
                              cp=strtok(blk->text,"\r\n");
                              lines=0;
                              while (cp != NULL && lines < 30) {
                                   lines++;
                                   /* the line starts with its chance      */
                                   if ((int)atol(cp) > rnd) {
                                        cp=strchr(cp,' ');
                                        if (cp != NULL) {
                                             /* show the text after the    */
                                             /* number to the whole room   */
                                             cp++;
                                             prf(ANSI_CLRLINE);
                                             prf("%s\r",cp);
                                             tell_room(plr->map,plr->room,
                                                       -1,-1,TRN_ALWAYS,
                                                       TRB_ALL,TELL_PROMPT,
                                                       TELL_NOCOLOR);
#ifdef GCWINNT
                                             free_text_block(blk);
                                             return;
#else
                                             goto done;
#endif
                                        }
                                   }
                                   else {
                                        /* roll not beaten: next line      */
                                        cp=strtok(NULL,"\r\n");
                                   }
                              }
                         }
                    }
                    else {
                         /* stale room entry: report it and remove it      */
                         internal_error("Removing monster?",-1);
                         rm->monsters[i]=0;
                         rm->changed=1;
                    }
                    /* limit the work done in one cycle                    */
                    if (cnt++ > 20) {
#ifdef GCWINNT
                         free_text_block(blk);
                         return;
#else
                         goto done;
#endif
                    }
               }
          }
     }
#ifndef GCWINNT
     /* an event was shown, the limit was reached, or nothing happened     */
done:
#endif
     free_text_block(blk);
}

/*
The slow cycle, run every secslow seconds (30 by default); it re-arms
itself with the module timer, my_rtkick(), which counts fast ticks of
secfast seconds (1 by default).  It reshuffles the channel order, runs
the slow updates of players and monsters (regeneration, poison,
credits), restocks the shops on every 21st run, puts fresh random
letters into the three copies of the direction names (see dirnames[] in
LJNTABLE), may show a random monster text, and adjusts the polling rate
(pollrate) to the number of records written back since the last slow
cycle.
*/
void EXPORT
background_slow(void)              /* slow cycle                           */
{
     int i;

     /* show "slow cycle" on the sysop's status line                       */
     update_sysop_status(UST_SLOW);
     /* new random order of the channels, then the slow updates            */
     shuffle_mappings();
     slow_update_characters();
     slow_update_monsters();
     /* restock the shops on every 21st slow cycle                         */
     restockcnt++;
     if (restockcnt > RESTOCKSLOW) {
          restockcnt=0;
          restock_items();
     }
     /*
     A new random capital letter (followed by a backspace) in each
     direction name, so that movement messages rarely have the same
     bytes twice (anti-script measure, inferred; see LJNTABLE).
     genrdn('A','Z') gives 'A' to 'Y': Z is never used.
     */
     for (i=0 ; i < NDIRS ; i++) {
          dirnames[i][1]=genrdn('A','Z');
          dirnames2[i][2]=genrdn('A','Z');
          dirnames3[i][3]=genrdn('A','Z');
     }
     /* maybe a random monster text (roll 0..99)                           */
     perform_random_event(genrdn(0,100));
     /*
     Polling rate: with many records written back (over 50) since the
     last slow cycle, raise pollrate by 50 (while it is under 10000);
     with few (under 10), lower it by 50, but only while it is above the
     configured value curpollrate.  Then start counting again.
     */
     if (btvsaves > 50) {
          if (pollrate < 10000) {
               pollrate+=50;
          }
     }
     else if (btvsaves < 10) {
          if (pollrate > curpollrate) {
               pollrate-=50;
          }
     }
     btvsaves=0;
     /* run again after secslow fast ticks; status line back to idle       */
     my_rtkick(secslow,background_slow);
     update_sysop_status(UST_IDLE);
}

/*
The medium cycle, run every secmed seconds (3 by default); it re-arms
itself with the module timer, my_rtkick().  It runs the medium updates
of players (spell rounds, room spells) and monsters (spell rounds,
death, wandering), then the emulation test mode's typed commands.
*/
void EXPORT
background_medium(void)            /* medium cycle                         */
{
     /* status line, the medium updates and the emulated channels          */
     update_sysop_status(UST_MEDIUM);
     medium_update_characters();
     medium_update_monsters();
     generate_autoplay_input();
     /* run again after secmed fast ticks; status line back to idle        */
     my_rtkick(secmed,background_medium);
     update_sysop_status(UST_IDLE);
}

/*
The fast cycle.  Unlike the other cycles it runs on the kernel's own
timer (rtkick(), every secfast seconds, 1 by default), and it only does
its work when bit 0 of cycflags is set (set by the module's system-cycle
routine, majormud_syscyc() in LJNGAME, and cleared here), so that it
never runs twice without a kernel cycle in between (purpose inferred).
It counts the fast tick (kicktick, the clock of the module's own timer
queue), runs the timers that are due (perform_kicks()) and the fast
updates of players and monsters.
*/
void EXPORT
background_fast(void)              /* fast cycle and module timer clock    */
{
     if (!(cycflags&1)) {
          /* no kernel cycle since the last time: just wait again          */
          rtkick(secfast,background_fast);
     }
     else {
          /* one more fast tick: run the module timers that are due        */
          update_sysop_status(UST_FAST);
          kicktick++;
          perform_kicks();
          fast_update_characters();
          fast_update_monsters();
          /* re-arm, back to idle, and wait for the next kernel cycle      */
          rtkick(secfast,background_fast);
          update_sysop_status(UST_IDLE);
          cycflags&=~1;
     }
}

/*
Takes a node for the module's timer queue from the free list.  When the
free list is empty, a block of KICKBLOCK (100) nodes is allocated with
the kernel's alczer() and chained into a new free list first; the nodes
are never given back to the heap.  Returns the node with its next
pointer cleared, or NULL when that allocation fails.
*/
STATIC struct kick *
alloc_kick_node(void)              /* get a free timer queue node          */
{
     struct kick *node;
     int i;

     node=NULL;
     if (kickfree != NULL) {
          /* take the first free node                                      */
          node=kickfree;
          kickfree=kickfree->next;
          node->next=NULL;
     }
     else {
          /* the free list is empty: allocate a new block of nodes         */
          kickfree=(struct kick *)alczer(KICKBLOCK*sizeof(struct kick));
#ifdef GCWINNT
          if (kickfree != NULL) {
               node=kickfree;
               for (i=1 ; i < KICKBLOCK ; i++) {
                    node->next=node+1;
                    node=node->next;
               }
               node->next=NULL;
               node=kickfree;
               kickfree=node->next;
               node->next=NULL;
#else
          if (kickfree == NULL) {
               return(node);                         /* still NULL here    */
#endif
          }
#ifndef GCWINNT
          /* chain the block's nodes into a list, in address order         */
          node=kickfree;
          for (i=1 ; i < KICKBLOCK ; i++) {
               node->next=node+1;
               node=node->next;
          }
          node->next=NULL;
          /*
          Take the first node of the new block, as above.  node and
          kickfree are the same node here, so the pointer built below
          (node's segment, kickfree's offset) is simply kickfree: the
          statement does the same as "kickfree=kickfree->next".  It is
          written with MK_FP/FP_SEG/FP_OFF because that is the form that
          compiles to the original's bytes (6:0B44: mov es,[bp-2]; mov
          bx,[8]), as in the node pools of LJNRSTK, LJNEXITS and LJNPEND
          (inferred: how the original source wrote it is not known).
          */
          node=kickfree;
          kickfree=((struct kick *)MK_FP(FP_SEG(node),
                                         FP_OFF(kickfree)))->next;
          node->next=NULL;
#endif
     }
     return(node);
}

/*
Puts a timer queue node back on the free list (after its routine ran,
or when it could not be queued).
*/
STATIC void
free_kick_node(                    /* return a node to the free list       */
struct kick *node)                 /*   node, NULL = nothing to do         */
{
     /* push the node on the front of the free list                        */
     if (node != NULL) {
          node->next=kickfree;
          kickfree=node;
     }
}

/*
Runs the module timers that are due.  Called by background_fast() once
per fast tick, after kicktick has been counted up.  The queue is sorted
soonest first, so it takes nodes from the front while their time has
come (when <= kicktick), calls each node's routine and frees the node.
At most MAXKICKRUN (1000) timers run in one tick; the rest wait for the
next.  The node stays at the head of the queue while its routine runs,
so a routine that arms a new timer (as every cycle does, through
my_rtkick()) has it linked in behind that node.
*/
void EXPORT
perform_kicks(void)                /* run the module timers that are due   */
{
     struct kick *node;
     int cnt;

     cnt=0;
     /* the head of the queue is always the timer due soonest              */
     while (kickqueue != NULL && kickqueue->when <= kicktick
         && cnt < MAXKICKRUN) {
          cnt++;
          /* call the routine, then unlink the node and free it            */
          node=kickqueue;
          if (kickqueue->rou != NULL) {
               (*kickqueue->rou)();
          }
          kickqueue=node->next;
          free_kick_node(node);
     }
}

/*
The module's own version of the kernel's rtkick(): calls a routine once
after a delay.  The delay is counted in fast ticks (kicktick, about one
second each, see background_fast()).  The background cycles use it to
re-arm themselves, and LJNGAME, LJNBUFF and LJNEXITS use it too.  The
new node is put into the queue in time order: after the last node due
earlier, so ahead of nodes due at the same tick (unless the head itself
is due then: the new node then goes right after the head).  If no node
can be had, the call is silently dropped.
*/
void EXPORT
my_rtkick(                         /* call a routine after some fast ticks */
int time,                          /*   delay in fast ticks                */
void (*rouptr)())                  /*   routine to call                    */
{
     struct kick *node;
     struct kick *cur;
     struct kick *prev;
#ifndef GCWINNT

#endif
     node=alloc_kick_node();
     if (node != NULL) {
          /* due time: now plus the delay (the delay is sign-extended)     */
#ifdef GCWINNT
          node->when=kicktick+time;
#else
          node->when=time+kicktick;
#endif
          node->rou=rouptr;
          node->next=NULL;
          if (kickqueue == NULL) {
               /* empty queue: the node is the whole queue                 */
               kickqueue=node;
          }
          else if (kickqueue->when > node->when) {
               /* due before everything else: new head                     */
               node->next=kickqueue;
               kickqueue=node;
          }
          else {
               /* find the last node due before the new one                */
               cur=kickqueue;
#ifdef GCWINNT
               prev=cur;
#else
               prev=kickqueue;
#endif
               while (cur != NULL && cur->when < node->when) {
                    /*
                    Step on: the same as "cur=cur->next" (prev == cur
                    here), written with prev's segment and cur's offset
                    because that form compiles to the original's bytes
                    (6:0CF6: mov es,[bp-0Ah]; mov bx,[bp-8]); see
                    alloc_kick_node().
                    */
                    prev=cur;
#ifdef GCWINNT
                    cur=prev->next;
#else
                    cur=((struct kick *)MK_FP(FP_SEG(prev),
                                              FP_OFF(cur)))->next;
#endif
               }
               /* link the new node in after prev                          */
               if (prev != NULL) {
                    node->next=prev->next;
                    prev->next=node;
               }
               else {
                    /* cannot happen: prev starts at the queue head        */
                    free_kick_node(node);
               }
          }
     }
}

/*
The monster creation cycle, run every seccreate seconds (5 by default;
the sysop can change it); it re-arms itself with the module timer,
my_rtkick().  New monsters appear near
the players (generate_monsters_near_users()).
*/
void EXPORT
background_monster_create(void)    /* monster creation cycle               */
{
     /* status line, then spawn monsters near the players                  */
     update_sysop_status(UST_MONCREATE);
     generate_monsters_near_users();
     /* run again after seccreate fast ticks; status line back to idle     */
     my_rtkick(seccreate,background_monster_create);
     update_sysop_status(UST_IDLE);
}

/*
The "other" cycle, run every secoth seconds (SECOTH option; the game
rounds it down to whole minutes, at least 60); it re-arms itself with
the module timer, my_rtkick().  It saves some of the players' records
(save_characters()).
*/
void EXPORT
background_other(void)             /* save cycle for player records        */
{
     /* status line, then save the next few player records                 */
     update_sysop_status(UST_OTHER);
     save_characters();
     /* run again after secoth fast ticks; status line back to idle        */
     my_rtkick(secoth,background_other);
     update_sysop_status(UST_IDLE);
}

/*
The buffer save cycle, run every secbuff seconds (SECBUFF option); it
re-arms itself with the module timer, my_rtkick().  It asks for a full
sweep of the record caches (savereqs, at most one waiting) and writes
back the next cache buffer (save_next_buffer() in LJNBUFF).
*/
void EXPORT
background_save_buffers(void)      /* buffer save cycle                    */
{
     update_sysop_status(UST_SAVEBUFS);
     /* request one sweep, unless one is already waiting                   */
     if (savereqs < 1) {
          savereqs++;
     }
     save_next_buffer();
     /* run again after secbuff fast ticks; status line back to idle       */
     my_rtkick(secbuff,background_save_buffers);
     update_sysop_status(UST_IDLE);
}

/*
The inactivity check, run every "inactive" seconds (INACTIVE option);
it re-arms itself with the module timer, my_rtkick().  Every user in
the module carries a warning mark (USF_INACTWARN in ustate[]) that this
check sets and that typing clears (ljngame_sttrou(), execute_input() and
load_player() clear it).  A user who still has the mark at the next
check has typed nothing for a whole period and is disconnected with the
INACHUP message ("You have been inactive for too long.   Bye!"), unless
the user holds the sysop key (uflags[].sysop; such a user simply keeps
the mark).  Unlike the other cycles it does not touch the status line.
*/
void EXPORT
background_inactivity(void)        /* hang up users who type nothing       */
{
     int unum;
     int oldusr;

     /* remember the current channel; curusr() changes it below            */
     oldusr=usrnum;
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_module(unum)) {
               curusr(unum);
               if ((ustate[unum].flags&USF_INACTWARN)
                && !uflags[unum].sysop) {
                    /*
                    Idle for a whole period: send them away.  The
                    substate is first set to the main menu, outside the
                    realm (purpose inferred: the logoff then treats the
                    user as not playing).  INACHUP is a WCCMMUD.MSG text,
                    hence the message block switch around byenow().
                    */
                    if (usrptr != NULL) {
                         usrptr->substt=SUBST_MAIN_MENU;
                    }
                    setmbk(mudmb);
                    byenow(INACHUP);
                    rstmbk();
                    rebuild_user_list();
               }
               else {
                    /* mark: must type something before the next check     */
                    ustate[unum].flags|=USF_INACTWARN;
               }
          }
     }
     /* back to the channel that was current; run again later              */
     curusr(oldusr);
     my_rtkick(inactive,background_inactivity);
}

/*
Slow update of every channel (called by background_slow()): each
channel is made current, its credit use is charged
(deduct_exempt_credits()), and a player in the realm gets the slow
update (slow_update_character(): regeneration, poison, light sources).
*/
void EXPORT
slow_update_characters(void)       /* slow pass over all channels          */
{
     int unum;
     int oldusr;

     /* remember the current channel; curusr() changes it below            */
     oldusr=usrnum;
     for (unum=0 ; unum < nterms ; unum++) {
          /* every channel is charged, in the realm or not                 */
          curusr(unum);
          deduct_exempt_credits(unum);
          if (user_is_in_game(unum)) {
               slow_update_character(unum);
          }
     }
     curusr(oldusr);
}

/*
Medium update of every player in the realm (called by the medium
cycle, background_medium()).  altpass flips on every call, so that the
room spells, which medium_update_character() applies only when altpass
is set, hit the players on every other medium cycle.
*/
void EXPORT
medium_update_characters(void)     /* medium pass over the players         */
{
     int unum;
     int oldusr;

     /* remember the current channel; curusr() changes it below            */
     oldusr=usrnum;
     /* every other pass is a room-spell pass                              */
     if (altpass) {
          altpass=0;
     }
     else {
          altpass=1;
     }
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               curusr(unum);
               medium_update_character(unum);
          }
     }
     curusr(oldusr);
}

/*
Fast update of every player in the realm (called by background_fast()
once per fast tick).
*/
void EXPORT
fast_update_characters(void)       /* fast pass over the players           */
{
     int unum;
     int oldusr;

     /* remember the current channel; curusr() changes it below            */
     oldusr=usrnum;
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               curusr(unum);
               fast_update_character(unum);
          }
     }
     curusr(oldusr);
}

/*
Starts a slow monster pass (called by background_slow()).  The passes
over the monster cache are spread out: each call of the step routine
(slow_update_next_monster()) handles one cache slot, and the module's
per-user polling routine (ljngame_user_polling_routine, 3:21F2) keeps
calling it between cycles until the pass has gone round the whole
cache.  slowmoncycle numbers the passes so that a monster gets one slow
update per pass; slowmonpend says that a pass is under way (it never
goes above 1).
*/
void EXPORT
slow_update_monsters(void)         /* start a slow pass over the monsters  */
{
     /* a new pass number; one pass may be pending at a time               */
     slowmoncycle++;
     if (slowmonpend < 1) {
          slowmonpend++;
     }
     slow_update_next_monster();
}

/*
One step of the slow monster pass: the slow update of the monster in
the next cache slot (if the slot holds one).  When the last slot has
been done, the pass ends.  Also called by the polling routine.
*/
void EXPORT
slow_update_next_monster(void)     /* slow update of the next cache slot   */
{
     struct actmon *mon;

     /* nothing to do when no pass is under way                            */
     if (slowmonpend > 0) {
          /* number 0 or 65535 marks a free cache slot                     */
          mon=mem_get_monster(slowmonslot);
          if (mon != NULL && mon->number != 0L && mon->number != FREEMON) {
               slow_update_monster(mon);
          }
          /* past the last slot: the pass is complete                      */
          slowmonslot++;
          if (slowmonslot >= monsbuf) {
               slowmonslot=0;
               slowmonpend--;
          }
     }
}

/*
Starts a medium monster pass (called by background_medium()), in the
way slow_update_monsters() describes.  It also resets the count of
monsters that have wandered off during the pass (MAXMOVERS at most;
see medium_update_monster()).
*/
void EXPORT
medium_update_monsters(void)       /* start a medium pass over monsters    */
{
     /* one pass may be pending at a time; nobody has moved yet            */
     if (mediummonpend < 1) {
          mediummonpend++;
     }
     mediummoved=0;
     medium_update_next_monster();
}

/*
One step of the medium monster pass (see slow_update_next_monster()).
*/
void EXPORT
medium_update_next_monster(void)   /* medium update of the next slot       */
{
     struct actmon *mon;

     if (mediummonpend > 0) {
          /* update the monster in this slot, if any                       */
          mon=mem_get_monster(mediummonslot);
          if (mon != NULL && mon->number != 0L && mon->number != FREEMON) {
               medium_update_monster(mon);
          }
          /* past the last slot: the pass is complete                      */
          mediummonslot++;
          if (mediummonslot >= monsbuf) {
               mediummonslot=0;
               mediummonpend--;
          }
     }
}

/*
Starts a fast monster pass (called by background_fast()), in the way
the slow one does (see slow_update_monsters()).
*/
void EXPORT
fast_update_monsters(void)         /* start a fast pass over the monsters  */
{
     /* one pass may be pending at a time                                  */
     if (fastmonpend < 1) {
          fastmonpend++;
     }
     fast_update_next_monster();
}

/*
One step of the fast monster pass (see slow_update_next_monster()).
Only monsters that are following a player get the fast update.
*/
void EXPORT
fast_update_next_monster(void)     /* fast update of the next cache slot   */
{
     struct actmon *mon;

     if (fastmonpend > 0) {
          /* a monster in this slot that is following a player?            */
          mon=mem_get_monster(fastmonslot);
          if (mon != NULL && mon->number != 0L && mon->number != FREEMON
           && mon->following[0] != '\0') {
               fast_update_monster(mon);
          }
          /* past the last slot: the pass is complete                      */
          fastmonslot++;
          if (fastmonslot >= monsbuf) {
               fastmonslot=0;
               fastmonpend--;
          }
     }
}

/*
The slow update of one active monster (once per slow monster pass; also
called by attack_user_monster, 9:39F5): poison takes its toll, and a
wounded monster regenerates hpregen hit points, up to its maximum.  The
monster's last move direction is forgotten.  The pass number is stored
in the monster (lastupd), so that it is not updated twice in one pass.

The function first reads the WCCACMSR record with the highest key into
a local buffer and never uses it, and tests a status that is always 0;
both look like the remains of older code (inferred).  The read is kept
because it is in the original (a Btrieve call on every slow update).
*/
void EXPORT
slow_update_monster(               /* poison and regeneration of a monster */
struct actmon *mon)                /*   monster cache slot, NULL = none    */
{
     int rc;
     struct actmon last;

     rc=0;
     /* (sic) reads the last active monster record (key 0), result unused  */
#ifdef GCWINNT
     dfaSetBlk(acmonbb);
     dfaAcqHI(&last,0);
     dfaRstBlk();
#else
     setbtv(acmonbb);
     ahibtv(&last,0);
     rstbtv();
#endif
     /* a real monster, not yet updated in this slow pass                  */
     if (mon != NULL && rc == 0 && mon->lastupd != slowmoncycle) {
          mon->lastupd=slowmoncycle;
          /* any direction may be taken again (see medium_update_monster)  */
          mon->lastdir=-1;
          /* poison: lose that many hit points                             */
          if (mon->poison > 0) {
               mon->hp-=mon->poison;
               mon->dirty=1;
          }
          /* regenerate, up to the maximum                                 */
          if (mon->hp < mon->maxhp) {
               mon->dirty=1;
               mon->hp=mon->hp+mon->hpregen;
               if (mon->hp > mon->maxhp) {
                    mon->hp=mon->maxhp;
               }
          }
     }
}

#ifdef GCWINNT
/*
The medium update of one active monster (once per medium monster
pass):

  1. Spells in effect count down one round; each round the spell's
     effect is applied again (perform_routine_spell_monster_upkeep()), and
     a spell that has run out is ended
     (perform_spell_termination_monster_upkeep()).
  2. A monster at negative hit points (killed by a spell, poison...)
     dies: check_kill_monster() removes it, and its experience is
     shared out with no killer named (unum -1; meaning of the -1
     arguments inferred).
  3. A monster that follows nobody may move.  One that hunts another
     monster heads towards it.  Otherwise it depends on the type:
     Lair and NPC monsters stay; a Guard wanders when it was changed
     this round (dirty) or the pass still has a mover place; any other
     type wanders with a chance of (100-followpct)/2 percent while the
     pass has a mover place.  At most MAXMOVERS (3) wanderers are
     counted per medium pass.  A monster that fought this round, a
     charmed one and a confused one do not wander, and none takes the
     direction stored in lastdir (its last move; cleared by every slow
     update).
  4. The monster's "fought this round" mark is cleared.

Every move is made with move_monster(monster,direction,-1,0): no player
caused the move and the monster is not following a group leader.
*/
#else
/*
The medium update of one active monster (once per medium monster
pass):

  1. Spells in effect count down one round; each round the spell's
     effect is applied again (perform_routine_spell_monster_up()), and
     a spell that has run out is ended
     (perform_spell_termination_monste()).
  2. A monster at negative hit points (killed by a spell, poison...)
     dies: check_kill_monster() removes it, and its experience is
     shared out with no killer named (unum -1; meaning of the -1
     arguments inferred).
  3. A monster that follows nobody may move.  One that hunts another
     monster heads towards it.  Otherwise it depends on the type:
     Lair and NPC monsters stay; a Guard wanders when it was changed
     this round (dirty) or the pass still has a mover place; any other
     type wanders with a chance of (100-followpct)/2 percent while the
     pass has a mover place.  At most MAXMOVERS (3) wanderers are
     counted per medium pass.  A monster that fought this round, a
     charmed one and a confused one do not wander, and none takes the
     direction stored in lastdir (its last move; cleared by every slow
     update).
  4. The monster's "fought this round" mark is cleared.

Every move is made with move_monster(monster,direction,-1,0): no player
caused the move and the monster is not following a group leader.
*/
#endif
void EXPORT
medium_update_monster(             /* spells, death and movement           */
struct actmon *mon)                /*   monster cache slot, NULL = none    */
{
     int i;
     int dir;
     struct spell *spl;
     char moved;
     long exp,number,room,map;

     /* an empty cache slot: nothing to do                                 */
     if (mon == NULL) {
          return;
     }
     moved=0;
     /* spells in effect: one more round, end those that ran out           */
     for (i=0 ; i < NMONSPELLS ; i++) {
          if (mon->spells[i] != 0) {
               /* one round less to run, and the effect is applied again   */
               spl=get_spell_data(mon->spells[i]);
               mon->dirty=1;
               mon->spelldurs[i]--;
               if (spl != NULL) {
#ifdef GCWINNT
                    perform_routine_spell_monster_upkeep(mon,spl,
                                                     mon->spellvals[i]);
#else
                    perform_routine_spell_monster_up(mon,spl,
                                                     mon->spellvals[i]);
#endif
                    /* run out: clear the slot, then end the spell         */
                    if (mon->spelldurs[i] == 0) {
                         mon->spells[i]=0;
#ifdef GCWINNT
                         perform_spell_termination_monster_upkeep(mon,spl,
                                                          mon->spellvals[i]);
#else
                         perform_spell_termination_monste(mon,spl,
                                                          mon->spellvals[i]);
#endif
                    }
               }
          }
     }
     /*
     Dead?  Copy what the experience share needs first, because
     check_kill_monster() frees the cache slot.
     */
     if (mon->hp < 0) {
          exp=mon->exp;
          number=mon->number;
          room=mon->room;
          map=mon->map;
          if (check_kill_monster(mon,-1)) {
               /* share the experience, end every fight against it         */
               distribute_experience(-1,exp,-1,number,room,map);
               kill_autocombat_against_monster(number);
               return;
          }
     }
     /* movement, only for a monster that is not following a player        */
     if (mon->following[0] == '\0') {
          if (mon->hunting != 0) {
               /* head for the monster it hunts                            */
               dir=dir_monster_travelling_coord(mon->hunting,mon->room,
                                                mon->map);
               if (dir != -1 && !check_monster_confusion(mon)) {
                    moved=move_monster(mon->number,dir,-1,0);
               }
          }
          else {
               /* wandering, by monster type                               */
               switch (mon->montype) {
               case MTYPE_LAIR:
               case MTYPE_NPC:
                    /* these never wander                                  */
                    break;
               case MTYPE_GUARD:
                    /*
                    A guard counts as a mover before the confusion test,
                    so a confused guard still uses up a mover place.
                    */
                    if ((mon->dirty || mediummoved < MAXMOVERS)
                     && !(mon->flags&AMF_FOUGHT)
                     && !(mon->flags&AMF_CHARMED)) {
                         mediummoved++;
                         if (!check_monster_confusion(mon)) {
                              /* a random usable exit, but not lastdir     */
                              dir=pick_valid_random_direction(mon->map,
                                                              mon->room);
                              if (mon->lastdir != dir) {
                                   moved=move_monster(mon->number,dir,-1,0);
                              }
                         }
                    }
                    break;
               case MTYPE_WANDERER:
               case MTYPE_LIVING:
               case MTYPE_RANDOM:
               default:
                    /*
                    Wander with a chance of (100-followpct)/2 percent,
                    while the pass has mover places left.
                    */
                    if (mediummoved < MAXMOVERS
                     && !(mon->flags&AMF_FOUGHT)
                     && !(mon->flags&AMF_CHARMED)
                     && genrdn(0,100) < (100-mon->followpct)/2
                     && !check_monster_confusion(mon)) {
                         /* a random usable exit, but not lastdir          */
                         mediummoved++;
                         dir=pick_valid_random_direction(mon->map,
                                                         mon->room);
                         if (mon->lastdir != dir) {
                              moved=move_monster(mon->number,dir,-1,0);
                         }
                    }
                    break;
               }
          }
     }
     /*
     (sic) The result of the move is compared with 2 and nothing is done
     either way: the original keeps the bare compare (6:166B).
     move_monster() answers 2 when there is no such active monster
     (LJNMONST.C), so the compare was probably meant to deal with a
     monster that vanished during the move *(inferred)*.
     */
     if (moved == 2) {
     }
     /* the round is over for this monster                                 */
     mon->flags&=~AMF_FOUGHT;
}

/*
The fast monster pass for one active monster.  fast_update_next_monster()
calls it (6:1212) for the monster cache slots in turn, on the fast
background cycle.  It does three things:

  1. A monster that was knocked down counts down its "down" rounds and
     gets back up when they run out, which the room is told about.
  2. A monster that is following a player (mon->following holds the
     player's name) tries to follow that player when he has left the
     monster's room.  It cannot follow a hidden or sneaking player
     unless it has See Hidden, does not follow a player who only just
     arrived somewhere, stays on its own map, and (unless charmed) only
     follows with its followpct chance.
  3. Every round the monster fails to keep up with the player it
     follows adds to its "inactive" count.  Past GIVEUPRNDS (15) rounds
     it gives up:
     an Angel is removed from the game, any other monster forgets whom
     it was following and, if it was charmed, the charm (the Enslave
     Creature spell) is ended.

Any change sets mon->dirty so that the cache slot is written back.
*/
void EXPORT
fast_update_monster(               /* fast pass for one active monster     */
struct actmon *mon)                /*   monster cache slot, NULL = none    */
{
     int unum;
     int dir;
     struct player *plr;
     struct spell *spl;
     int i;
     int j;
#ifndef GCWINNT

#endif
     /* an empty cache slot: nothing to do                                 */
     if (mon == NULL) {
          return;
     }
     /* a knocked-down monster gets up when its down rounds run out        */
     if (mon->flags&AMF_DOWN) {
          mon->downrounds--;
          if (mon->downrounds <= 0) {
               mon->flags&=~AMF_DOWN;
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("Slightly dazed the %s rises from the floor.\r",mon->name);
               tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
     }
     /* the rest is only for a monster that follows somebody               */
     if (mon->following[0] == '\0') {
          return;
     }
     /* find the followed player by exact name among those online          */
     unum=get_user_number(mon->following,1);
#ifdef GCWINNT
     if (unum == -1) {
          /* the followed player is not online: a lost round               */
          mon->inactive++;
          mon->dirty=1;
     }
     else {
#else
     if (unum != -1) {
#endif
          plr=get_player(unum);
          /*
          Follow the player if it has left the monster's room, the
          monster can see it (not hidden or sneaking, or the monster
          has See Hidden), it is not just arriving somewhere, it is
          on the same map, and the monster wants to (always when
          charmed, otherwise a followpct percent chance).
          */
          if (plr != NULL && plr->room != mon->room
           && (!(plr->hidden || (plr->status&ST_SNEAKING))
            || monster_has_ability(ABL_SEEHIDDEN,0,mon,NULL))
           && !(plr->status&ST_JUSTARRIVED)
           && plr->map == mon->map
           && ((mon->flags&AMF_CHARMED)
            || genrdn(0,100) < mon->followpct)) {
               /* which way did the player go from the monster's room?     */
               /* (-1 = no way known; inferred from the name and use)      */
               dir=dir_player_travelling_coord(unum,mon->room,mon->map);
               /*
               A confused monster stays where it is and is not counted
               as having lost a round; otherwise it walks after the
               player.  No known direction, or a failed move, is a
               round lost.
               */
#ifdef GCWINNT
               if (dir != -1) {
                                   if (!check_monster_confusion(mon)
                                   && !move_monster(mon->number,dir,-1,0)) {
                                        mon->inactive++;
                                        mon->dirty=1;
                                   }
                              }
                              else {
                                   mon->inactive++;
                                   mon->dirty=1;
                              }
#else
               if (dir == -1 || (!check_monster_confusion(mon)
                && !move_monster(mon->number,dir,-1,0))) {
                    mon->inactive++;
                    mon->dirty=1;
               }
#endif
          }
          /*
          Not followed: a lost round if the player is somewhere else.
          A player whose record cannot be had is not counted against
          the monster.
          */
          else if (plr != NULL && plr->room != mon->room) {
               mon->inactive++;
               mon->dirty=1;
          }
#ifndef GCWINNT
     }
     else {
          /* the followed player is not online: a lost round               */
          mon->inactive++;
          mon->dirty=1;
#endif
     }
     /* more than 15 lost rounds: the monster gives up following           */
     if (mon->inactive > GIVEUPRNDS) {
          if (mon->montype != MTYPE_ANGEL) {
               /* forget the player                                        */
               mon->dirty=1;
               mon->inactive=0;
               mon->following[0]='\0';
               if (mon->flags&AMF_CHARMED) {
                    /*
                    A charmed monster is freed: the charm flag goes,
                    and every spell on it that carries Enslave Creature
                    is ended (with its end-of-spell effects).  A spell
                    slot whose spell no longer exists is just cleared.
                    */
                    mon->flags&=~AMF_CHARMED;
                    for (i=0 ; i < NMONSPELLS ; i++) {
                         if (mon->spells[i] != 0) {
                              spl=get_spell_data(mon->spells[i]);
                              if (spl != NULL) {
                                   for (j=0 ; j < NRECABILS ; j++) {
                                        if (spl->abilities[j] == ABL_ENSLAVE) {
#ifdef GCWINNT
                                             perform_spell_termination_monster_upkeep(
                                                  mon,spl,mon->spellvals[i]);
#else
                                             perform_spell_termination_monste(
                                                  mon,spl,mon->spellvals[i]);
#endif
                                             mon->dirty=1;
                                             mon->spells[i]=0;
                                             mon->spellvals[i]=0;
                                             mon->spelldurs[i]=0;
                                        }
                                   }
                              }
                              else {
                                   mon->dirty=1;
                                   mon->spells[i]=0;
                                   mon->spellvals[i]=0;
                                   mon->spelldurs[i]=0;
                              }
                         }
                    }
               }
          }
          else {
               /* an Angel that loses its player leaves the game (the      */
               /* kill time is noted, settime = 1)                         */
               remove_active_monster(mon,1);
          }
     }
}

/*
The slow pass for one player in the game.  slow_update_characters()
calls it (6:0F77) on each slow cycle for every channel that is in the
realm, right after deduct_exempt_credits(), with that channel made the
current user.  It is the game's clock for a character:

  * the per-tick movement count is reset and the evil-point timers run;
  * hunger and thirst go down by one;
  * poison does its damage ("You feel ill."), which can knock the
    player out or kill;
  * a player at 0 hit points or below bleeds one point a tick unless
    someone has aided him, in which case he recovers one point a tick;
  * otherwise hit points regenerate, by health and level, scaled by
    the "Alter healing rate" ability;
  * mana (or kai) regenerates by the class's magery stat, level and
    magery level, scaled by "Alter Mana Regeneration" (kai users get 1
    point a tick);
  * the session time goes up, and when the BBS charges credits for
    MajorMUD a player who has run out is saved and sent back to the
    MajorMUD main menu.

When anything the player can see has changed his prompt is sent again
so that the hit point and mana figures stay current.
*/
void EXPORT
slow_update_character(             /* slow pass for one player             */
int unum)                          /*   channel of the player              */
{
     struct player *plr;
     struct class *cls;
#ifdef GCWINNT
     char legal;
               /* see the note at its assignment       */
#else
     volatile char legal;          /* see the note at its assignment       */
#endif
     char changed;
#ifdef GCWINNT
     int regen;
#endif
     long castval;
     long mapnum,roomnum;
#ifdef GCWINNT
     int heal;
#else
     int regen;
#endif

     plr=get_player(unum);
     changed=0;
     /* no character on this channel                                       */
     if (plr == NULL) {
          return;
     }
     /* new tick: the per-tick move count starts again                     */
     plr->moves=0;
     /* evil-point timers count down                                       */
     decrement_evil_timers(unum);
     /*
     (sic) The legal level is looked up but nothing uses it.  The
     original still stores the result in its stack slot (6:1A42); BC
     4.52 drops an unused plain local entirely, so the variable is
     written volatile here to keep that store (a reconstruction
     choice: the original's exact declaration is not known).
     */
     legal=get_legal_level(plr->evil);
#ifdef GCWINNT
     switch (legal) {
     case 4:
     case 5:
          break;
     }
#endif
     /* the character gets a little hungrier and thirstier                 */
     plr->hunger--;
     plr->thirst--;
     /* poison does its damage each tick                                   */
     if (plr->poison > 0) {
          char wasup;
          int exp;

          wasup=0;
          /* (sic) exp is never set, so no experience is ever shared below */
          exp=0;
          if (plr->hp > 0) {
               wasup=1;
          }
          prf(ANSI_CLRLINE ANSI_BROWN);
          prf("You feel ill.\r");
          tell_user(unum);
          clrprf();
          changed=1;
          plr->hp-=plr->poison;
          /* the poison has just knocked the player out (-1: no attacker)  */
          if (wasup && plr->hp < 0) {
               knock_out_user(-1,plr);
          }
          /* remember where he is, in case the poison kills him            */
          mapnum=plr->map;
          roomnum=plr->room;
          if (check_kill_user(plr,unum)) {
               /*
               Died of poison: nothing more to do for this channel.  The
               experience share below has no killer (-1) and no monster
               victim (NOMONSTER, 0xFFFF, as in LJNACMB); it is dead
               code, because exp stays 0.
               */
               if (exp > 0) {
                    distribute_experience(-1,exp,unum,NOMONSTER,roomnum,
                                          mapnum);
               }
               return;
          }
     }
     if (plr->hp <= 0 && !plr->aided) {
          int exp;

          /* down and nobody has helped: bleed one hit point a tick        */
          /* (sic) exp is never set, so no experience is ever shared below */
          exp=0;
          plr->hp--;
          changed=1;
          mapnum=plr->map;
          roomnum=plr->room;
          if (check_kill_user(plr,unum)) {
               /* bled to death: nothing more to do for this channel       */
               if (exp > 0) {
                    distribute_experience(-1,exp,unum,NOMONSTER,roomnum,
                                          mapnum);
               }
               return;
          }
     }
     else if (plr->hp <= 0 && plr->aided) {
          /* down but aided: recover one hit point a tick                  */
          plr->hp++;
          changed=1;
     }
     else if (plr->hp != plr->maxhp) {
          /*
          Hit point regeneration: health times (level+20) over 750, at
          least 1 point, then scaled by the "Alter healing rate"
          ability as a percentage (+50 heals one and a half times as
          fast).  Never above the maximum.
          */
          changed=1;
#ifdef GCWINNT
          heal=max((int)((plr->level+20L)*plr->hea/750),1);
#else
          regen=max((int)((plr->level+20L)*plr->hea/750),1);
#endif
          if (plr->healrate != 0) {
#ifdef GCWINNT
               heal=(plr->healrate+100)*heal/100;
#else
               regen=(plr->healrate+100)*regen/100;
#endif
          }
          if (plr->hp < plr->maxhp) {
#ifdef GCWINNT
               plr->hp+=heal;
#else
               plr->hp+=regen;
#endif
          }
          if (plr->hp > plr->maxhp) {
               plr->hp=plr->maxhp;
          }
          /* back on his feet: he no longer needs aid                      */
          if (plr->hp > 0) {
               plr->aided=0;
          }
     }
     /* mana (or kai) regeneration, while below the maximum                */
     if (plr->mana < plr->maxmana) {
          cls=get_class_data(plr->class);
          if (cls != NULL) {
               /* the stat that drives this class's magic                  */
               switch (cls->magery) {
               case MAGERY_MAGE:
                    castval=plr->intel;
                    break;
               case MAGERY_PRIEST:
                    castval=plr->wil;
                    break;
               case MAGERY_DRUID:
                    castval=(plr->wil+plr->intel)/2;
                    break;
               case MAGERY_BARD:
                    castval=plr->cha;
                    break;
               case MAGERY_KAI:
               default:
                    castval=0;
                    break;
               }
               /*
               Stat times (level+20) times (magery level+2) over 1650;
               kai always comes back one point a tick.  Then scaled by
               "Alter Mana Regeneration" as a percentage, and kept
               between 0 and the maximum.
               */
               changed=1;
               regen=(int)(castval*(plr->level+20L)*(cls->magelvl+2)/1650);
               if (cls->magery == MAGERY_KAI) {
                    regen=1;
               }
               if (plr->manarate != 0) {
                    regen=(plr->manarate+100)*regen/100;
               }
               plr->mana+=regen;
               if (plr->mana < 0) {
                    plr->mana=0;
               }
               if (plr->mana > plr->maxmana) {
                    plr->mana=plr->maxmana;
               }
          }
          else {
               /* class record missing: one point a tick                   */
               plr->mana++;
          }
     }
     setmbk(mudmb);
     plr->sesstime++;
     /*
     Credit charging.  When the sysop sets a credit charge for playing
     (gamcrd, per slow tick) a player who can no longer pay is taken out
     of the realm, unless he has the key that exempts him from paying
     (nopaykey) or from being kicked out (nokickey).
     */
     if (gamcrd > 0 && !otstcrd(unum,(long)gamcrd,0)
      && !haskey(nopaykey) && !haskey(nokickey)) {
          save_player(unum);
          end_screen_mode(unum);
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("You have run out of credits for Major Mud.\r");
          prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
          prf(ANSI_NORMAL);
          tell_user(unum);
          stop_polling(usrnum);
          /* back to the MajorMUD main menu                                */
#ifdef GCWINNT
          usroff(unum)->substt=SUBST_MAIN_MENU;
          usroff(unum)->state=mudstt;
#else
          user[unum].substt=SUBST_MAIN_MENU;
          user[unum].state=mudstt;
#endif
          /* tell the others he has gone, unless he is invisible           */
#ifdef GCWINNT
          if (!(usroff(unum)->flags&INVISB)) {
#else
          if (!(user[unum].flags&INVISB)) {
#endif
               prf(ANSI_CLRLINE);
               prf("%s just left the Realm.\r",plr->firstname);
               tell_game(unum,PF_NOENTRYMSG,TELL_PROMPT,TELL_NOCOLOR);
          }
          rebuild_user_list();
          /* no prompt: he is at the main menu now                         */
          changed=0;
     }
     rstmbk();
     /* recompute the figures that depend on the changes above             */
     update_dynamic_stats(plr);
     if (changed) {
          /* show the new hit points and mana in a fresh prompt            */
          prf_prompt(unum);
          tell_user(unum);
          clrprf();
     }
}

/*
Charges the BBS's "real" credits for time spent in MajorMUD, for one
channel.  slow_update_characters() calls it (6:0F61) on each slow cycle
for every channel, with that channel made the current user (curusr),
which is the user haskey() checks.  It only
acts while the sysop has set a credit charge (realcrd) and the channel
is inside the MajorMUD module.  Each player gets freemin free minutes a
session (sesstime counts slow ticks; the halving suggests two to the
minute, inferred); after that
every call deducts realcrd credits.  A player with the no-pay key is
never charged.  When the deduction fails (out of credits) and the
player does not hold the no-kick key, he is told so and leaves the
realm: a player in the game is saved and sent to the MajorMUD main
menu (the others are told he left, unless he is invisible); a player
who is elsewhere in the module is made to type "x" to exit it.

Which record supplies sesstime: get_player()'s record is used as it is
when it has a user-id, a current strength (str, +0x0A6) of exactly 5 and
the PS_VALIDATED mark.  Otherwise the character is read from the user
file (WCCUSERS) into userbuf, and if that read finds nothing the player
gets no free minutes.  (sic) The strength test looks accidental: it is
true for every character whose strength is not 5, so most characters
are re-read from the file on every call.  What the original meant by
it is not known *(inferred)*.
*/
void EXPORT
deduct_exempt_credits(             /* charge credits for MajorMUD time     */
int unum)                          /*   channel to charge                  */
{
     struct player *plr;
     int ingame;
     int rc;
     int oldusr;
     struct usracc *acc;

     plr=get_player(unum);
     oldusr=usrnum;
     /* only channels inside MajorMUD are charged                          */
     if (!user_is_in_module(unum)) {
          return;
     }
     ingame=user_is_in_game(unum);
     /*
     Use the in-game record if it has a user-id, a strength of exactly 5
     (the test as the original has it, see the description above) and
     the name-check mark; otherwise read the character from the user
     file.  No record found: no free minutes.
     */
     if (plr != NULL && (plr->userid[0] == '\0' || plr->str != 5
      || !(plr->settings&PS_VALIDATED))) {
          acc=uacoff(unum);
          plr=userbuf;
#ifdef GCWINNT
          dfaSetBlk(userbb);
          rc=dfaAcqEQ(plr,acc,0);
          dfaRstBlk();
#else
          setbtv(userbb);
          rc=acqbtv(plr,acc,0);
          rstbtv();
#endif
          if (rc == 0) {
               plr=NULL;
          }
     }
     /* no charge set by the sysop                                         */
     if (realcrd <= 0) {
          return;
     }
     /* still within the free minutes of this session                      */
     if (plr != NULL && plr->sesstime/2 < freemin) {
          return;
     }
     /* the no-pay key exempts the player from charges                     */
     if (haskey(nopaykey)) {
          return;
     }
     /* deduct the charge; done if the player could pay                    */
     if (odedcrd(unum,(long)realcrd,1,1)) {
          return;
     }
     /* the no-kick key lets a player stay even without credits            */
     if (haskey(nokickey)) {
          return;
     }
     /* out of credits: save the character first                           */
     if (ingame) {
          save_player(unum);
          end_screen_mode(unum);
     }
     prf(ANSI_CLRLINE ANSI_LTRED);
     prf("You have run out of credits for Major Mud.\r");
     prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
     prf(ANSI_NORMAL);
     tell_user(unum);
     if (ingame) {
          /* in the realm: straight back to the MajorMUD main menu         */
          stop_polling(unum);
#ifdef GCWINNT
          usroff(unum)->substt=SUBST_MAIN_MENU;
          usroff(unum)->state=mudstt;
#else
          user[unum].substt=SUBST_MAIN_MENU;
          user[unum].state=mudstt;
#endif
          /* tell the others he has gone, unless he is invisible           */
#ifdef GCWINNT
          if (!(usroff(unum)->flags&INVISB)) {
#else
          if (!(user[unum].flags&INVISB)) {
#endif
               /* (sic) plr is NULL here when the file read failed         */
               prf(ANSI_CLRLINE);
               prf("%s just left the Realm.\r",plr->firstname);
               tell_game(unum,PF_NOENTRYMSG,TELL_PROMPT,TELL_NOCOLOR);
          }
     }
     else {
          /* elsewhere in the module: act as if he typed "x" to exit       */
          curusr(unum);
          strcpy(input,"x");
          parsin();
          hdlinp();
          curusr(oldusr);
     }
     rebuild_user_list();
}

/*
The medium pass for one player in the game.  medium_update_characters()
calls it (6:0FE7) on each medium cycle for the channels in the realm.
It:

  * casts the room's own spell (room.roomspell) on the player, on
    every other medium pass (altpass);
  * clears the per-tick counters: the attackers count, the page,
    gossip and auction counts, and the move count of a player who is
    not heavily burdened (66% encumbrance or less);
  * clears "just arrived", so monsters can follow him again;
  * burns the readied light source: each pass uses one charge, and
    when the last one goes the item is either kept (retain) or
    destroyed, with the item's own messages or "is no longer lit!";
  * counts the personal light timer down, and puts the light out when
    it runs out;
  * counts down the spells on the player: their per-round effects run,
    a spell whose rounds are over ends (with its end-of-spell
    effects), and a player killed by a spell stops the pass.
*/
void EXPORT
medium_update_character(           /* medium pass for one player           */
int unum)                          /*   channel of the player              */
{
     struct player *plr;
     struct spell *spl;
     struct room *rm;
     int i;
#ifdef GCWINNT
     SHORT val;
#else
     int val;
#endif
     struct item *itm;
     struct mudmsg *msg;
#ifndef GCWINNT

#endif
     plr=get_player(unum);
     /* no character on this channel                                       */
     if (plr == NULL) {
          return;
     }
     /* the room's own spell hits the player every other medium pass       */
     rm=get_room_data(plr->room,plr->map);
     if (rm != NULL && altpass && rm->roomspell != 0) {
          room_cast_on_user(unum,(int)rm->roomspell);
     }
     /* new round: the per-round counters start again                      */
     plr->attackers=0L;
     plr->pagecnt=0;
     plr->auctcnt=0;
     plr->gosscnt=0;
     /* the move count is only reset for a player who is not over 66%      */
     /* encumbered, so a heavily burdened player moves less often          */
     if (plr->encumpct <= HEAVYLOAD) {
          plr->moves=0;
     }
     plr->status&=~ST_JUSTARRIVED;
     /* a readied light source burns one charge per pass                   */
     if (plr->readied >= 0) {
          plr->itemuses[plr->readied]--;
          if (plr->itemuses[plr->readied] == 0) {
               /* the last charge is gone                                  */
               itm=get_item_data(plr->items[plr->readied]);
               if (itm != NULL) {
                    if (!itm->retain) {
                         /* not a keeper: the item is used up and goes     */
                         remove_logical_from_user(itm,plr->userid);
                         /*
                         (sic) The use count of the emptied slot is set
                         to -2.  Everywhere else in the game an empty
                         slot has -1 (itemuses), so -2 looks unintended;
                         the slot is empty either way because the item
                         number is cleared as well.
                         */
                         plr->itemuses[plr->readied]=-2;
                         plr->items[plr->readied]=0L;
                         plr->wgt-=itm->weight;
                    }
                    if (itm->destroymsg != 0L) {
                         /*
                         The item has its own messages: the first line
                         goes to the player, the second (with the
                         player's name) to the room.
                         */
                         msg=get_message_data(itm->destroymsg);
                         if (msg != NULL) {
                              if (msg->msgs[0][0] != '\0') {
                                   prf(msg->msgs[0],itm->name);
                                   prf("\r");
                                   tell_user(unum);
                              }
                              if (msg->msgs[1][0] != '\0') {
                                   prf(msg->msgs[1],plr->firstname,
                                       itm->name);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,unum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                         }
                    }
                    else {
                         /* the standard messages                          */
                         prf(ANSI_CLRLINE);
                         prf("%s is no longer lit!\r",itm->name);
                         tell_user(unum);
                         prf("%s's %s just went out.\r",plr->firstname,
                             itm->name);
                         tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
               }
               /* nothing is readied any more                              */
               plr->readied=-1;
          }
          else {
               /*
               Still burning: top the light timer up so that, after the
               countdown below, it stays at one pass or more.
               */
               if (plr->lighttime != 0) {
                    plr->lighttime++;
               }
               else {
                    plr->lighttime+=2;
               }
          }
     }
     /* the personal light timer runs down; at the end the light goes out  */
     if (plr->lighttime > 1) {
          plr->lighttime--;
     }
     else {
          plr->lighttime=0;
          plr->light=0;
     }
     /* a countdown field that nothing in 1.11p sets (purpose unknown)     */
#ifdef GCWINNT
     if (plr->sparetimer != 0) {
          plr->sparetimer--;
#else
     if (plr->unk_0x0d2 != 0) {
          plr->unk_0x0d2--;
#endif
     }
     /* the spells on the player                                           */
     for (i=0 ; i < NSPELLCAST ; i++) {
          if (plr->spells[i] != 0) {
               spl=get_spell_data(plr->spells[i]);
               if (spl != NULL) {
                    /* one round less, and the spell's per-round effect    */
                    plr->spellrnds[i]--;
#ifdef GCWINNT
                    perform_routine_spell_player_upkeep(unum,plr,spl,
                                                     plr->spellvals[i]);
#else
                    perform_routine_spell_player_upk(unum,plr,spl,
                                                     plr->spellvals[i]);
#endif
                    if (plr->spellrnds[i] == 0) {
                         /* the spell has run out: clear the slot, then    */
                         /* apply its end-of-spell effects                 */
                         val=plr->spellvals[i];
                         plr->spells[i]=0;
                         plr->spellvals[i]=0;
#ifdef GCWINNT
                         perform_spell_termination_player_upkeep(unum,plr,spl,val,1);
#else
                         perform_spell_termination_player(unum,plr,spl,val,1);
#endif
                    }
                    /* the spell killed the player: stop here              */
                    if (check_kill_user(plr,unum)) {
                         return;
                    }
               }
          }
     }
}

/*
The fast update of one player.  fast_update_characters() (6:100A, in
this file) calls it on each fast background cycle for every channel in
the game, in channel order.  In order it:

  * moves a follower after the party leader when the leader has just
    walked off (followers on higher channel numbers than the leader are
    moved here; lower ones are moved by the leader's own update, below);
  * every 21st cycle while the player rests (REST), heals hit points;
  * every 15th cycle while the player meditates (MEDITATE), restores
    mana or kai, and wakes the player once mana is full;
  * counts down the "knocked to the floor" stun (pvptimer) and lets the
    player get up when it runs out;
  * counts down the command delay; when it reaches zero, carries out the
    move the player asked for (walking, sneaking or dragging someone),
    or takes the player out of the realm after the X command's wait, or
    simply shows the prompt again;
  * otherwise runs the next typed-ahead command, if there is one.

Several messages here go to usrnum (the kernel's current channel) rather
than to unum.  The two are the same, because fast_update_characters()
calls curusr() for the channel just before calling this function
(6:1039).
*/
void EXPORT
fast_update_character(             /* per-player work of the fast cycle    */
int unum)                          /*   channel number of the player       */
{
     struct player *plr,*vplr;
     struct class *cls;
     struct room *rm;
     int i;
     char moved;
     int regen;
     long stat;
     int dir,manaregen;
#ifdef GCWINNT
     vplr=NULL;
     vplr=NULL;
     vplr=NULL;
     vplr=NULL;
     vplr=NULL;
#else

#endif
     /* the player's record; nothing to do for an empty channel            */
     plr=get_player(unum);
     if (plr == NULL) {
          return;
     }
     /*
     Following a party leader: when the leader has walked off this cycle,
     walk after him in the same direction (move type 3 = following).  A
     follower who is down (no hit points), whose leader is gone, or who
     cannot make the move drops out of the party line.
     */
     if (plr->leader != -1 && plr->leader < nterms) {
#ifdef GCWINNT
          if (plr->hp > 0) {
               if (user_is_in_game(plr->leader)) {
                    dir=direction_player_travelling(plr->leader,unum);
                    if (dir != -1) {
                         if (!move_user(unum,dir,3)) {
                              plr->leader=-1;
                         }
#else
          if (plr->hp > 0 && user_is_in_game(plr->leader)) {
               /* the way the leader went this cycle, or -1 for none       */
               dir=direction_player_travelling(plr->leader,unum);
               if (dir != -1) {
                    if (!move_user(unum,dir,3)) {
                         plr->leader=-1;
#endif
                    }
#ifdef GCWINNT
               }
               else {
                    plr->leader=-1;
#endif
               }
          }
          else {
#ifndef GCWINNT
               /* down, or the leader left the game: leave the party line  */
#endif
               plr->leader=-1;
          }
     }
     /*
     Resting: every 21st fast cycle (resttick counts 0..20), heal.  The
     amount is (level+20) * health / 750, at least 1, then tripled, then
     scaled by the "Alter healing rate" ability as a percentage bonus.
     */
     if (plr->status&ST_RESTING) {
          plr->resttick++;
          if (plr->resttick > 20) {
               plr->resttick=0;
               /* nothing to heal at full hit points                       */
               if (plr->hp != plr->maxhp) {
                    /* base amount from level and health, at least 1       */
                    regen=max((int)((plr->level+20L)*plr->hea/750L),1);
                    regen*=3;
                    /* healrate is a percentage bonus (or malus)           */
                    if (plr->healrate != 0) {
                         regen=(plr->healrate+100)*regen/100;
                    }
                    if (plr->hp < plr->maxhp) {
                         /* sysop DEBUG mode shows the amount healed       */
                         if (uflags[usrnum].debug) {
                              prf("RESTING - REST REGEN %d.\r",regen);
                              tell_user(usrnum);
                         }
                         plr->hp+=regen;
                    }
                    /* never above the maximum                             */
                    if (plr->hp > plr->maxhp) {
                         plr->hp=plr->maxhp;
                    }
                    /* back on his feet: no longer counts as aided         */
                    if (plr->hp > 0) {
                         plr->aided=0;
                    }
               }
               /* redraw the prompt (it shows the hit points)              */
               prf_prompt(unum);
               tell_user(unum);
               clrprf();
          }
     }
     /*
     Meditating: every 15th fast cycle (medtick counts 0..14), restore
     mana.  The class's magery picks the stat that drives it (mages
     intellect, priests willpower, druids the mean of both, bards charm;
     Kai and anything else none), and the amount is
     stat * (level+20) * (magery level+2) / 1650.  Kai users always get
     exactly 1 kai per tick.  Once mana is full the player wakes up.
     */
     if (plr->status2&ST2_MEDITATING) {
          plr->medtick++;
          if (plr->medtick > 14) {
               plr->medtick=0;
               if (plr->mana < plr->maxmana
                && (plr->status2&ST2_MEDITATING)) {
                    /* the class decides which stat restores mana          */
                    cls=get_class_data(plr->class);
                    if (cls != NULL) {
                         switch (cls->magery) {
                         case MAGERY_MAGE:
                              stat=plr->intel;
                              break;
                         case MAGERY_PRIEST:
                              stat=plr->wil;
                              break;
                         case MAGERY_DRUID:
                              stat=(plr->wil+plr->intel)/2;
                              break;
                         case MAGERY_BARD:
                              stat=plr->cha;
                              break;
                         case MAGERY_KAI:
                         default:
                              stat=0;
                              break;
                         }
                         /* the amount restored this tick                  */
                         manaregen=(int)(stat*(plr->level+20L)
                                         *(cls->magelvl+2)/1650L);
                         if (cls->magery == MAGERY_KAI) {
                              manaregen=1;
                         }
                         /* add it, kept between 0 and the maximum         */
                         plr->mana+=manaregen;
                         if (plr->mana < 0) {
                              plr->mana=0;
                         }
                         if (plr->mana > plr->maxmana) {
                              plr->mana=plr->maxmana;
                         }
                         /* sysop DEBUG mode shows the amount restored     */
                         if (uflags[usrnum].debug) {
                              prf("MEDITATE - MANA REGEN %d.\r",manaregen);
                              tell_user(usrnum);
                         }
                    }
                    /* mana full: the meditation ends (below)              */
                    if (plr->mana >= plr->maxmana) {
                         plr->mana=plr->maxmana;
                         plr->status2&=~ST2_MEDITATING;
                         prf(ANSI_CLRLINE);
                         prf("You awake from deep meditation feeling "
                             "stronger!\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    /* already full (or no longer meditating): wake up     */
                    plr->mana=plr->maxmana;
                    plr->status2&=~ST2_MEDITATING;
                    prf(ANSI_CLRLINE);
                    prf("You awake from deep meditation feeling "
                        "stronger!\r");
                    tell_user(usrnum);
               }
               /* redraw the prompt (it shows the mana)                    */
               prf_prompt(unum);
               tell_user(unum);
               clrprf();
          }
     }
     /*
     Knocked down (smashed to the floor in combat): pvptimer is set when
     the player is knocked down (LJNCOMBT) and goes down by one for each
     blow in combat and for each fast cycle here.  When it runs out the
     player gets up, and the others in the room are told.
     */
     if (plr->status2&ST2_KNOCKEDDOWN) {
          plr->pvptimer--;
          if (plr->pvptimer <= 0) {
               /* on his feet again: tell him, then the room               */
               plr->status2&=~ST2_KNOCKEDDOWN;
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("Slightly dazed you get back onto your feet.\r");
               tell_user(usrnum);
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("Slightly dazed %s rises from the floor.\r",
                   plr->firstname);
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
     }
     /*
     The command delay: after a move or an action the player has to wait
     a few fast cycles (delay) before the next command runs.  While it
     counts down, a player who is leaving the game sees a "..." each
     cycle.  When it reaches zero, whatever was waiting is done.
     */
     if (plr->delay > 0) {
          plr->delay--;
          if (plr->delay == 0) {
               /* let input through again, and echo it if nothing waits    */
               btulok(unum,0);
               if (!commands_pending(unum)) {
                    echonu(unum);
               }
               if (plr->movedir != -1) {
                    /*
                    A move was waiting.  Drag the player being dragged
                    along, if he is still valid and in the game;
                    otherwise stop dragging and sneak or walk (move
                    type 0 = walking).
                    */
                    if ((plr->status&ST_DRAGGING) && plr->dragging < nterms
                     && plr->dragging >= 0
                     && user_is_in_game(plr->dragging)) {
                         moved=drag_user(unum,plr->dragging,plr->movedir);
                    }
                    else if (plr->status&ST_SNEAKING) {
                         plr->dragging=-1;
                         plr->status&=~ST_DRAGGING;
                         moved=sneak(unum,plr->movedir);
                    }
                    else {
                         plr->dragging=-1;
                         plr->status&=~ST_DRAGGING;
                         moved=move_user(unum,plr->movedir,0);
                    }
                    /* the prompt again, after the new room's description  */
                    prf_prompt(unum);
                    tell_user(unum);
                    clrprf();
                    /*
                    The move worked: the party members on lower channel
                    numbers follow now (move type 3), since their own
                    fast update has already run this cycle.  Those on
                    higher channels follow in their own update (top of
                    this function).  A follower who is down or cannot
                    follow leaves the party line.
                    */
                    if (moved) {
                         for (i=0 ; i < unum ; i++) {
                              if (user_is_in_game(i)) {
                                   vplr=get_player(i);
                                   if (vplr != NULL && vplr->leader == unum) {
#ifdef GCWINNT
                                        if (vplr->hp > 0) {
                                             if (!move_user(i,plr->movedir,3)) {
                                                  vplr->leader=-1;
                                             }
                                        }
                                        else {
#else
                                        if (vplr->hp <= 0
                                         || !move_user(i,plr->movedir,3)) {
#endif
                                             vplr->leader=-1;
                                        }
                                   }
                              }
                         }
                    }
                    /* the move is done; run any typed-ahead command       */
                    plr->movedir=-1;
                    if (commands_pending(unum)) {
                         execute_pending_command(unum);
                    }
               }
               else if (plr->status&ST_EXITING) {
                    /*
                    The wait after X (exit the realm) is over.  A player
                    in a room with a hang-up room set is put there, so
                    that he starts from it next time.  The character is
                    saved and the channel goes back to the MajorMUD main
                    menu.
                    */
                    plr->status&=~ST_EXITING;
                    /* forget searches here; move to the hang-up room      */
                    rm=get_room_data(plr->room,plr->map);
                    if (rm != NULL) {
                         clear_search_flags(plr,rm);
                         if (rm->huproom != 0) {
                              plr->room=rm->huproom;
                         }
                    }
                    /* take him out of the realm and save the character    */
                    cleanup_when_user_leaves(unum);
                    save_player(unum);
                    stop_polling(unum);
                    end_screen_mode(unum);
                    btuxmt(unum,"");
                    call_fu_unpause_vars();
                    /* back to the MajorMUD main menu (state, substate)    */
#ifdef GCWINNT
                    usroff(unum)->substt=SUBST_MAIN_MENU;
                    usroff(unum)->state=mudstt;
#else
                    user[unum].substt=SUBST_MAIN_MENU;
                    user[unum].state=mudstt;
#endif
                    /* show the main menu and its [MAJORMUD] prompt        */
                    setmbk(mudmb);
                    prfmsg(USREXIT);
                    prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(unum);
                    /* tell the realm, unless the user is invisible        */
#ifdef GCWINNT
                    if (!(usroff(unum)->flags&INVISB)) {
#else
                    if (!(user[unum].flags&INVISB)) {
#endif
                         prf(ANSI_CLRLINE);
                         prf("%s just left the Realm.\r",plr->firstname);
                         tell_game(unum,PF_NOENTRYMSG,TELL_PROMPT,
                                   TELL_NOCOLOR);
                    }
                    /* free the channel's game slot, update the user list  */
                    clear_player(usrnum);
                    rstmbk();
                    rebuild_user_list();
               }
               else if (commands_pending(unum)) {
                    /* nothing was waiting: run a typed-ahead command      */
                    execute_pending_command(unum);
               }
               else {
                    /* or just show the prompt again                       */
                    prf_prompt(unum);
                    tell_user(unum);
                    clrprf();
               }
          }
          else if (plr->status&ST_EXITING) {
               /* still waiting to leave the realm                         */
               prf("...");
               tell_user(unum);
          }
     }
     else if (commands_pending(unum)) {
          /* no delay running: the next typed-ahead command runs now       */
          execute_pending_command(unum);
     }
}

/*
Creates new monsters where the players are.  It is called on each
cycle of the monster-creation timer, by background_monster_create()
(6:0D81, in this file).  It works in two passes over a table of
occupied rooms (occrooms[]), which it clears first:

  1. For each player in the game, from channel gennextusr on, the
     player's room is entered in the table with the number of players
     and monsters in it.  In a Normal or Arena room with fewer than 15
     monsters, a monster is created when there are fewer monsters than
     players and a roll is below the room's chance (90 in an Arena, 5 in
     a Normal room).  The rolls come from genrdn(1,100), which gives 1
     to 99.  A Lair is filled until no more monsters fit.
  2. For each occupied room, from table slot gennextocc on, each exit
     has a chance of about 5% (a roll of 1 to 5) of populating the room
     beyond it, if that room is not in the table itself: one monster if
     it has fewer monsters than the occupied room has players, or, for
     a Lair, as many as fit.

(sic) Pass 1 also tests for a roll of 100, as a second chance while
there are fewer than twice as many monsters as players.  genrdn(1,100)
never gives 100 (the SDK source BBSUTILS.C and MBBSEmu's version both
stop at max-1; the WG2 kernel binary itself was not read), so that
test can never succeed.

A call counts at most MAXGENERATE+1 monsters (9).  When a Normal or
Arena room reaches that limit, the pass remembers where it stopped
(gennextusr or gennextocc) and the next call goes on from there; a Lair
that reaches it just stops filling (the last call of the fill loop can
create one monster more that is not counted).  Both resume points go
back to 0 once a whole run completes.
*/
STATIC void
generate_monsters_near_users(void) /* spawn monsters near the players      */
{
     int i,k,j,nmons,nplayers,slot;
     struct room *rm;
     struct player *plr,*vplr;
     long roomnum,mapnum;
     int made,exitroll;
     int m,cnt,roll;

     rm=NULL;
     made=0;
     /* empty the occupied-room table (a zero room number marks a free slot) */
     for (i=0 ; i < NOCCROOMS ; i++) {
          occrooms[i].room=0L;
     }
     /*
     Pass 1: the rooms the players stand in.
     */
     for (i=gennextusr ; i < nterms ; i++) {
          if (!user_is_in_game(i)) {
               continue;
          }
          plr=get_player(i);
          if (plr == NULL) {
               continue;
          }
          nmons=0;
          nplayers=0;
          slot=0;
          roomnum=plr->room;
          mapnum=plr->map;
          /*
          Look the room up in the table (pass 1 adds at most one entry
          per player, so nterms entries are enough).  A room already
          counted keeps its player and monster counts.  (sic) Only the
          room number is compared, not the map, and the search does not
          stop at a match: it goes on to the first free slot, loading
          the room again, and slot ends up there.  That is harmless,
          since a counted room has nplayers > 0 and nothing is written
          to the slot.  If no entry matches and none is free, rm is
          left at the previous player's room.
          */
          for (j=0 ; j < nterms ; j++) {
               if (occrooms[j].room == roomnum) {
                    nmons=occrooms[j].nmons;
                    nplayers=occrooms[j].nplayers;
                    rm=get_room_data(occrooms[j].room,occrooms[j].map);
                    slot=j;
               }
               else if (occrooms[j].room == 0L) {
                    rm=get_room_data(roomnum,mapnum);
                    slot=j;
                    j=nterms;
               }
          }
          if (rm != NULL
           && (rm->type == ROOM_ARENA || rm->type == ROOM_NORMAL)) {
               /* a room not counted yet: count monsters and players       */
               if (nplayers == 0) {
                    for (m=0 ; m < NROOMMONS ; m++) {
                         if (rm->monsters[m] != 0L) {
                              nmons++;
                         }
                    }
                    for (k=0 ; k < nterms ; k++) {
                         if (user_is_in_game(k)) {
                              vplr=get_player(k);
                              if (vplr != NULL && vplr->map == mapnum
                               && vplr->room == roomnum) {
                                   nplayers++;
                              }
                         }
                    }
                    occrooms[slot].room=roomnum;
                    occrooms[slot].map=mapnum;
                    occrooms[slot].nplayers=nplayers;
                    occrooms[slot].nmons=nmons;
               }
               /*
               Roll 1-99 (genrdn(1,100)).  With room for more monsters,
               create one when the players outnumber the monsters and
               the roll is below the room's chance (Arena 90, Normal 5;
               the 25 for other types is never used, since only these
               two get here).  (sic) The second chance, a roll above 99
               while the monsters number fewer than twice the players,
               can never come true: the roll is at most 99.
               */
               roll=genrdn(1,100);
               if (nmons < NROOMMONS) {
                    if ((nmons < nplayers
                      && (rm->type == ROOM_ARENA ? 90
                         : (rm->type == ROOM_NORMAL ? 5 : 25)) > roll)
                     || (roll > 99 && nplayers*2 > nmons)) {
                         if (generate_monster(roomnum,mapnum,rm->mongroup,
                                              rm->genmonster,rm->minlevel,
                                              rm->maxlevel,-1,0,0) != 0L) {
                              made++;
                              /* enough for this call: resume here next time */
                              if (made > MAXGENERATE) {
                                   gennextusr=i;
                                   return;
                              }
                         }
                    }
               }
          }
          else if (rm != NULL && rm->type == ROOM_LAIR) {
               /* a Lair is filled until no more monsters fit              */
               while (generate_monster(roomnum,mapnum,rm->mongroup,
                                       rm->genmonster,rm->minlevel,
                                       rm->maxlevel,-1,0,0) != 0L
                   && made <= MAXGENERATE) {
                    made++;
               }
          }
     }
     gennextusr=i;
     /*
     Pass 2: the rooms next to the occupied ones.
     */
     rm=NULL;
     for (i=gennextocc ; i < nterms ; i++) {
          if (occrooms[i].room == 0L) {
               continue;
          }
          for (k=0 ; k < NDIRS ; k++) {
               /* (re)load the occupied room, if rm now holds another      */
               if (rm == NULL || rm->roomnum != occrooms[i].room
                || rm->mapnum != occrooms[i].map) {
                    rm=get_room_data(occrooms[i].room,occrooms[i].map);
               }
               if (rm == NULL) {
                    continue;
               }
               roomnum=rm->exits[k];
               if (roomnum == 0L) {
                    continue;
               }
               /* each exit has about a 5% chance (rolls 1 to 5)           */
               exitroll=genrdn(1,100);
               if (exitroll >= 6) {
                    continue;
               }
               /*
               Skip the neighbour if it is itself in the table (someone
               is there); otherwise note the first free slot, where it
               will be entered (1000 = no free slot).
               */
               slot=1000;
               for (j=0 ; j < NOCCROOMS ; j++) {
                    if (occrooms[j].room == 0L) {
                         slot=j;
                         j=NOCCROOMS;
                    }
                    else if (occrooms[j].room == roomnum) {
                         slot=-1;
                    }
               }
               if (slot != -1) {
                    /*
                    (sic) mapnum is still the map of the last player seen in
                    pass 1, not the map of the occupied room; in a one-map
                    realm the two are the same.
                    */
                    rm=get_room_data(roomnum,mapnum);
                    if (rm != NULL
                     && (rm->type == ROOM_ARENA || rm->type == ROOM_NORMAL)) {
                         cnt=0;
                         for (m=0 ; m < NROOMMONS ; m++) {
                              if (rm->monsters[m] != 0L) {
                                   cnt++;
                              }
                         }
                         /* fewer monsters there than players here: add one */
                         if (occrooms[i].nplayers > cnt) {
                              /* this was the last exit tried for the room */
                              k=NDIRS;
                              if (generate_monster(roomnum,mapnum,
                                      rm->mongroup,rm->genmonster,rm->minlevel,
                                      rm->maxlevel,-1,0,0) != 0L) {
                                   made++;
                                   /* enough for now: resume from here     */
                                   if (made > MAXGENERATE) {
                                        gennextocc=i;
                                        return;
                                   }
                              }
                         }
                    }
                    else if (rm != NULL && rm->type == ROOM_LAIR) {
                         /* a Lair is filled until no more monsters fit    */
                         while (generate_monster(roomnum,mapnum,rm->mongroup,
                                                 rm->genmonster,rm->minlevel,
                                                 rm->maxlevel,-1,0,0) != 0L
                             && made <= MAXGENERATE) {
                              made++;
                         }
                    }
                    /* the neighbour now counts as handled for this run    */
                    if (slot != 1000) {
                         occrooms[slot].room=roomnum;
                         occrooms[slot].map=mapnum;
                    }
               }
          }
     }
     /* a complete run: start from the beginning next time                 */
     gennextusr=0;
     gennextocc=0;
}

/*
Can a monster see (and so attack) this player?  The player must exist
and stand in the given room.  A hidden player is seen only by a monster
with See Hidden; a sneaking player is seen only by a monster with See
Hidden, and not at all on the round he arrived (ST_JUSTARRIVED).
Anyone else is seen.  Used by do_monster_combat() for every possible
target.
*/
STATIC char                        /*   returns 1 if seen, 0 if not        */
monster_can_see_user(              /* is the player visible to a monster?  */
struct player *plr,                /*   the player, or NULL                */
long roomno,                       /*   room the monster is in             */
long mapno,                        /*   map of that room                   */
struct actmon *mon)                /*   the monster                        */
{
#ifdef GCWINNT
     if (plr == NULL) {
          return(0);
     }
     if (plr->room == roomno && plr->map == mapno) {
#else
     if (plr != NULL && plr->room == roomno && plr->map == mapno) {
#endif
          if (plr->hidden) {
               if (monster_has_ability(ABL_SEEHIDDEN,0,mon,NULL)) {
                    return(1);
               }
#ifdef GCWINNT
               return(0);
#endif
          }
#ifdef GCWINNT
          if (plr->status&ST_SNEAKING) {
               if (plr->status&ST_JUSTARRIVED) {
                    return(0);
               }
               if (monster_has_ability(ABL_SEEHIDDEN,0,mon,NULL)) {
                    return(1);
               }
               return(0);
#else
          else if (!(plr->status&ST_SNEAKING)) {
               return(1);
#endif
          }
#ifdef GCWINNT
          return(1);
#else
          else if (!(plr->status&ST_JUSTARRIVED)
                && monster_has_ability(ABL_SEEHIDDEN,0,mon,NULL)) {
               return(1);
          }
#endif
     }
     return(0);
}

/*
The monsters' half of combat.  background_energy() (6:045C/0463, in
this file) runs it each combat round, before or after the players'
autocombat (do_autocombat()) at random.  For every player in the game,
in the shuffled order of mappings[] so that no channel is always first,
each monster in the player's room gets the chance to act:

  * a monster following a player (actmon.following set) fights
    for him: a friendly guard joins the fight against whoever attacks
    its master, a charmed monster takes part in its master's
    autocombat, and other followers of evil alignment attack anyone
    else they see; an unfriendly follower attacks the player it
    follows;
  * a monster hunting another monster walks towards it, or attacks it
    once they share a room;
  * a guard attacks players it sees who are already fighting it, and,
    if it is lawful evil, players of good standing (fewer than 40 evil
    points) at random, or else, players with 40 or more evil points at
    random;
  * any other monster that is not good, lawful good or neutral picks a
    target at random among the players it sees; the chance falls by 5%
    for every enemy already engaging the player (attackers), so the
    monsters spread out.  If none was picked, the last player seen is
    attacked anyway.

Each attack adds one to the target's attackers count and is carried
out by attack_monster_user() in LJNCOMBT.
*/
STATIC void
do_monster_combat(void)            /* let the monsters attack this round   */
{
     int i,m,j,vnum;
     struct room *rm;
     struct actmon *mon;
     long roomnum,mapnum;
     char stop;
     int fnum,unum;
     struct player *plr;
     char attacked;
     int dir;
     char ok;
     int lastseen;
#ifndef GCWINNT

#endif
     /* every channel, in the shuffled order of mappings[]                 */
     for (i=0 ; i < nterms ; i++) {
          unum=mappings[i];
          if (!user_is_in_game(unum)) {
               continue;
          }
          plr=get_player(unum);
          if (plr == NULL) {
               continue;
          }
          /*
          The room this player is in.  plr is reused below for each
          possible target; roomnum and mapnum keep this room.
          */
          roomnum=plr->room;
          mapnum=plr->map;
          rm=get_room_data(roomnum,mapnum);
          /* (sic) stop is never set, so it never ends the loop early      */
          stop=0;
          /* each of the room's monster slots in turn                      */
          for (m=0 ; rm != NULL && m < NROOMMONS && !stop ; m++) {
               /*
               Reload the room if the cache slot now holds another one
               (the actions below may load other rooms).
               */
               if (rm->roomnum != roomnum || rm->mapnum != mapnum) {
                    rm=get_room_data(roomnum,mapnum);
               }
               /* an empty slot, or a monster no longer loaded             */
               if (rm->monsters[m] == 0L) {
                    continue;
               }
               mon=get_monster_data(rm->monsters[m]);
               if (mon == NULL) {
                    continue;
               }
               if (mon->following[0] != '\0') {
                    /*
                    A monster following a player: find the player it
                    follows (exact name match).  When no channel has
                    that name (-1), the monster does nothing (inferred:
                    the master is offline).
                    */
                    fnum=get_user_number(mon->following,1);
                    if (fnum == -1) {
                         continue;
                    }
                    /* friendly to its master (actmon.friendly) or not?    */
                    if (mon->friendly) {
                         if (mon->montype == MTYPE_GUARD) {
                              /*
                              A friendly guard defends its master: it
                              attacks the first player it sees who is
                              in autocombat against the master.
                              */
                              for (j=0 ; j < nterms ; j++) {
                                   vnum=mappings[j];
                                   if (vnum != fnum && user_is_in_game(vnum)) {
                                        plr=get_player(vnum);
                                        if (monster_can_see_user(plr,roomnum,
                                                                 mapnum,mon)
                                         && is_inside_autocombat(vnum)
                                         && is_combatting_user(vnum,fnum)) {
                                             /* attack him; one per round  */
                                             plr->attackers++;
                                             attack_monster_user(mon->number,
                                                                 vnum);
                                             j=nterms;
                                        }
                                   }
                              }
                         }
                         else if (mon->flags&AMF_CHARMED) {
                              /* a charmed monster fights at his side      */
                              if (is_inside_autocombat(fnum)) {
                                   do_charmed_monster_combat(fnum,mon);
                              }
                         }
#ifdef GCWINNT
                         else if (mon->alignment != ALIGN_LAWFULGOOD
                          && mon->alignment != ALIGN_GOOD
                          && mon->alignment != ALIGN_NEUTRAL) {
#else
                         else if (mon->alignment != ALIGN_LAWFULGOOD
                               && mon->alignment != ALIGN_GOOD
                               && mon->alignment != ALIGN_NEUTRAL) {
#endif
                              /*
                              Any other friend of evil alignment attacks
                              the first player it sees other than its
                              master.
                              */
                              attacked=0;
                              for (j=0 ; !attacked && j < nterms ; j++) {
                                   vnum=mappings[j];
                                   if (vnum != fnum && user_is_in_game(vnum)) {
                                        plr=get_player(vnum);
                                        if (monster_can_see_user(plr,roomnum,
                                                                 mapnum,mon)) {
                                             /* attack him; ends the search */
                                             plr->attackers++;
                                             attack_monster_user(mon->number,
                                                                 vnum);
                                             attacked=1;
                                        }
                                   }
                              }
                         }
                    }
                    else {
                         /* not friendly: it attacks the player it follows */
                         plr=get_player(fnum);
                         if (monster_can_see_user(plr,roomnum,mapnum,mon)) {
                              plr->attackers++;
                              attack_monster_user(mon->number,fnum);
                         }
                    }
               }
               else if (mon->hunting != 0L) {
                    /*
                    A monster hunting another monster: walk towards it
                    (unless confused), or attack it when they are in the
                    same room (a friendly monster leaves it alone).
                    */
                    dir=dir_monster_travelling_coord(mon->hunting,mon->room,
                                                     mon->map);
                    if (dir != -1) {
                         if (!check_monster_confusion(mon)) {
                              move_monster(mon->number,dir,-1,0);
                         }
                    }
                    else if (!mon->friendly) {
                         attack_monster_monster(mon->number,mon->hunting);
                    }
               }
               else {
                    /* everything else depends on the monster's type       */
                    switch (mon->montype) {
                    case MTYPE_GUARD:
                         /*
                         A guard attacks the first player it sees who is
                         fighting it already.  Otherwise, a lawful evil
                         guard attacks a player with fewer than 40 evil
                         points (100 - 5 per attacker)% of the time, and
                         any other guard does the same to a player with
                         40 evil points or more.
                         */
                         attacked=0;
                         for (j=0 ; !attacked && j < nterms ; j++) {
                              /* only players the guard can see            */
                              vnum=mappings[j];
                              if (!user_is_in_game(vnum)) {
                                   continue;
                              }
                              plr=get_player(vnum);
                              if (!monster_can_see_user(plr,roomnum,mapnum,
                                                        mon)) {
                                   continue;
                              }
                              /* already fighting this guard: attack       */
                              ok=is_combatting_monster(vnum,mon->number);
                              if (!ok && mon->alignment == ALIGN_LAWFULEVIL) {
                                   if (plr->evil >= OUTLAWPTS) {
                                        /* (sic) ok is already 0 here      */
                                        if (!is_combatting_monster(vnum,
                                                              mon->number)) {
                                             ok=0;
                                        }
                                   }
#ifdef GCWINNT
                                   else if (genrdn(0,100)
                                        < 100-plr->attackers*5) {
#else
                                   else if (genrdn(0,100)
                                             < 100-plr->attackers*5) {
#endif
                                        ok=1;
                                   }
                              }
                              else if (!ok && plr->evil >= OUTLAWPTS) {
                                   /* other guards go after the evil       */
                                   if (genrdn(0,100) < 100-plr->attackers*5) {
                                        ok=1;
                                   }
                              }
                              /* attack; the guard is done for the round   */
                              if (ok) {
                                   plr->attackers++;
                                   attack_monster_user(mon->number,vnum);
                                   attacked=1;
                              }
                         }
                         break;
                    case MTYPE_LAIR:
                    case MTYPE_WANDERER:
                    case MTYPE_NPC:
                    case MTYPE_LIVING:
                    case MTYPE_RANDOM:
                    default:
                         /*
                         Everything else: monsters that are not lawful
                         good, good or neutral attack.  Each player seen
                         is attacked (50 - 5 per attacker)% of the time;
                         a lawful evil monster leaves players with 40 or
                         more evil points alone unless they fight it.
                         */
                         attacked=0;
                         lastseen=-1;
                         if (mon->alignment != ALIGN_LAWFULGOOD
                          && mon->alignment != ALIGN_GOOD
                          && mon->alignment != ALIGN_NEUTRAL) {
                              for (j=0 ; !attacked && j < nterms ; j++) {
                                   /* only players the monster can see     */
                                   vnum=mappings[j];
                                   if (!user_is_in_game(vnum)) {
                                        continue;
                                   }
                                   plr=get_player(vnum);
#ifdef GCWINNT
                                   if (monster_can_see_user(plr,roomnum,
                                                             mapnum,mon)) {
                                        ok=1;
                                        if (mon->alignment == ALIGN_LAWFULEVIL
                                         && plr->evil >= OUTLAWPTS
                                         && !is_combatting_monster(vnum,
                                                                   mon->number)) {
                                             ok=0;
                                        }
                                        /* a candidate: remember him, then roll */
                                        if (ok) {
                                             lastseen=vnum;
                                             if (genrdn(0,100)
                                                  < 50-plr->attackers*5) {
                                                  plr->attackers++;
                                                  attack_monster_user(mon->number,
                                                                      vnum);
                                                  attacked=1;
                                             }
#else
                                   if (!monster_can_see_user(plr,roomnum,
                                                             mapnum,mon)) {
                                        continue;
                                   }
                                   ok=1;
                                   if (mon->alignment == ALIGN_LAWFULEVIL
                                    && plr->evil >= OUTLAWPTS
                                    && !is_combatting_monster(vnum,
                                                              mon->number)) {
                                        ok=0;
                                   }
                                   /* a candidate: remember him, then roll */
                                   if (ok) {
                                        lastseen=vnum;
                                        if (genrdn(0,100)
                                             < 50-plr->attackers*5) {
                                             plr->attackers++;
                                             attack_monster_user(mon->number,
                                                                 vnum);
                                             attacked=1;
#endif
                                        }
                                   }
                              }
                              /* nobody picked: attack the last one seen   */
                              if (!attacked && lastseen != -1) {
                                   plr=get_player(lastseen);
                                   if (plr != NULL) {
                                        plr->attackers++;
                                        attack_monster_user(mon->number,
                                                            lastseen);
                                   }
                              }
                         }
                         break;
                    }
               }
          }
     }
}

/*
Saves a few characters to WCCUSERS, round-robin, on each save cycle
(background_other() at 6:0DB9, in this file), so that the whole realm is
written out over time without saving everyone at once.  It saves up to
buftosav players (the option for players per save), looks at no more
than MAXSAVECHK channels, and goes back to channel 0 after the last.
*/
void EXPORT
save_characters(void)              /* save the next few characters         */
{
     int saved,i;

     saved=0;
     i=0;
     while (i < MAXSAVECHK && saved < buftosav && savenextusr < nterms) {
          i++;
          if (user_is_in_game(savenextusr)) {
               save_player(savenextusr);
               saved++;
          }
          savenextusr++;
     }
     /* past the last channel: start again from channel 0 next time        */
     if (savenextusr >= nterms) {
          savenextusr=0;
     }
}

/*
Shuffles the channel order table.  mappings[] (a 256-byte table owned
by LJNGAME) holds one channel number per slot.  It is first filled with
the identity order (slot n holds channel n, for every channel up to
nterms) and then mixed by swapping two randomly chosen slots, nterms
times, which leaves a random permutation of the channel numbers.

It is called once at start-up, from init__wccmmud (3:1D6F), and again
at the start of every slow cycle by background_slow(), so the order
changes about every 30 seconds.  The background code walks the players
in this shuffled order instead of by channel number:
do_monster_combat (6:35D8 and four more sites) and
perform_random_event (6:0641) read mappings[i] to get the channel to
handle next.  That way no channel is always first in line for monster
attacks and random events *(inferred from those uses)*.
*/
void EXPORT
shuffle_mappings(void)             /* randomise the channel order table    */
{
     int i;                        /* slot counter                         */
     int a;                        /* first slot of a swap                 */
     unsigned char tmp;            /* channel held while swapping          */
     int b;                        /* second slot of a swap                */

     /* start from the identity mapping: channel n maps to n               */
     for (i=0 ; i < nterms ; i++) {
          mappings[i]=i;
     }
     /*
     Then swap two random slots, once for every channel.  The kernel's
     genrdn(0,nterms) returns 0 to nterms-1 (SDK BBSUTILS.C:49), so both
     slots are always real channels.
     */
     for (i=0 ; i < nterms ; i++) {
          a=genrdn(0,nterms);
          b=genrdn(0,nterms);
          tmp=mappings[a];
          mappings[a]=mappings[b];
          mappings[b]=tmp;
     }
}
