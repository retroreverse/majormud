/***************************************************************************
 *                                                                         *
 *   LJNGLOBL.C                                                            *
 *                                                                         *
 *   MajorMUD's shared settings and tunables.  This file has no code: it   *
 *   defines the module-wide variables that the rest of MajorMUD reads,    *
 *   each with a start-up value.  Most of them are filled in when the      *
 *   module starts: reload__wccmmud and init__wccmmud (LJNGAME) copy the   *
 *   sysop's WCCMMUD.MSG options into them (record cache sizes, credit     *
 *   charges, save intervals, BBS keys, hang-up penalties, evil point      *
 *   forgiveness) and set fixed game values (start, reincarnation and      *
 *   jail rooms, currency rates, new character stats).  The others are     *
 *   the intervals of the background cycles (LJNBKGND), combat values      *
 *   (LJNCOMBT), and the licensed user count that the activation check in  *
 *   LJNMISC1 sets.  Where start-up replaces a value, the comment says     *
 *   what the game really uses.                                            *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

#ifdef GCWINNT
/*
All the variables below are initialised, so the compiler puts them in
declaration order at the start of the data segment (ds43:0000-0107),
and their order must not change.  A char followed by an int or a long
gets one pad byte (punhup, expinten, enablawf); paired chars do not.
Every variable except the spare ones is declared extern in
MAJORMUD.H.  "init" below means init__wccmmud and "reload" means
reload__wccmmud (both in LJNGAME).
*/
#else
/*
All the variables below are initialised, so the compiler puts them in
declaration order at the start of the data segment (ds43:0000-0107),
and their order must not change.  A char followed by an int or a long
gets one pad byte (punhup, expinten, enablawf); paired chars do not.
Every variable except the ten unused_xxxx ones is declared extern in
MAJORMUD.H.  "init" below means init__wccmmud and "reload" means
reload__wccmmud (both in LJNGAME).
*/
#endif

/*
Record cache sizes: how many records of each Btrieve file the caches
in LJNBUFF keep in memory.  init reads them from the sysop's xxxBUF
options (3:181E-190E), so the values here are only placeholders.
allocate_buffers then lowers a size step by step until that cache fits
in the free far memory (farcoreleft(), 10:2605), and limits the race
and class caches to 20 records.
*/
int roombuf=1;                     /* rooms (ROOMBUF)                      */
int itembuf=1;                     /* items (ITEMBUF)                      */
int monsbuf=1;                     /* active monster slots (MONSBUF)       */
int kmonsbuf=1;                    /* known monster records (KMONSBUF)     */
int spelbuf=1;                     /* spells (SPELBUF)                     */
int racebuf=1;                     /* races (RACEBUF)                      */
int shopbuf=5;                     /* shops (SHOPBUF)                      */
int classbuf=1;                    /* classes (CLASSBUF)                   */
int bankbuf=1;                     /* bankbooks (BANKBUF)                  */
int messbuf=1;                     /* game messages (MESSBUF)              */
int gangbuf=4;                     /* gangs (GANGBUF)                      */

/*
Credit charging and saving.  reload sets all four from the options.
*/
int gamcrd=0;                      /* credits a minute charged while in    */
                                   /*   the game (GAMCRD)                  */
int realcrd=60;                    /* credits a minute charged to every    */
                                   /*   user, exempt ones too (REALCRD);   */
                                   /*   reload turns it into credits per   */
                                   /*   slow cycle (divides by 60/secslow) */
int freemin=0;                     /* free minutes for exempt users        */
                                   /*   (FREEMIN)                          */
int buftosav=5;                    /* players saved per save_characters    */
                                   /*   call (BUFTOSAV)                    */

#ifdef GCWINNT
/*
These five words, and five more further down (spareopt6,
spareopt7, spareflag, spareopt8 and spareopt9), are never read
or written: the DLL has no access to them and no relocation that
points at them.  They may be separate ints, as written here, or the
tail of the variable before them; the bytes are the same either way.
Like the other variables they are defined without static: only this
file has them, but BC 4.52 warns about a static variable that nothing
uses, and a plain definition gives the same bytes.  They look like
settings the game stopped using (inferred).
*/
int spareopt1=5;                   /* never referenced                     */
int spareopt2=5;                   /* never referenced                     */
int spareopt3=5;                   /* never referenced                     */
int spareopt4=5;                   /* never referenced                     */
int spareopt5=2;                   /* never referenced                     */
#else
/*
These five words, and five more further down (unused_0050,
unused_00ae, unused_00c0, unused_0102 and unused_0104), are never read
or written: the DLL has no access to them and no relocation that
points at them.  They may be separate ints, as written here, or the
tail of the variable before them; the bytes are the same either way.
Like the other variables they are defined without static: only this
file has them, but BC 4.52 warns about a static variable that nothing
uses, and a plain definition gives the same bytes.  They look like
settings the game stopped using (inferred).
*/
int unused_001e=5;                 /* never referenced                     */
int unused_0020=5;                 /* never referenced                     */
int unused_0022=5;                 /* never referenced                     */
int unused_0024=5;                 /* never referenced                     */
int unused_0026=2;                 /* never referenced                     */
#endif

/*
Intervals of the background cycles (LJNBKGND), in seconds.  init
starts each cycle with rtkick() or my_rtkick() (3:1A7B-1B1B), and each
cycle re-arms itself with the same interval.  reload sets secoth and
secbuff from the options; it rounds secoth down to whole minutes, at
least 60 (3:0E8F-0EBC).  SYSOP can change seccreate (23:56B2).  No code
changes secslow, secmed or secfast, so their values here are the ones
used.
*/
int seccreate=5;                   /* seconds between monster creation     */
                                   /*   runs (background_monster_create)   */
int secoth=60;                     /* seconds between player data saves    */
                                   /*   (SECOTH; background_other)         */
int secbuff=60;                    /* seconds between buffer saves         */
                                   /*   (SECBUFF; background_save_buffers) */
int initflag=2;                    /* set to 1 by init (3:1803) and never  */
                                   /*   read; purpose unknown              */
int minoth=1;                      /* secoth in whole minutes, at least 1; */
                                   /*   set by reload (3:0EE7), never read */
int secslow=30;                    /* seconds between slow cycles          */
                                   /*   (background_slow)                  */
int secmed=3;                      /* seconds between medium cycles        */
                                   /*   (background_medium)                */
int secfast=1;                     /* seconds between fast cycles          */
                                   /*   (background_fast)                  */

/*
Character values.  init overwrites all five (3:1917-1947), so the
values it sets, given as "init:" below, are the ones the game uses.
create_player and train_level are in LJNUTIL.
*/
int newplrhp=10;                   /* maximum and current hit points       */
                                   /*   (player +0x0AE, +0x0B0); init: 20  */
int newplrunk=1000;                /* set to 1000 by init, never read;     */
                                   /*   purpose unknown                    */
int newplrenergy=100;              /* player +0x0B6 and the energy fields  */
                                   /*   +0x0B8/+0x0BA; init: 1000          */
int newplrval2=10;                 /* player +0x0BC (never read there);    */
                                   /*   init: 125                          */
int trainlives=5;                  /* lives train_level adds (at most 9 in */
                                   /*   all, 2:CB46); init: 5              */

/*
Currency.  usrcurnm is the sysop's name for the most valuable coin
(USRCURNM, "runic coins" in the shipped WCCMMUD.MSG), set by reload.
The four exchange rates are set by init (3:1953-1977) to the values
written here.  The currency code in LJNUTIL (cleanup_currency,
convert_currency, deduct_currency) and display_conversion_rates in
LJNDISP use them.
*/
char *usrcurnm=NULL;               /* name of the top currency (USRCURNM)  */
int platperrunic=100;              /* platinum pieces per top coin         */
int goldperplat=100;               /* gold pieces per platinum piece       */
int silvpergold=10;                /* silver pieces per gold piece         */
int copperpersilv=10;              /* copper pieces per silver piece       */

int deathhp=-10;                   /* hit points at which a player dies    */
                                   /*   (DEATHHP, -20000..0); reload also  */
                                   /*   caps it at 2000, which that option */
                                   /*   range can never reach              */
#ifdef GCWINNT
int spareopt6=3;                   /* never referenced (see above)         */
#else
int unused_0050=3;                 /* never referenced (see above)         */
#endif

/*
Fixed rooms.  init sets all four (3:1983-19C3) and checks that each
room exists; a missing room is reported ("Invalid starting room" and
so on) and replaced by room 1 (3:1C62-1D2F).
*/
long startroom=2140L;              /* where new characters start           */
long reincroom=2189L;              /* where a dead player is reborn        */
long evilreincroom=142L;           /* where a dead evil player is reborn   */
                                   /*   (evil points 40 or more, 2:6247)   */
long jailroom=376L;                /* the jail                             */

int xtralvl=1;                     /* levels of experience a player may    */
                                   /*   gain beyond his trained level      */
                                   /*   (XTRALVL)                          */
int regenmins=5;                   /* minutes before monsters regenerate   */
                                   /*   (generate_monster); only SYSOP     */
                                   /*   changes it (23:5751); meaning      */
                                   /*   inferred from SYSOP's "Minutes     */
                                   /*   before regenerating"               */
int gangexp=0;                     /* experience (x1000) needed to buy a   */
                                   /*   gang house (GANGEXP)               */
char talkchar='.';                 /* line prefix for talking (TALKCHAR)   */
char yellchar='"';                 /* line prefix for yelling (YELLCHAR)   */

/*
The only weapons that a class whose weapon class is WCLS_LIMITED may
use (user_can_use, 2:E85A-E8BD).  init sets them to items 100, 68 and
0 (3:19CF-19FC).
*/
long exemptitem1=0L;               /* first allowed weapon (item number)   */
long exemptitem2=0L;               /* second allowed weapon                */
long exemptitem3=0L;               /* third allowed weapon                 */

/*
Combat, chat and energy values.  No code changes them, so the values
written here are the ones the game uses.
*/
int smashrounds=15;                /* rounds a smashed victim stays down:  */
                                   /*   monster downrounds (9:4C51),       */
                                   /*   player +0x7CC (low byte, 9:3429)   */
int smashpenalty=35;               /* taken from the AV and DV of a        */
                                   /*   knocked-down player or monster,    */
                                   /*   not below 0 (9:155C, 9:1C9C)       */
int defchatrate=1;                 /* pages, gossips and auctions allowed  */
                                   /*   every 3 seconds, given by          */
                                   /*   load_player to a player whose      */
                                   /*   limits are still 0 (low byte)      */
int secenergy=5;                   /* seconds between energy cycles        */
                                   /*   (background_energy)                */

/*
Licensed users (registration and activation).  init passes the
ACTIVATE option to check_activation_code (LJNMISC1, called at 3:1783),
which sets both counts (16:1A0E-1B71):
  - 0 when the BBS registration number (bturno) is on the module's
    fixed list (is_bturno_listed);
  - for the code "DEMO": 16 if check_demo_variant says so (it always
    returns 0 in this build, 3:AC0F), else 256 while
    check_demo_days_left allows the demo, else 0;
  - for any other code: licusers counts down from its value here
    (256) to 0, and stops at the first count whose code from
    make_activation_code(bturno,count) equals the code entered; it
    ends at 0 when none does.  maxingame is then set to licusers.
So 256 is also the largest user count an activation code can unlock.
preload_and_generate_buffers (LJNBUFF) sets both to 0 when no database
update file is found and the game is not started (10:03FB-0407).
*/
int licusers=256;                  /* users the activation code allows;    */
                                   /*   shown as "MajorMUD - %d users"     */
int maxingame=0;                   /* most players allowed in the game at  */
                                   /*   once; SYSOP can set 1..licusers    */
                                   /*   (23:57C0-57F2)                     */
int maxtop=10;                     /* entries in the top lists (MAXTOP)    */

/*
Global commands that players may not use (INVGLO1 to INVGLO10),
checked by invalid_global.  reload frees the old copy, stores a new
stgopt() copy, and frees it again and stores NULL when it is empty.
*/
char *invglo1=NULL;                /* first disallowed global (INVGLO1)    */
char *invglo2=NULL;                /* (INVGLO2)                            */
char *invglo3=NULL;                /* (INVGLO3)                            */
char *invglo4=NULL;                /* (INVGLO4)                            */
char *invglo5=NULL;                /* (INVGLO5)                            */
char *invglo6=NULL;                /* (INVGLO6)                            */
char *invglo7=NULL;                /* (INVGLO7)                            */
char *invglo8=NULL;                /* (INVGLO8)                            */
char *invglo9=NULL;                /* (INVGLO9)                            */
char *invglo10=NULL;               /* (INVGLO10)                           */

char punhup=PUN_HIGH;              /* punishment for hanging up (PUNHUP,   */
                                   /*   PUN_ values; ljngame_huprou)       */
#ifdef GCWINNT
int spareopt7=100;                 /* never referenced (see above)         */
#else
int unused_00ae=100;               /* never referenced (see above)         */
#endif
int evilkeep=100;                  /* percentage of evil points to keep    */
                                   /*   (EVILKEEP; save_evil_points)       */
char *mailuser=NULL;               /* user who receives the module's       */
                                   /*   internal mail (MAILUSER)           */
int profchek=0;                    /* check for profanity (PROFCHEK)       */

/*
Pacing of the long-running jobs.  initrate paces the loading of the
record caches (preload_and_generate_buffers, LJNBUFF) and pollrate the
per-user polling routines (ljngame_user_polling_routine multiplies it
by a count, 3:2195); the exact unit of either has not been traced.
init sets both from the options and copies pollrate into curpollrate
(3:17D0-17FA).
*/
int initrate=100;                  /* rate of the buffer initialisation    */
                                   /*   (INITRATE); reinitialize_buffers   */
                                   /*   can set it, kept within 10..20000  */
int pollrate=200;                  /* polling counter in use (POLLRATE):   */
                                   /*   background_slow raises it by 50    */
                                   /*   (up to 10000) when more than 50    */
                                   /*   records were written back          */
                                   /*   (btvsaves) since the last slow     */
                                   /*   cycle, and lowers it by 50 when    */
                                   /*   fewer than 10 were (6:095E-09A8)   */
int curpollrate=200;               /* the POLLRATE value as configured;    */
                                   /*   background_slow never lowers       */
                                   /*   pollrate below it                  */

char expinten=1;                   /* show experience in TOPTEN (EXPINTEN) */
#ifdef GCWINNT
SHORT spareflag=1;                 /* never referenced (see above)         */
#else
int unused_00c0=1;                 /* never referenced (see above)         */
#endif
int lvldiff=10;                    /* largest level difference for         */
                                   /*   player fights (LVLDIFF); reload    */
                                   /*   sets 100 in tournament mode        */
                                   /*   (tournament == 2, 3:0185-01A2)     */
char demolvl=99;                   /* highest level without the NODMOKEY   */
                                   /*   key (DEMOLVL)                      */

/*
Hang-up penalties (ljngame_huprou), used when punhup says a hang-up
is punished.
*/
char minhuphp=25;                  /* least percentage lost (MINHUPHP)     */
char maxhuphp=50;                  /* most percentage lost (MAXHUPHP)      */
char maxhupit=100;                 /* most items lost (MAXHUPIT)           */

int inactive=3600;                 /* seconds of inactivity allowed        */
                                   /*   (INACTIVE); also the interval of   */
                                   /*   background_inactivity              */
char keepexp=1;                    /* keep some experience after final     */
                                   /*   death (KEEPEXP)                    */
char lightevy=1;                   /* SYSOP LIGHTNING may hit any player   */
                                   /*   (LIGHTEVY)                         */

/*
BBS keys that unlock or block parts of the game for a user.  reload
stores stgopt() copies of the key names.
*/
char *sysopkey=NULL;               /* needed for SYSOP commands (SYSOPKEY) */
char *loankey=NULL;                /* needed for bank loans (LOANKEY)      */
char *playkey=NULL;                /* needed to play (PLAYKEY)             */
char *noplayky=NULL;               /* bars a user from the game (NOPLAYKY) */
char *savekey=NULL;                /* needed to save a character (SAVEKEY) */
char *nodmokey=NULL;               /* needed to pass level demolvl         */
                                   /*   (NODMOKEY)                         */
char *nokickey=NULL;               /* no low-credit exits (NOKICKEY)       */
char *gamopkey=NULL;               /* needed for GAMEOP commands           */
                                   /*   (GAMOPKEY)                         */
char *auctkey=NULL;                /* takes away auctioning (AUCTKEY)      */
char *gosskey=NULL;                /* takes away gossiping (GOSSKEY)       */
char *nopaykey=NULL;               /* no credit charges (NOPAYKEY)         */

int gendergo=-1;                   /* gold charged to change gender        */
                                   /*   (GENDERGO); below 0, SET GENDER is */
                                   /*   refused (19:8A3A)                  */
char enablawf=1;                   /* players may choose Lawful            */
                                   /*   (ENABLAWF); reload clears it in    */
                                   /*   tournament mode                    */

/*
Evil point forgiveness (ljngame_mcurou), set by reload.
*/
int epcycle=60;                    /* minutes per forgiveness cycle        */
                                   /*   (EPCYCLE)                          */
int epamount=1;                    /* evil points forgiven per cycle       */
                                   /*   (EPAMOUNT)                         */
int maxepday=12;                   /* most evil points forgiven a day      */
                                   /*   (MAXEPDAY)                         */
#ifdef GCWINNT
int spareopt8=1;                   /* never referenced (see above)         */
int spareopt9=1;                   /* never referenced (see above)         */
#else
int unused_0102=1;                 /* never referenced (see above)         */
int unused_0104=1;                 /* never referenced (see above)         */
#endif
int deluser=1;                     /* delete the MajorMUD character when   */
                                   /*   the BBS account is deleted         */
                                   /*   (DELUSER; ljngame_dlarou)          */
