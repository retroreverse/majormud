/***************************************************************************
 *                                                                         *
 *   LJNUPDT.C                                                             *
 *                                                                         *
 *   MajorMUD database maintenance that runs a little at a time from a     *
 *   polling routine, so that the BBS keeps serving callers.  It applies a *
 *   database update file (WCCUPDAT format): each record carries a new     *
 *   race, class, room, shop, item, spell, known monster, message, text    *
 *   block or action, which either replaces the existing record field by   *
 *   field or is inserted as a new one.  The update runs automatically at  *
 *   startup when the file is present (LJNBUFF and LJNGAME drive it), or   *
 *   from the sysop menu (LJNGAME).  The file also reindexes the limited   *
 *   items (WCCITOWN) by searching active monsters, rooms and players for  *
 *   every limited item, cross-checks WCCUSERS against the BBS user        *
 *   accounts to offer deleting defunct characters or stripping their      *
 *   limited items, and rebuilds the monster quick references.             *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"

/*
The file's variables follow the order of its data segment (seg58): the
initialised ones first (0000-000F), then the uninitialised ones
(0010-0055); the string literals start at 0056.  None of the functions
has a static variable of its own.

The uninitialised variables from 0010 to 004B are declared here, before
#include "majormud.h", and the rest after the prototypes below.  Borland
C places uninitialised variables in the order in which their names were
first declared, and majormud.h declares xrefdelete and xrefitems (004C,
004D) extern for LJNGAME, so everything that lies before them must be
declared before the header.  The public variables themselves must be
defined after the header: when the header's extern declaration comes
after the definition, the compiler reaches the variable through ES like
another file's variable instead of through DS (both tested 2026-10-11
with BC 4.52).
*/

#ifndef GCWINNT
/* limited-item reindex (uninitialised, 0010-0049) */
static unsigned long lastitem;     /* highest item number to reindex       */
static unsigned long curitem;      /* item being reindexed                 */
static unsigned long roomnum;      /* rooms phase: next room number        */
static unsigned long mapnum;       /* rooms phase: map being searched      */
static unsigned monnum;            /* active phase: next active monster    */
static unsigned long lastmon;      /* active phase: highest active monster */
                                   /*   number, read when the phase starts */
static char userkey[UIDSIZ];       /* WCCUSERS key 0 (BBS user-id):        */
                                   /*   where the user scans resume, "" */
                                   /*   = from the start; shared by the */
                                   /*   reindex and both user checks */
static char refphase;              /* reindex phase, RFP_xxx below         */
static char unused_0045;           /* never referenced                     */
static struct itemown *ownrec;     /* WCCITOWN record buffer, allocated    */
                                   /*   (alczer, 65 bytes) on first use */

/* user cross-checks (uninitialised, 004A-004B) */
static char xrefasked;             /* deleted-user check: "Delete this     */
                                   /*   user?" was asked, answer pending */
static char itmxrefasked;          /* limited-item check: "Remove ALL      */
                                   /*   limited items?" asked, pending */

#endif
#include "majormud.h"
#ifndef GCWINNT

/*
The reindex progress message, and the "empty" user key.  Borland C (-d)
lets a literal share the tail of an earlier literal, so a plain "" normally
becomes a pointer to the final NUL of the first literal in the file (here
ds58:0079).  In the original, though, the empty key used by the five
"start from the first character" resets points at the final NUL of this
message (ds58:01BE).  Why is not known (an open question).
EMPTY_KEY is a pointer to that same NUL, so
the compiler produces the original address and the original bytes.  It
means "" and nothing else: userkey is empty after it.
*/
#define REINDEX_MSG "%d\rReindexing Limited Items:  "
#define EMPTY_KEY (REINDEX_MSG+sizeof(REINDEX_MSG)-1)
#endif

/* Phases of the limited-item reindex (refphase above).  The polling     */
/* routine dispatches on them (switch table at seg21:55BC); one item     */
/* goes through COUNT, ACTIVE, ROOMS, USERS and back to COUNT.           */
#define RFP_COUNT     0            /* count the item's WCCITOWN records    */
#define RFP_ACTIVE    1            /* search the active monsters           */
#define RFP_USERS     2            /* search the players' records          */
#define RFP_ROOMS     3            /* search the rooms of every map        */

/* Rooms phase: a map is given up after this many missing room numbers,  */
/* and the whole rooms search after this many maps (seg21:44DF, 4500).   */
#define MAXMISSING    100          /* missing rooms/maps before giving up  */
#define MAXPOSLONG    0x7FFFFFFFL  /* largest positive long: room and map  */
                                   /*   numbers above it end the walk      */

/* Other numbers used in the update and quick-reference code.            */
#define EXLOCKED      2            /* exit parameter value: locked (as in  */
                                   /*   LJNEXITS)                          */
#define NITEMLIST     10           /* entries in an item's class, race and */
                                   /*   negated-spell lists                */
#ifdef GCWINNT
#define TEXTOVERHEAD  25           /* NT WCCTEXT record overhead (+2 pad)  */
#else
#define TEXTOVERHEAD  23           /* DOS WCCTEXT record overhead          */
#endif
                                   /*   text: 22-byte header + closing NUL */
#define UPDSPEED_ALL  5            /* UPDATE_SPEED 5 = whole update at     */
                                   /*   startup, all in one go             */
#define QREF_DELAY    60           /* seconds until the quick references   */
                                   /*   are rebuilt a second time          */
#define MAXQREFS      2000         /* most entries in monqref[] (16000     */
                                   /*   bytes, 8 per entry, LJNGAME)       */

/* applying one update record to an existing record */
STATIC void apply_race_update(struct race *newrec,struct race *oldrec);
STATIC void apply_class_update(struct class *newrec,struct class *oldrec);
STATIC void apply_room_update(struct room *newrec,struct room *oldrec);
STATIC void apply_shop_update(struct shop *newrec,struct shop *oldrec);
STATIC void apply_item_update(struct item *newrec,struct item *oldrec);
STATIC void apply_spell_update(struct spell *newrec,struct spell *oldrec);
STATIC void apply_monster_update(struct monster *newrec,
                                 struct monster *oldrec);
STATIC void apply_message_update(struct mudmsg *newrec,
                                 struct mudmsg *oldrec);
STATIC void apply_action_update(struct action *newrec,
                                struct action *oldrec);
STATIC void apply_text_update(struct textblk *newrec,
                              struct textblk *oldrec);

/* inserting an update record that has no existing counterpart */
STATIC void add_race_from_update(struct race *newrec);
STATIC void add_class_from_update(struct class *newrec);
STATIC void add_room_from_update(struct room *newrec);
STATIC void add_shop_from_update(struct shop *newrec);
STATIC void add_item_from_update(struct item *newrec);
STATIC void add_spell_from_update(struct spell *newrec);
STATIC void add_monster_from_update(struct monster *newrec);
STATIC void add_message_from_update(struct mudmsg *newrec);
STATIC void add_text_from_update(struct textblk *newrec);
STATIC void add_action_from_update(struct action *newrec);

/* dispatching one update record by its type */
STATIC void apply_update_record(struct updrec *rec);

/*
The rest of the variables, in data-segment order: the initialised ones
(0000-000F), then the uninitialised ones from 004C on.
*/

/* database update (initialised) */
#ifdef GCWINNT
static DFAFILE *updbb=NULL;        /* the open update file, NULL = none    */
#else
static BTVFILE *updbb=NULL;        /* the open update file, NULL = none    */
#endif
static long updseq=0L;             /* seqnum of the last record applied:   */
                                   /*   key for the next GETGT */
char upddbopen=0;                  /* 1 = automatic update at startup is   */
                                   /*   running: no progress output, and */
                                   /*   the sysop menu update is refused */

/* limited-item reindex (initialised) */
static char quickref=1;            /* 1 = quick reindex: an item whose     */
                                   /*   count matches its owner records is */
                                   /*   skipped; 0 = full ('F'): every */
                                   /*   limited item is searched */

/* defunct-user limits, changed from the sysop menu (initialised) */
int purgemins=60;                  /* minutes of play: users who played    */
                                   /*   less are offered for deletion */
int purgedays=14;                  /* days without playing before a user   */
                                   /*   is offered for deletion */
int purgeexp=1000;                 /* users with less experience than this */
                                   /*   are offered for deletion */
#ifdef GCWINNT

/* limited-item reindex (uninitialised, 0010-0049) */
static unsigned long lastitem=0;   /* highest item number to reindex       */
static unsigned long curitem=0;    /* item being reindexed                 */
static unsigned long roomnum=0;    /* rooms phase: next room number        */
static unsigned long mapnum=0;     /* rooms phase: map being searched      */
static unsigned monnum=0;          /* active phase: next active monster    */
static unsigned long lastmon=0;    /* active phase: highest active monster */
                                   /*   number, read when the phase starts */
static char userkey[UIDSIZ]="";    /* WCCUSERS key 0 (BBS user-id):        */
                                   /*   where the user scans resume, "" */
                                   /*   = from the start; shared by the */
                                   /*   reindex and both user checks */
static char refphase=0;            /* reindex phase, RFP_xxx below         */
static struct itemown *ownrec=NULL; /* WCCITOWN record buffer, allocated    */
                                   /*   (alczer, 65 bytes) on first use */

/* user cross-checks (uninitialised, 004A-004B) */
static char xrefasked=0;           /* deleted-user check: "Delete this     */
                                   /*   user?" was asked, answer pending */
static char itmxrefasked=0;        /* limited-item check: "Remove ALL      */
                                   /*   limited items?" asked, pending */
#endif

/* user cross-checks, continued (uninitialised, 004C-004D) */
char xrefdelete;                   /* sysop's answer: 1 = delete the user  */
char xrefitems;                    /* sysop's answer: 1 = strip the items  */

/* rooms phase of the reindex (uninitialised, 004E-0055) */
static int emptymaps;              /* maps whose first gap came before any */
                                   /*   room was found (stop at MAXMISSING)*/
static int missrooms;              /* missing room numbers in this map     */
static int roomfound;              /* 1 = a room was found in this map     */
static int mapcounted;             /* 1 = this map was counted in emptymaps*/

/*
Applies one race record from the update file to the race that already
exists in the game (oldrec is the cached copy that get_race_data()
returned; apply_update_record() calls this when the race number is
found, and add_race_from_update() when it is not).

The two records are compared field by field: the name, the six-byte
string at +0x05C, the minimum and maximum stats, the HP bonus, energy,
"restored" value, experience percentage, starting character points and
all ten ability slots (number and value).  If anything differs, the
whole update record is copied over the cached one and the cache slot is
marked modified, so the race is written back to WCCRACE.  A record that
is already up to date is left alone.

While the sysop runs the update from the menu (upddbopen is 0) every
record turns the "please wait" spinner one step; during the automatic
update at startup there is nobody to show it to.  A NULL record does
nothing.
*/
STATIC void
apply_race_update(                 /* merge an updated race record         */
struct race *newrec,               /*   race as read from the update file  */
struct race *oldrec)               /*   race as it is now (cache slot)     */
{
     int i;                        /* ability slot                         */
     char changed;                 /* 1 = an ability differs               */

     changed=0;
     if (newrec == NULL || oldrec == NULL) {
          return;
     }

     /* has any of the ten abilities (number or value) changed? */
     for (i=0 ; i < NRECABILS ; i++) {
          if (newrec->abilities[i] != oldrec->abilities[i]
           || newrec->abilvals[i] != oldrec->abilvals[i]) {
               changed=1;
          }
     }

     /* if anything at all differs, take the whole update record over */
#ifdef GCWINNT
     if (strcmp(newrec->name,oldrec->name) != 0
      || strcmp(newrec->sparename,oldrec->sparename) != 0
      || newrec->minint != oldrec->minint
      || newrec->minwil != oldrec->minwil
      || newrec->minstr != oldrec->minstr
      || newrec->minhea != oldrec->minhea
      || newrec->minagi != oldrec->minagi
      || newrec->mincha != oldrec->mincha
      || newrec->maxint != oldrec->maxint
      || newrec->maxwil != oldrec->maxwil
      || newrec->maxstr != oldrec->maxstr
      || newrec->maxhea != oldrec->maxhea
      || newrec->maxagi != oldrec->maxagi
      || newrec->maxcha != oldrec->maxcha
      || newrec->hpbonus != oldrec->hpbonus
      || newrec->maxenergy != oldrec->maxenergy
      || newrec->restored != oldrec->restored
      || newrec->exp != oldrec->exp
      || newrec->basecp != oldrec->basecp
      || changed != 0) {
#else
     if (strcmp(newrec->name,oldrec->name) != 0
      || strcmp(newrec->unk_0x05C,oldrec->unk_0x05C) != 0
      || newrec->minint != oldrec->minint
      || newrec->minwil != oldrec->minwil
      || newrec->minstr != oldrec->minstr
      || newrec->minhea != oldrec->minhea
      || newrec->minagi != oldrec->minagi
      || newrec->mincha != oldrec->mincha
      || newrec->maxint != oldrec->maxint
      || newrec->maxwil != oldrec->maxwil
      || newrec->maxstr != oldrec->maxstr
      || newrec->maxhea != oldrec->maxhea
      || newrec->maxagi != oldrec->maxagi
      || newrec->maxcha != oldrec->maxcha
      || newrec->hpbonus != oldrec->hpbonus
      || newrec->maxenergy != oldrec->maxenergy
      || newrec->restored != oldrec->restored
      || newrec->exp != oldrec->exp
      || newrec->basecp != oldrec->basecp
      || changed != 0) {
#endif
          memcpy(oldrec,newrec,sizeof(struct race));
          oldrec->modified=1;      /* cache slot must be saved to WCCRACE  */
     }

     /* sysop-menu update: show one step of the wait spinner */
     if (upddbopen == 0) {
#ifdef GCWINNT
          if (oldrec->modified) {
               prf_wait_cycle();
          }
          else {
               prf_wait_cycle();
          }
#else
          prf_wait_cycle();
#endif
          tell_user(usrnum);
     }
}

/*
Applies one class record from the update file to the class that already
exists in the game (oldrec is the cached copy from get_class_data(); the
caller is apply_update_record()).

The records are compared field by field: the name, the six-byte string
at +0x05E, the HP values, experience percentage, attack multiplier,
energy and "restored" values, magery type and level, weapon and armour
types, combat value, the level-title text block and all ten ability
slots.  If anything differs, the whole update record is copied over the
cached one and the cache slot is marked modified, so the class is
written back to WCCCLASS.

As with every record of a sysop-run update, the wait spinner turns one
step when upddbopen is 0.  A NULL record does nothing.
*/
STATIC void
apply_class_update(                /* merge an updated class record        */
struct class *newrec,              /*   class as read from the update file */
struct class *oldrec)              /*   class as it is now (cache slot)    */
{
     int i;                        /* ability slot                         */
     char changed;                 /* 1 = an ability differs               */

     changed=0;
     if (newrec == NULL || oldrec == NULL) {
          return;
     }

     /* has any of the ten abilities (number or value) changed? */
     for (i=0 ; i < NRECABILS ; i++) {
          if (newrec->abilities[i] != oldrec->abilities[i]
           || newrec->abilvals[i] != oldrec->abilvals[i]) {
               changed=1;
          }
     }

     /* if anything at all differs, take the whole update record over */
#ifdef GCWINNT
     if (strcmp(newrec->name,oldrec->name) != 0
      || strcmp(newrec->sparename,oldrec->sparename) != 0
      || newrec->basehp != oldrec->basehp
      || newrec->hplevel != oldrec->hplevel
      || newrec->exp != oldrec->exp
      || newrec->attmult != oldrec->attmult
      || newrec->maxenergy != oldrec->maxenergy
      || newrec->restored != oldrec->restored
      || newrec->magery != oldrec->magery
      || newrec->magelvl != oldrec->magelvl
      || newrec->weapon != oldrec->weapon
      || newrec->armour != oldrec->armour
      || newrec->combat != oldrec->combat
      || newrec->titles != oldrec->titles
      || changed != 0) {
#else
     if (strcmp(newrec->name,oldrec->name) != 0
      || strcmp(newrec->unk_0x05E,oldrec->unk_0x05E) != 0
      || newrec->basehp != oldrec->basehp
      || newrec->hplevel != oldrec->hplevel
      || newrec->exp != oldrec->exp
      || newrec->attmult != oldrec->attmult
      || newrec->maxenergy != oldrec->maxenergy
      || newrec->restored != oldrec->restored
      || newrec->magery != oldrec->magery
      || newrec->magelvl != oldrec->magelvl
      || newrec->weapon != oldrec->weapon
      || newrec->armour != oldrec->armour
      || newrec->combat != oldrec->combat
      || newrec->titles != oldrec->titles
      || changed != 0) {
#endif
          memcpy(oldrec,newrec,sizeof(struct class));
          oldrec->modified=1;      /* cache slot must be saved to WCCCLASS */
     }

     /* sysop-menu update: show one step of the wait spinner */
     if (upddbopen == 0) {
#ifdef GCWINNT
          if (oldrec->modified) {
               prf_wait_cycle();
          }
          else {
               prf_wait_cycle();
          }
#else
          prf_wait_cycle();
#endif
          tell_user(usrnum);
     }
}

/*
Applies one room record from the update file to the room that already
exists in the game (oldrec is the cached copy from get_room_data(); the
caller is apply_update_record()).  Unlike races and classes, a room
holds run-time state that must survive an update (monsters, items and
coins lying there, door states, found hidden items), so it is never
copied whole: only the fields that the map designer sets are compared
and copied, one by one.

First the function decides whether anything changed:
  * every exit: destination and exit type, then the exit parameters
    for that exit type, leaving out the one that the game itself
    changes at run time where there is one (a lock, a trap's armed
    state, a hidden exit's found flags);
  * the ten placed items;
  * any hidden item in the update record counts as a change;
  * the room flags Protected, Patrol and Owned are brought into line
    with the update in both directions, and Gang House is cleared when
    the update does not have it (it is never set from the update);
  * then the names, description lines, map file and the other design
    fields (type, shop, levels, generation, light, gang house, monster
    group, death and hang-up rooms, text blocks, regeneration, area
    limit, controlling room, specific monster, room spell, pick-lock
    trap).

When something changed, the design fields are copied over the cached
room.  An exit whose type changed takes all four parameters from the
update; for an exit of the same type a key, door or gate is locked again,
a spell or user-count exit keeps its exitpar2s, and every other type
takes all four parameters.  Hidden items of the update that
cannot be picked up (item.gettable 0) are put in a free hidden slot
unless the room already has them; while looking, hidden slots that hold
an item that no longer exists, or a gettable item without a copy limit,
are emptied.  The cache slot is then marked changed, so the room is written
back to its map file.

As with every record of a sysop-run update, the wait spinner turns one
step when upddbopen is 0.  A NULL record does nothing.
*/
STATIC void
apply_room_update(                 /* merge an updated room record         */
struct room *newrec,               /*   room as read from the update file  */
struct room *oldrec)               /*   room as it is now (cache slot)     */
{
     char changed;                 /* 1 = the room differs from the update */
     int i,j;                      /* exit/slot index; inner slot index    */
     struct item *itm;             /* item being looked up                 */
     char found,placed;            /* hidden item already there; put in    */

     changed=0;
     if (newrec == NULL || oldrec == NULL) {
          return;
     }

     /*
     Exits: a different destination or exit type is a change.  For an
     exit of the same type only some of the four parameters are
     compared.  The one left out is, where known, state that the game
     changes while it runs: exitpar2s of a key exit is its lock (LJNEXITS
     locks it again with 2) and of a trap its armed state; exitpar1s of
     a door or gate is its lock and of a hidden exit its found flags
     (EXF_xxx).  What exitpar2s of a spell or user-count exit and
     exitpar3s of a timed exit hold at run time is not established.  The
     loop stops at the first change.
     */
     for (i=0 ; i < NDIRS && changed == 0 ; i++) {
          if (newrec->exits[i] != oldrec->exits[i]
           || newrec->exittypes[i] != oldrec->exittypes[i]) {
               changed=1;
          }
          if (changed == 0) {
               switch (newrec->exittypes[i]) {
               case EXIT_SPELL:
               case EXIT_KEY:
               case EXIT_TRAP:
               case EXIT_USERCOUNT:
               case EXIT_SPELLTRAP:
                    /* leave out exitpar2s (lock, trap state) */
                    if (newrec->exitpar1s[i] != oldrec->exitpar1s[i]
                     || newrec->exitpar3s[i] != oldrec->exitpar3s[i]
                     || newrec->exitpar4s[i] != oldrec->exitpar4s[i]) {
                         changed=1;
                    }
                    break;
               case EXIT_TIMED:
                    /* leave out exitpar3s */
                    if (newrec->exitpar1s[i] != oldrec->exitpar1s[i]
                     || newrec->exitpar2s[i] != oldrec->exitpar2s[i]
                     || newrec->exitpar4s[i] != oldrec->exitpar4s[i]) {
                         changed=1;
                    }
                    break;
               case EXIT_HIDDEN:
               case EXIT_DOOR:
               case EXIT_GATE:
                    /* leave out exitpar1s (lock, found flags) */
                    if (newrec->exitpar2s[i] != oldrec->exitpar2s[i]
                     || newrec->exitpar3s[i] != oldrec->exitpar3s[i]
                     || newrec->exitpar4s[i] != oldrec->exitpar4s[i]) {
                         changed=1;
                    }
                    break;
               case EXIT_NORMAL:
#ifdef GCWINNT
               case EXIT_ITEM:
               case EXIT_TOLL:
               case EXIT_ACTION:
               case EXIT_MAPCHANGE:
               case EXIT_TEXT:
               case EXIT_REMOTE:
               case EXIT_CLASS:
               case EXIT_RACE:
               case EXIT_LEVEL:
               case EXIT_TICKET:
               case EXIT_BLOCKGUARD:
#endif
               default:
#ifndef GCWINNT
                    /* every other exit type: all four parameters */
#endif
                    if (newrec->exitpar1s[i] != oldrec->exitpar1s[i]
                     || newrec->exitpar2s[i] != oldrec->exitpar2s[i]
                     || newrec->exitpar3s[i] != oldrec->exitpar3s[i]
                     || newrec->exitpar4s[i] != oldrec->exitpar4s[i]) {
                         changed=1;
                    }
                    break;
               }
          }
     }

     /* placed items */
     for (i=0 ; i < NPLACED && changed == 0 ; i++) {
          if (newrec->placed[i] != oldrec->placed[i]) {
               changed=1;
          }
     }

     /* any hidden item in the update record means work to do */
     for (i=0 ; i < NHIDITEMS && changed == 0 ; i++) {
          if (newrec->hiditems[i] != 0L) {
               changed=1;
          }
     }

     /*
     Room flags: Protected, Patrol and Owned follow the update both ways;
     these are fixed in the cached record straight away.
     */
     if ((newrec->flags&RF_PROTECTED) && !(oldrec->flags&RF_PROTECTED)) {
          oldrec->flags|=RF_PROTECTED;
          changed=1;
     }
     if ((oldrec->flags&RF_PROTECTED) && !(newrec->flags&RF_PROTECTED)) {
          oldrec->flags&=~RF_PROTECTED;
          changed=1;
     }
     if ((newrec->flags&RF_PATROL) && !(oldrec->flags&RF_PATROL)) {
          oldrec->flags|=RF_PATROL;
          changed=1;
     }
     if ((oldrec->flags&RF_PATROL) && !(newrec->flags&RF_PATROL)) {
          oldrec->flags&=~RF_PATROL;
          changed=1;
     }
     if ((newrec->flags&RF_OWNED) && !(oldrec->flags&RF_OWNED)) {
          oldrec->flags|=RF_OWNED;
          changed=1;
     }
     if ((oldrec->flags&RF_OWNED) && !(newrec->flags&RF_OWNED)) {
          oldrec->flags&=~RF_OWNED;
          changed=1;
     }
     /* Gang House is only ever cleared by an update, never set */
     if ((oldrec->flags&RF_GANGHOUSE) && !(newrec->flags&RF_GANGHOUSE)) {
          oldrec->flags&=~RF_GANGHOUSE;
          changed=1;
     }

     /* then the remaining design fields */
#ifdef GCWINNT
     if (changed != 0 /* an exit, item or flag differed                    */
      || strcmp(newrec->name,oldrec->name) != 0 /* room name               */
      || strcmp(newrec->desc[0],oldrec->desc[0]) != 0 /* description       */
      || strcmp(newrec->desc[1],oldrec->desc[1]) != 0
      || strcmp(newrec->desc[2],oldrec->desc[2]) != 0
      || strcmp(newrec->desc[3],oldrec->desc[3]) != 0
      || strcmp(newrec->desc[4],oldrec->desc[4]) != 0
      || strcmp(newrec->desc[5],oldrec->desc[5]) != 0
      || strcmp(newrec->desc[6],oldrec->desc[6]) != 0
      || strcmp(newrec->mapfile,oldrec->mapfile) != 0 /* ANSI map file     */
      || newrec->type != oldrec->type /* room type                         */
      || newrec->shopnum != oldrec->shopnum /* shop, bank or trainer       */
      || newrec->minlevel != oldrec->minlevel /* generation levels         */
      || newrec->maxlevel != oldrec->maxlevel
      || newrec->genmonster != oldrec->genmonster /* generation monster    */
      || newrec->light != oldrec->light /* light level                     */
      || newrec->ganghouse != oldrec->ganghouse /* gang house number       */
      || newrec->maxmonsters != oldrec->maxmonsters /* most monsters       */
      || newrec->sparegen != oldrec->sparegen /* purpose unknown         */
      || newrec->mongroup != oldrec->mongroup /* monster group             */
      || newrec->deathroom != oldrec->deathroom /* reincarnation room      */
      || newrec->huproom != oldrec->huproom /* room for a hang-up          */
      || newrec->cmdtext != oldrec->cmdtext /* room command text           */
      || newrec->sparetext != oldrec->sparetext /* purpose unknown         */
      || newrec->roomspell != oldrec->roomspell /* spell on players        */
      || newrec->picktrap != oldrec->picktrap /* pick-lock trap spell      */
      || newrec->regendelay != oldrec->regendelay /* regen minutes         */
      || newrec->areamax != oldrec->areamax /* area monster maximum        */
      || newrec->ctlroom != oldrec->ctlroom /* controlling room            */
      || newrec->protmsg != oldrec->protmsg /* protected reason            */
      || newrec->specmon != oldrec->specmon) { /* specific monster         */
#else
     if (changed != 0 /* an exit, item or flag differed                    */
      || strcmp(newrec->name,oldrec->name) != 0 /* room name               */
      || strcmp(newrec->desc[0],oldrec->desc[0]) != 0 /* description       */
      || strcmp(newrec->desc[1],oldrec->desc[1]) != 0
      || strcmp(newrec->desc[2],oldrec->desc[2]) != 0
      || strcmp(newrec->desc[3],oldrec->desc[3]) != 0
      || strcmp(newrec->desc[4],oldrec->desc[4]) != 0
      || strcmp(newrec->desc[5],oldrec->desc[5]) != 0
      || strcmp(newrec->desc[6],oldrec->desc[6]) != 0
      || strcmp(newrec->mapfile,oldrec->mapfile) != 0 /* ANSI map file     */
      || newrec->type != oldrec->type /* room type                         */
      || newrec->shopnum != oldrec->shopnum /* shop, bank or trainer       */
      || newrec->minlevel != oldrec->minlevel /* generation levels         */
      || newrec->maxlevel != oldrec->maxlevel
      || newrec->genmonster != oldrec->genmonster /* generation monster    */
      || newrec->light != oldrec->light /* light level                     */
      || newrec->ganghouse != oldrec->ganghouse /* gang house number       */
      || newrec->maxmonsters != oldrec->maxmonsters /* most monsters       */
      || newrec->unk_0x555 != oldrec->unk_0x555 /* purpose unknown         */
      || newrec->mongroup != oldrec->mongroup /* monster group             */
      || newrec->deathroom != oldrec->deathroom /* reincarnation room      */
      || newrec->huproom != oldrec->huproom /* room for a hang-up          */
      || newrec->cmdtext != oldrec->cmdtext /* room command text           */
      || newrec->unk_0x5AF != oldrec->unk_0x5AF /* purpose unknown         */
      || newrec->roomspell != oldrec->roomspell /* spell on players        */
      || newrec->picktrap != oldrec->picktrap /* pick-lock trap spell      */
      || newrec->regendelay != oldrec->regendelay /* regen minutes         */
      || newrec->areamax != oldrec->areamax /* area monster maximum        */
      || newrec->ctlroom != oldrec->ctlroom /* controlling room            */
      || newrec->protmsg != oldrec->protmsg /* protected reason            */
      || newrec->specmon != oldrec->specmon) { /* specific monster         */
#endif
          /*
          Exits: the destination always comes from the update.  An exit
          whose type changed takes all four parameters from it.  An exit
          of the same type keeps only what the switch below keeps: a key
          exit, door or gate is locked again (2 is the locked state, as
          in LJNEXITS), a spell or user-count exit keeps exitpar2s, and
          every other type takes all four parameters.  This is less
          careful than the comparison above: hidden exits, traps and
          timed exits lose their run-time state here.
          */
          for (i=0 ; i < NDIRS ; i++) {
               oldrec->exits[i]=newrec->exits[i];
               if (oldrec->exittypes[i] != newrec->exittypes[i]) {
                    oldrec->exittypes[i]=newrec->exittypes[i];
                    oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                    oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                    oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                    oldrec->exitpar4s[i]=newrec->exitpar4s[i];
               }
               else {
                    oldrec->exittypes[i]=newrec->exittypes[i];
                    switch (oldrec->exittypes[i]) {
#ifdef GCWINNT
                    case EXIT_SPELL:
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
#endif
                    case EXIT_KEY:
#ifndef GCWINNT
                         /* key exit: locked again (exitpar2s 2) */
#endif
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar2s[i]=EXLOCKED;
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
#ifdef GCWINNT
                    case EXIT_TRAP:
                    case EXIT_SPELLTRAP:
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
#else
                    case EXIT_SPELL:
#endif
                    case EXIT_USERCOUNT:
#ifndef GCWINNT
                         /* keep exitpar2s as it is */
#endif
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
#ifdef GCWINNT
                    case EXIT_TIMED:
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
                    case EXIT_HIDDEN:
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
                    case EXIT_GATE:
                         oldrec->exitpar1s[i]=EXLOCKED;
                         oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
#endif
                    case EXIT_DOOR:
#ifndef GCWINNT
                    case EXIT_GATE:
                         /* door or gate: locked again (exitpar1s 2) */
#endif
                         oldrec->exitpar1s[i]=EXLOCKED;
                         oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
                    case EXIT_NORMAL:
                    case EXIT_ITEM:
                    case EXIT_TOLL:
                    case EXIT_ACTION:
#ifndef GCWINNT
                    case EXIT_HIDDEN:
#endif
                    case EXIT_MAPCHANGE:
#ifndef GCWINNT
                    case EXIT_TRAP:
#endif
                    case EXIT_TEXT:
                    case EXIT_REMOTE:
                    case EXIT_CLASS:
                    case EXIT_RACE:
                    case EXIT_LEVEL:
#ifndef GCWINNT
                    case EXIT_TIMED:
#endif
                    case EXIT_TICKET:
                    case EXIT_BLOCKGUARD:
#ifndef GCWINNT
                    case EXIT_SPELLTRAP:
#endif
                    default:
                         /*
                         All four parameters from the update.  The list
                         names every exit type except Alignment, Delay,
                         Cast and Ability (20-23), which reach this code
                         through default; the original lists them this
                         way (the jump table needs it), probably because
                         those four types came later *(inferred)*.
                         */
                         oldrec->exitpar1s[i]=newrec->exitpar1s[i];
                         oldrec->exitpar2s[i]=newrec->exitpar2s[i];
                         oldrec->exitpar3s[i]=newrec->exitpar3s[i];
                         oldrec->exitpar4s[i]=newrec->exitpar4s[i];
                         break;
                    }
               }
          }

          /* placed items */
          for (i=0 ; i < NPLACED ; i++) {
               oldrec->placed[i]=newrec->placed[i];
          }

          /*
          Hidden items: every hidden item of the update that cannot be
          picked up must be in the room.  Look for it in the room's
          hidden slots, emptying on the way any slot whose item no
          longer exists or is a gettable item without a copy limit; if
          it is not there, put it in the first free slot.  (Gettable
          hidden items of the update are not added.)
          */
          for (i=0 ; i < NHIDITEMS ; i++) {
               if (newrec->hiditems[i] == 0L) {
                    continue;
               }
               itm=get_item_data(newrec->hiditems[i]);
               if (itm == NULL || itm->gettable != 0) {
                    continue;      /* only items that cannot be picked up  */
               }

               /* is it in the room already?  (tidy the slots on the way) */
               found=0;
               for (j=0 ; found == 0 && j < NHIDITEMS ; j++) {
                    if (oldrec->hiditems[j] == 0L) {
                         continue;
                    }
                    if (oldrec->hiditems[j] == newrec->hiditems[i]) {
                         found=1;
                    }
                    else {
                         itm=get_item_data(oldrec->hiditems[j]);
#ifdef GCWINNT
                         if (itm != NULL) {
                              if (itm->gettable != 0 && itm->limit == 0) {
                                   oldrec->hiditems[j]=0L;
                                   oldrec->hiduses[j]=-1;
                              }
                         }
                         else {
#else
                         if (itm == NULL
                          || (itm->gettable != 0 && itm->limit == 0)) {
                              /* gone, or unlimited loot: empty the slot */
                              /* (-1 uses = none)                         */
#endif
                              oldrec->hiditems[j]=0L;
                              oldrec->hiduses[j]=-1;
                         }
                    }
               }

               /* not there: put it in the first free hidden slot */
               if (found == 0) {
                    placed=0;
                    for (j=0 ; placed == 0 && j < NHIDITEMS ; j++) {
                         if (oldrec->hiditems[j] == 0L) {
                              oldrec->hiditems[j]=newrec->hiditems[i];
                              oldrec->hiduses[j]=newrec->hiduses[i];
                              placed=1;
                         }
                    }
               }
          }

          /* name, description lines and map file */
          strcpy(oldrec->name,newrec->name);
          strcpy(oldrec->desc[0],newrec->desc[0]);
          strcpy(oldrec->desc[1],newrec->desc[1]);
          strcpy(oldrec->desc[2],newrec->desc[2]);
          strcpy(oldrec->desc[3],newrec->desc[3]);
          strcpy(oldrec->desc[4],newrec->desc[4]);
          strcpy(oldrec->desc[5],newrec->desc[5]);
          strcpy(oldrec->desc[6],newrec->desc[6]);
          strcpy(oldrec->mapfile,newrec->mapfile);

          /* the other design fields */
          oldrec->type=newrec->type;
          oldrec->shopnum=newrec->shopnum;
          oldrec->minlevel=newrec->minlevel;
          oldrec->maxlevel=newrec->maxlevel;
          oldrec->genmonster=newrec->genmonster;
          oldrec->light=newrec->light;
          oldrec->ganghouse=newrec->ganghouse;
          oldrec->maxmonsters=newrec->maxmonsters;
#ifdef GCWINNT
          oldrec->sparegen=newrec->sparegen; /* purpose unknown          */
#else
          oldrec->unk_0x555=newrec->unk_0x555; /* purpose unknown          */
#endif
          oldrec->mongroup=newrec->mongroup;
          oldrec->deathroom=newrec->deathroom;
          oldrec->huproom=newrec->huproom;
          oldrec->cmdtext=newrec->cmdtext;
#ifdef GCWINNT
          oldrec->sparetext=newrec->sparetext; /* purpose unknown          */
#else
          oldrec->unk_0x5AF=newrec->unk_0x5AF; /* purpose unknown          */
#endif
          oldrec->regendelay=newrec->regendelay;
          oldrec->areamax=newrec->areamax;
          oldrec->ctlroom=newrec->ctlroom;
          oldrec->specmon=newrec->specmon;
          oldrec->protmsg=newrec->protmsg;
          oldrec->roomspell=newrec->roomspell;
          oldrec->picktrap=newrec->picktrap;
          oldrec->changed=1;       /* cache slot must be saved to the map  */

          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
     else {
          /* unchanged: still one spinner step (sysop-menu update) */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Applies one shop record from the update file to the shop that already
exists in the game (oldrec is the cached copy from get_shop_data(); the
caller is apply_update_record()).  Each field that differs is copied
on its own and the cache slot is marked dirty, so the shop is written
back to WCCSHOPS; fields that are the same are not touched.

Gang shops are left alone completely, whether the update or the game
has the shop as one: their stock, prices and owner are set by the gang
that runs the shop (STOCK, UNSTOCK) and are kept in the item arrays.

The name, the three description lines and the training and price
settings are taken over when they differ.  When the shop type changes,
the whole stock list (items, restock ceilings, quantities, restock
times, copies and chances) is copied.  Then every stock slot is compared
again: a different item brings its quantity with it, while a different
restock ceiling, time, copy count or chance is copied on its own (the
quantity in stock is otherwise kept, so an update does not refill or
empty the shelves).

As with every record of a sysop-run update, the wait spinner turns one
step when upddbopen is 0.  A NULL record does nothing.
*/
STATIC void
apply_shop_update(                 /* merge an updated shop record         */
struct shop *newrec,               /*   shop as read from the update file  */
struct shop *oldrec)               /*   shop as it is now (cache slot)     */
{
     int i;                        /* stock slot                           */

     if (newrec == NULL || oldrec == NULL) {
          return;
     }

     /* gang shops belong to their gang: never touched by an update */
     if (newrec->type == SHOP_GANG || oldrec->type == SHOP_GANG) {
          return;
     }

     /* the name and the three description lines */
     if (strcmp(newrec->name,oldrec->name) != 0) {
          strcpy(oldrec->name,newrec->name);
          oldrec->dirty=1;
     }
     if (strcmp(newrec->desc[0],oldrec->desc[0]) != 0) {
          strcpy(oldrec->desc[0],newrec->desc[0]);
          oldrec->dirty=1;
     }
     if (strcmp(newrec->desc[1],oldrec->desc[1]) != 0) {
          strcpy(oldrec->desc[1],newrec->desc[1]);
          oldrec->dirty=1;
     }
     if (strcmp(newrec->desc[2],oldrec->desc[2]) != 0) {
          strcpy(oldrec->desc[2],newrec->desc[2]);
          oldrec->dirty=1;
     }

     /* training levels and class, markup, ownable and expandable flags */
     if (newrec->minlevel != oldrec->minlevel
      || newrec->maxlevel != oldrec->maxlevel
      || newrec->markup != oldrec->markup
      || newrec->ownable != oldrec->ownable
      || newrec->expandable != oldrec->expandable
      || newrec->trainclass != oldrec->trainclass) {
          oldrec->minlevel=newrec->minlevel;
          oldrec->maxlevel=newrec->maxlevel;
          oldrec->markup=newrec->markup;
          oldrec->ownable=newrec->ownable;
          oldrec->expandable=newrec->expandable;
          oldrec->trainclass=newrec->trainclass;
          oldrec->dirty=1;
     }

     /* a new shop type: take the whole stock list from the update */
     if (newrec->type != oldrec->type) {
          oldrec->type=newrec->type;
          oldrec->dirty=1;
          for (i=0 ; i < NSHOPITEMS ; i++) {
               oldrec->items[i]=newrec->items[i];
               oldrec->maxqty[i]=newrec->maxqty[i];
               oldrec->qty[i]=newrec->qty[i];
               oldrec->regentime[i]=newrec->regentime[i];
               oldrec->regennum[i]=newrec->regennum[i];
               oldrec->regenpct[i]=newrec->regenpct[i];
          }
     }

     /* then slot by slot: copy whatever still differs */
     for (i=0 ; i < NSHOPITEMS ; i++) {
          if (oldrec->items[i] != newrec->items[i]) {
               /* a different item: its stock comes with it */
               oldrec->items[i]=newrec->items[i];
               oldrec->qty[i]=newrec->qty[i];
               oldrec->dirty=1;
          }
          if (oldrec->maxqty[i] != newrec->maxqty[i]) {
               oldrec->maxqty[i]=newrec->maxqty[i];
               oldrec->dirty=1;
          }
          if (oldrec->regentime[i] != newrec->regentime[i]) {
               oldrec->regentime[i]=newrec->regentime[i];
               oldrec->dirty=1;
          }
          if (oldrec->regennum[i] != newrec->regennum[i]) {
               oldrec->regennum[i]=newrec->regennum[i];
               oldrec->dirty=1;
          }
          if (oldrec->regenpct[i] != newrec->regenpct[i]) {
               oldrec->regenpct[i]=newrec->regenpct[i];
               oldrec->dirty=1;
          }
     }

     /* sysop-menu update: show one step of the wait spinner */
     if (upddbopen == 0) {
#ifdef GCWINNT
          if (oldrec->dirty) {
               prf_wait_cycle();
          }
          else {
               prf_wait_cycle();
          }
#else
          prf_wait_cycle();
#endif
          tell_user(usrnum);
     }
}

#ifdef GCWINNT
/*
Applies one item record from the database update file to the item that
is already in the game.  apply_update_record() calls it for
an UPD_ITEM record whose item number get_item_data() could find:
newrec is the record carried by the update file, oldrec the game's own
copy of that item in the item cache.

The item is compared field by field with the update.  Only when
something differs are the update's values copied over the game's copy,
and the copy is then flagged dirty so that the cache writes it back to
WCCITEMS.  The fields that are compared and copied are the item's
definition: name, description lines, abilities, class and race limits,
damage, armour, prices, messages and so on.  Left alone are the item
number (the record key), the number of copies of a limited item now in
play (active, which belongs to the running game), the two spans that
nothing in the module uses (spareblk1, spareblk2) and the dirty flag
(which is only ever set here, never compared).

During the automatic update at startup (upddbopen set) nothing is shown;
from the sysop menu every record gives the sysop's screen one spinner
step (prf_wait_cycle() and tell_user()), whether or not the item
changed.  The step is written in both branches, as the compiled code
shows (it tests upddbopen twice, seg21:236F and 2378).
*/
#else
/*
Applies one item record from the database update file to the item that
is already in the game.  apply_update_record() calls it for
an UPD_ITEM record whose item number get_item_data() could find:
newrec is the record carried by the update file, oldrec the game's own
copy of that item in the item cache.

The item is compared field by field with the update.  Only when
something differs are the update's values copied over the game's copy,
and the copy is then flagged dirty so that the cache writes it back to
WCCITEMS.  The fields that are compared and copied are the item's
definition: name, description lines, abilities, class and race limits,
damage, armour, prices, messages and so on.  Left alone are the item
number (the record key), the number of copies of a limited item now in
play (active, which belongs to the running game), the two spans that
nothing in the module uses (unk_0x008, unk_0x3bf) and the dirty flag
(which is only ever set here, never compared).

During the automatic update at startup (upddbopen set) nothing is shown;
from the sysop menu every record gives the sysop's screen one spinner
step (prf_wait_cycle() and tell_user()), whether or not the item
changed.  The step is written in both branches, as the compiled code
shows (it tests upddbopen twice, seg21:236F and 2378).
*/
#endif
STATIC void
apply_item_update(                 /* update an existing item              */
struct item *newrec,               /*   item record from the update file   */
struct item *oldrec)               /*   the game's copy of that item       */
{
     int i;                        /* array index                          */
     char changed=0;               /* 1 = a difference has been found      */

     if (newrec != NULL && oldrec != NULL) {
          /* first the arrays: abilities and their values, the classes */
          /* allowed, the races allowed and the spells negated; each */
          /* loop stops as soon as one difference has been found */
          for (i=0 ; i < NITEMABILS && !changed ; i++) {
               if (oldrec->abilities[i] != newrec->abilities[i]
                || oldrec->abilvals[i] != newrec->abilvals[i]) {
                    changed=1;
               }
          }
          for (i=0 ; i < NITEMLIST && !changed ; i++) {
               if (oldrec->classes[i] != newrec->classes[i]) {
                    changed=1;
               }
          }
          for (i=0 ; i < NITEMLIST && !changed ; i++) {
               if (oldrec->races[i] != newrec->races[i]) {
                    changed=1;
               }
          }
          for (i=0 ; i < NITEMLIST && !changed ; i++) {
               if (oldrec->negates[i] != newrec->negates[i]) {
                    changed=1;
               }
          }
          /* then the texts and every single field, in the order the */
          /* original tests them; the first difference ends the test */
#ifdef GCWINNT
          if (changed
           || strcmp(oldrec->name,newrec->name) != 0
           || strcmp(oldrec->desc[0],newrec->desc[0]) != 0
           || strcmp(oldrec->desc[1],newrec->desc[1]) != 0
           || strcmp(oldrec->desc[2],newrec->desc[2]) != 0
           || strcmp(oldrec->desc[3],newrec->desc[3]) != 0
           || strcmp(oldrec->desc[4],newrec->desc[4]) != 0
           || strcmp(oldrec->desc[5],newrec->desc[5]) != 0
           || strcmp(oldrec->hiddesc[0],newrec->hiddesc[0]) != 0
           || strcmp(oldrec->hiddesc[1],newrec->hiddesc[1]) != 0
           || strcmp(oldrec->hiddesc[2],newrec->hiddesc[2]) != 0
           || oldrec->level != newrec->level
           || oldrec->limit != newrec->limit
           || oldrec->weight != newrec->weight
           || oldrec->type != newrec->type
           || oldrec->charges != newrec->charges
           || oldrec->energy != newrec->energy
           || oldrec->cost != newrec->cost
           || oldrec->currency != newrec->currency
           || oldrec->retain != newrec->retain
           || oldrec->robable != newrec->robable
           || oldrec->destroy != newrec->destroy
           || oldrec->spareattr1 != newrec->spareattr1
           || oldrec->spareattr2 != newrec->spareattr2
           || oldrec->spareattr3 != newrec->spareattr3
           || oldrec->mindmg != newrec->mindmg
           || oldrec->maxdmg != newrec->maxdmg
           || oldrec->ac != newrec->ac
           || oldrec->wpntype != newrec->wpntype
           || oldrec->armtype != newrec->armtype
           || oldrec->worn != newrec->worn
           || oldrec->accuracy != newrec->accuracy
           || oldrec->dr != newrec->dr
           || oldrec->gettable != newrec->gettable
           || oldrec->strreq != newrec->strreq
           || oldrec->sparelong1 != newrec->sparelong1
           || oldrec->sparelong2 != newrec->sparelong2
           || oldrec->spareattr4 != newrec->spareattr4
           || oldrec->cash[0] != newrec->cash[0]
           || oldrec->cash[1] != newrec->cash[1]
           || oldrec->cash[2] != newrec->cash[2]
           || oldrec->cash[3] != newrec->cash[3]
           || oldrec->cash[4] != newrec->cash[4]
           || oldrec->spareattr5 != newrec->spareattr5
           || oldrec->speed != newrec->speed
           || oldrec->hitmsg != newrec->hitmsg
           || oldrec->missmsg != newrec->missmsg
           || oldrec->textnum != newrec->textnum
           || oldrec->sparemsg1 != newrec->sparemsg1
           || oldrec->sparemsg2 != newrec->sparemsg2
           || oldrec->sparemsg3 != newrec->sparemsg3
           || oldrec->nodrop != newrec->nodrop
           || oldrec->destroymsg != newrec->destroymsg) {
#else
          if (changed
           || strcmp(oldrec->name,newrec->name) != 0
           || strcmp(oldrec->desc[0],newrec->desc[0]) != 0
           || strcmp(oldrec->desc[1],newrec->desc[1]) != 0
           || strcmp(oldrec->desc[2],newrec->desc[2]) != 0
           || strcmp(oldrec->desc[3],newrec->desc[3]) != 0
           || strcmp(oldrec->desc[4],newrec->desc[4]) != 0
           || strcmp(oldrec->desc[5],newrec->desc[5]) != 0
           || strcmp(oldrec->hiddesc[0],newrec->hiddesc[0]) != 0
           || strcmp(oldrec->hiddesc[1],newrec->hiddesc[1]) != 0
           || strcmp(oldrec->hiddesc[2],newrec->hiddesc[2]) != 0
           || oldrec->level != newrec->level
           || oldrec->limit != newrec->limit
           || oldrec->weight != newrec->weight
           || oldrec->type != newrec->type
           || oldrec->charges != newrec->charges
           || oldrec->energy != newrec->energy
           || oldrec->cost != newrec->cost
           || oldrec->currency != newrec->currency
           || oldrec->retain != newrec->retain
           || oldrec->robable != newrec->robable
           || oldrec->destroy != newrec->destroy
           || oldrec->unk_0x338 != newrec->unk_0x338
           || oldrec->unk_0x33a != newrec->unk_0x33a
           || oldrec->unk_0x33c != newrec->unk_0x33c
           || oldrec->mindmg != newrec->mindmg
           || oldrec->maxdmg != newrec->maxdmg
           || oldrec->ac != newrec->ac
           || oldrec->wpntype != newrec->wpntype
           || oldrec->armtype != newrec->armtype
           || oldrec->worn != newrec->worn
           || oldrec->accuracy != newrec->accuracy
           || oldrec->dr != newrec->dr
           || oldrec->gettable != newrec->gettable
           || oldrec->strreq != newrec->strreq
           || oldrec->unk_0x3a1 != newrec->unk_0x3a1
           || oldrec->unk_0x3a5 != newrec->unk_0x3a5
           || oldrec->unk_0x3a9 != newrec->unk_0x3a9
           || oldrec->cash[0] != newrec->cash[0]
           || oldrec->cash[1] != newrec->cash[1]
           || oldrec->cash[2] != newrec->cash[2]
           || oldrec->cash[3] != newrec->cash[3]
           || oldrec->cash[4] != newrec->cash[4]
           || oldrec->unk_0x3d7 != newrec->unk_0x3d7
           || oldrec->speed != newrec->speed
           || oldrec->hitmsg != newrec->hitmsg
           || oldrec->missmsg != newrec->missmsg
           || oldrec->textnum != newrec->textnum
           || oldrec->unk_0x414 != newrec->unk_0x414
           || oldrec->unk_0x418 != newrec->unk_0x418
           || oldrec->unk_0x41c != newrec->unk_0x41c
           || oldrec->nodrop != newrec->nodrop
           || oldrec->destroymsg != newrec->destroymsg) {
#endif
               /* the item differs: take the update's arrays */
               for (i=0 ; i < NITEMABILS ; i++) {
                    oldrec->abilities[i]=newrec->abilities[i];
                    oldrec->abilvals[i]=newrec->abilvals[i];
               }
               for (i=0 ; i < NITEMLIST ; i++) {
                    oldrec->classes[i]=newrec->classes[i];
               }
               for (i=0 ; i < NITEMLIST ; i++) {
                    oldrec->races[i]=newrec->races[i];
               }
               for (i=0 ; i < NITEMLIST ; i++) {
                    oldrec->negates[i]=newrec->negates[i];
               }
               /* the name, the six description lines and the three */
               /* hidden ones (shown to players with enough detection) */
               strcpy(oldrec->name,newrec->name);
               strcpy(oldrec->desc[0],newrec->desc[0]);
               strcpy(oldrec->desc[1],newrec->desc[1]);
               strcpy(oldrec->desc[2],newrec->desc[2]);
               strcpy(oldrec->desc[3],newrec->desc[3]);
               strcpy(oldrec->desc[4],newrec->desc[4]);
               strcpy(oldrec->desc[5],newrec->desc[5]);
               strcpy(oldrec->hiddesc[0],newrec->hiddesc[0]);
               strcpy(oldrec->hiddesc[1],newrec->hiddesc[1]);
               strcpy(oldrec->hiddesc[2],newrec->hiddesc[2]);
               /* the remaining fields, one by one (active, the copies */
               /* now in play, is deliberately kept) */
               oldrec->level=newrec->level;
               oldrec->limit=newrec->limit;
               oldrec->weight=newrec->weight;
               oldrec->type=newrec->type;
               oldrec->charges=newrec->charges;
               oldrec->energy=newrec->energy;
               oldrec->cost=newrec->cost;
               oldrec->currency=newrec->currency;
               oldrec->retain=newrec->retain;
               oldrec->robable=newrec->robable;
               oldrec->destroy=newrec->destroy;
#ifdef GCWINNT
               oldrec->spareattr1=newrec->spareattr1;
               oldrec->spareattr2=newrec->spareattr2;
               oldrec->spareattr3=newrec->spareattr3;
#else
               oldrec->unk_0x338=newrec->unk_0x338;
               oldrec->unk_0x33a=newrec->unk_0x33a;
               oldrec->unk_0x33c=newrec->unk_0x33c;
#endif
               oldrec->mindmg=newrec->mindmg;
               oldrec->maxdmg=newrec->maxdmg;
               oldrec->ac=newrec->ac;
               oldrec->wpntype=newrec->wpntype;
               oldrec->armtype=newrec->armtype;
               oldrec->worn=newrec->worn;
               oldrec->accuracy=newrec->accuracy;
               oldrec->dr=newrec->dr;
               oldrec->gettable=newrec->gettable;
               oldrec->strreq=newrec->strreq;
#ifdef GCWINNT
               oldrec->sparelong1=newrec->sparelong1;
               oldrec->sparelong2=newrec->sparelong2;
               oldrec->spareattr4=newrec->spareattr4;
#else
               oldrec->unk_0x3a1=newrec->unk_0x3a1;
               oldrec->unk_0x3a5=newrec->unk_0x3a5;
               oldrec->unk_0x3a9=newrec->unk_0x3a9;
#endif
               oldrec->cash[0]=newrec->cash[0];
               oldrec->cash[1]=newrec->cash[1];
               oldrec->cash[2]=newrec->cash[2];
               oldrec->cash[3]=newrec->cash[3];
               oldrec->cash[4]=newrec->cash[4];
#ifdef GCWINNT
               oldrec->spareattr5=newrec->spareattr5;
#else
               oldrec->unk_0x3d7=newrec->unk_0x3d7;
#endif
               oldrec->speed=newrec->speed;
               oldrec->hitmsg=newrec->hitmsg;
               oldrec->missmsg=newrec->missmsg;
               oldrec->textnum=newrec->textnum;
               oldrec->destroymsg=newrec->destroymsg;
#ifdef GCWINNT
               oldrec->sparemsg1=newrec->sparemsg1;
               oldrec->sparemsg2=newrec->sparemsg2;
               oldrec->sparemsg3=newrec->sparemsg3;
#else
               oldrec->unk_0x414=newrec->unk_0x414;
               oldrec->unk_0x418=newrec->unk_0x418;
               oldrec->unk_0x41c=newrec->unk_0x41c;
#endif
               oldrec->nodrop=newrec->nodrop;
               /* have the item cache write the record back to WCCITEMS */
               oldrec->dirty=1;
               /* sysop-menu update: one spinner step (the automatic */
               /* update at startup is silent) */
               if (!upddbopen) {
                    prf_wait_cycle();
                    tell_user(usrnum);
               }
          }
          else if (!upddbopen) {
               /* unchanged: still one spinner step (sysop-menu update) */
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Applies one spell record from the database update file to the spell that
is already in the game.  apply_update_record() calls it for
an UPD_SPELL record whose spell exists: newrec is the update's record,
oldrec the game's copy in the spell cache.  Unlike the item update this
one compares and copies the whole record at once, so every byte of the
spell is replaced when anything differs; the copy is then flagged
modified so that the cache saves it to WCCSPELS.  Shows one spinner
step unless the automatic startup update is running (upddbopen),
written in both branches as in apply_item_update().
*/
STATIC void
apply_spell_update(                /* update an existing spell             */
struct spell *newrec,              /*   spell record from the update file  */
struct spell *oldrec)              /*   the game's copy of that spell      */
{
     if (newrec != NULL && oldrec != NULL) {
          /* replace the whole spell only when some byte differs */
          if (memcmp(newrec,oldrec,sizeof(struct spell)) != 0) {
               memcpy(oldrec,newrec,sizeof(struct spell));
               oldrec->modified=1; /* have the cache save it               */
               /* sysop-menu update: show one step of the wait spinner */
               if (!upddbopen) {
                    prf_wait_cycle();
                    tell_user(usrnum);
               }
          }
          else if (!upddbopen) {
               /* unchanged: still one spinner step (sysop-menu update) */
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Applies one known-monster record from the update file to the monster
that already exists in the game.  apply_update_record() reads the old
monster with get_known_monster_data(), which returns its slot in the
known-monster cache, and passes it here as oldrec; newrec points into the
update record.

The function first compares every field that the update may change.
Only when at least one differs is the new data copied over the old record
and the cache slot marked dirty, so that the cache writes it back to
WCCKNMSR later *(inferred from the flag's use elsewhere)*.  A few fields
are deliberately left alone: the record number (the key), the number of
this monster alive right now (curalive) and the date and time it was last
killed (killdate, killtime), because those belong to the running game,
not to the monster's design.

Either way, when the update was started from the sysop menu (upddbopen is
0) the wait spinner is advanced and shown to the sysop, one step per
record.
*/
STATIC void
apply_monster_update(              /* update an existing known monster     */
struct monster *newrec,            /*   monster from the update file       */
struct monster *oldrec)            /*   cached monster to bring up to date */
{
     int i;                        /* array slot                           */
     char changed;                 /* 1 = an array differs                 */

     changed=0;
     if (newrec != NULL) {
          if (oldrec != NULL) {
               /* the ten abilities and their values */
               for (i=0 ; i < NRECABILS ; i++) {
                    if (newrec->abilities[i] != oldrec->abilities[i]
                     || newrec->abilvals[i] != oldrec->abilvals[i]) {
                         changed=1;
                    }
               }
               /* the items it may carry: number, uses, % chance */
               for (i=0 ; i < NMONITEMS ; i++) {
                    if (oldrec->items[i] != newrec->items[i]
                     || oldrec->itemuses[i] != newrec->itemuses[i]
                     || oldrec->itempcts[i] != newrec->itempcts[i]) {
                         changed=1;
                    }
               }
               /* the five attack slots: type, accuracy, chance, damage */
               /* range, the hit/dodge/miss messages, the spell cast on */
               /* a hit and the energy each attack costs */
               for (i=0 ; i < NMONATTACKS ; i++) {
                    if (newrec->atktypes[i] != oldrec->atktypes[i]
                     || newrec->atkaccs[i] != oldrec->atkaccs[i]
                     || newrec->atkpcts[i] != oldrec->atkpcts[i]
                     || newrec->atkmins[i] != oldrec->atkmins[i]
                     || newrec->atkmaxs[i] != oldrec->atkmaxs[i]
                     || newrec->hitmsgs[i] != oldrec->hitmsgs[i]
                     || newrec->defmsgs[i] != oldrec->defmsgs[i]
                     || newrec->missmsgs[i] != oldrec->missmsgs[i]
                     || newrec->hitspells[i] != oldrec->hitspells[i]
                     || newrec->atkenergies[i] != oldrec->atkenergies[i]) {
                         changed=1;
                    }
               }
               /* the five spells it casts between combat rounds */
               for (i=0 ; i < NMONSPELLS ; i++) {
                    if (newrec->spells[i] != oldrec->spells[i]
                     || newrec->spellpcts[i] != oldrec->spellpcts[i]
                     || newrec->spelllvls[i] != oldrec->spelllvls[i]) {
                         changed=1;
                    }
               }
               /*
               Copy the new design over the old record if anything in the
               arrays above differed, or if any of the texts or single
               fields below differ.  The comparison stops at the first
               difference.
               */
#ifdef GCWINNT
               if (changed
                || strcmp(newrec->name,oldrec->name) != 0
                || strcmp(newrec->desc[0],oldrec->desc[0]) != 0
                || strcmp(newrec->desc[1],oldrec->desc[1]) != 0
                || strcmp(newrec->desc[2],oldrec->desc[2]) != 0
                || strcmp(newrec->desc[3],oldrec->desc[3]) != 0
                || newrec->montype != oldrec->montype
                || newrec->level != oldrec->level
                || newrec->genindex != oldrec->genindex
                || newrec->wornitem != oldrec->wornitem
                || newrec->weapon != oldrec->weapon
                || newrec->dr != oldrec->dr
                || newrec->ac != oldrec->ac
                || newrec->group != oldrec->group
                || newrec->followpct != oldrec->followpct
                || newrec->magicres != oldrec->magicres
                || newrec->bsdefense != oldrec->bsdefense
                || newrec->exp != oldrec->exp
                || newrec->maxhp != oldrec->maxhp
                || newrec->energy != oldrec->energy
                || newrec->hpregen != oldrec->hpregen
                || newrec->maxalive != oldrec->maxalive
                || newrec->grouprole != oldrec->grouprole
                || newrec->maxfollow != oldrec->maxfollow
                || newrec->undead != oldrec->undead
                || newrec->alignment != oldrec->alignment
                || newrec->sparekind != oldrec->sparekind
                || newrec->regenhrs != oldrec->regenhrs
                || newrec->arrivemsg != oldrec->arrivemsg
                || newrec->deathmsg != oldrec->deathmsg
                || newrec->cash[0] != oldrec->cash[0]
                || newrec->cash[1] != oldrec->cash[1]
                || newrec->cash[2] != oldrec->cash[2]
                || newrec->cash[3] != oldrec->cash[3]
                || newrec->cash[4] != oldrec->cash[4]
                || newrec->gender != oldrec->gender
                || newrec->talktext != oldrec->talktext
                || newrec->charmlvl != oldrec->charmlvl
                || newrec->namelist != oldrec->namelist
                || newrec->charmres != oldrec->charmres
                || newrec->spareattr != oldrec->spareattr
                || newrec->deathspell != oldrec->deathspell
                || newrec->spareeff1 != oldrec->spareeff1
                || newrec->spareeff2 != oldrec->spareeff2
                || newrec->spareeff3 != oldrec->spareeff3
                || newrec->spareeff4 != oldrec->spareeff4
                || newrec->createspell != oldrec->createspell
                || newrec->randtext != oldrec->randtext) {
#else
               if (changed
                || strcmp(newrec->name,oldrec->name) != 0
                || strcmp(newrec->desc[0],oldrec->desc[0]) != 0
                || strcmp(newrec->desc[1],oldrec->desc[1]) != 0
                || strcmp(newrec->desc[2],oldrec->desc[2]) != 0
                || strcmp(newrec->desc[3],oldrec->desc[3]) != 0
                || newrec->montype != oldrec->montype
                || newrec->level != oldrec->level
                || newrec->genindex != oldrec->genindex
                || newrec->wornitem != oldrec->wornitem
                || newrec->weapon != oldrec->weapon
                || newrec->dr != oldrec->dr
                || newrec->ac != oldrec->ac
                || newrec->group != oldrec->group
                || newrec->followpct != oldrec->followpct
                || newrec->magicres != oldrec->magicres
                || newrec->bsdefense != oldrec->bsdefense
                || newrec->exp != oldrec->exp
                || newrec->maxhp != oldrec->maxhp
                || newrec->energy != oldrec->energy
                || newrec->hpregen != oldrec->hpregen
                || newrec->maxalive != oldrec->maxalive
                || newrec->grouprole != oldrec->grouprole
                || newrec->maxfollow != oldrec->maxfollow
                || newrec->undead != oldrec->undead
                || newrec->alignment != oldrec->alignment
                || newrec->unk_0x0AB != oldrec->unk_0x0AB
                || newrec->regenhrs != oldrec->regenhrs
                || newrec->arrivemsg != oldrec->arrivemsg
                || newrec->deathmsg != oldrec->deathmsg
                || newrec->cash[0] != oldrec->cash[0]
                || newrec->cash[1] != oldrec->cash[1]
                || newrec->cash[2] != oldrec->cash[2]
                || newrec->cash[3] != oldrec->cash[3]
                || newrec->cash[4] != oldrec->cash[4]
                || newrec->gender != oldrec->gender
                || newrec->talktext != oldrec->talktext
                || newrec->charmlvl != oldrec->charmlvl
                || newrec->namelist != oldrec->namelist
                || newrec->charmres != oldrec->charmres
                || newrec->unk_0x192 != oldrec->unk_0x192
                || newrec->deathspell != oldrec->deathspell
                || newrec->unk_0x19F != oldrec->unk_0x19F
                || newrec->unk_0x1A1 != oldrec->unk_0x1A1
                || newrec->unk_0x1A3 != oldrec->unk_0x1A3
                || newrec->unk_0x1A4 != oldrec->unk_0x1A4
                || newrec->createspell != oldrec->createspell
                || newrec->randtext != oldrec->randtext) {
#endif
                    /* name and the four description lines */
                    strcpy(oldrec->name,newrec->name);
                    strcpy(oldrec->desc[0],newrec->desc[0]);
                    strcpy(oldrec->desc[1],newrec->desc[1]);
                    strcpy(oldrec->desc[2],newrec->desc[2]);
                    strcpy(oldrec->desc[3],newrec->desc[3]);
                    /* generation, level and combat statistics */
                    oldrec->montype=newrec->montype;
                    oldrec->level=newrec->level;
                    oldrec->genindex=newrec->genindex;
                    oldrec->wornitem=newrec->wornitem;
                    oldrec->weapon=newrec->weapon;
                    oldrec->dr=newrec->dr;
                    oldrec->ac=newrec->ac;
                    oldrec->group=newrec->group;
                    oldrec->followpct=newrec->followpct;
                    oldrec->magicres=newrec->magicres;
                    oldrec->bsdefense=newrec->bsdefense;
                    oldrec->exp=newrec->exp;
                    oldrec->maxhp=newrec->maxhp;
                    oldrec->energy=newrec->energy;
                    oldrec->hpregen=newrec->hpregen;
                    /* how many may live at once and how groups form; */
                    /* curalive (how many are alive now) is kept */
                    oldrec->maxalive=newrec->maxalive;
                    oldrec->grouprole=newrec->grouprole;
                    oldrec->maxfollow=newrec->maxfollow;
                    oldrec->undead=newrec->undead;
                    oldrec->alignment=newrec->alignment;
#ifdef GCWINNT
                    oldrec->sparekind=newrec->sparekind;
#else
                    oldrec->unk_0x0AB=newrec->unk_0x0AB;
#endif
                    /* regeneration time; the last-killed date and time */
                    /* are kept */
                    oldrec->regenhrs=newrec->regenhrs;
                    /* arrival and death messages */
                    oldrec->arrivemsg=newrec->arrivemsg;
                    oldrec->deathmsg=newrec->deathmsg;
                    /* most coins of each kind it may carry */
                    oldrec->cash[0]=newrec->cash[0];
                    oldrec->cash[1]=newrec->cash[1];
                    oldrec->cash[2]=newrec->cash[2];
                    oldrec->cash[3]=newrec->cash[3];
                    oldrec->cash[4]=newrec->cash[4];
                    /* gender, texts, charm settings and spells */
                    oldrec->gender=newrec->gender;
                    oldrec->talktext=newrec->talktext;
                    oldrec->charmlvl=newrec->charmlvl;
                    oldrec->namelist=newrec->namelist;
                    oldrec->randtext=newrec->randtext;
                    oldrec->charmres=newrec->charmres;
#ifdef GCWINNT
                    oldrec->spareattr=newrec->spareattr;
#else
                    oldrec->unk_0x192=newrec->unk_0x192;
#endif
                    oldrec->deathspell=newrec->deathspell;
#ifdef GCWINNT
                    oldrec->spareeff1=newrec->spareeff1;
                    oldrec->spareeff2=newrec->spareeff2;
                    oldrec->spareeff3=newrec->spareeff3;
                    oldrec->spareeff4=newrec->spareeff4;
#else
                    oldrec->unk_0x19F=newrec->unk_0x19F;
                    oldrec->unk_0x1A1=newrec->unk_0x1A1;
                    oldrec->unk_0x1A3=newrec->unk_0x1A3;
                    oldrec->unk_0x1A4=newrec->unk_0x1A4;
#endif
                    oldrec->createspell=newrec->createspell;
                    /* abilities */
                    for (i=0 ; i < NRECABILS ; i++) {
                         oldrec->abilities[i]=newrec->abilities[i];
                         oldrec->abilvals[i]=newrec->abilvals[i];
                    }
                    /* items carried */
                    for (i=0 ; i < NMONITEMS ; i++) {
                         oldrec->items[i]=newrec->items[i];
                         oldrec->itemuses[i]=newrec->itemuses[i];
                         oldrec->itempcts[i]=newrec->itempcts[i];
                    }
                    /* attack slots */
                    for (i=0 ; i < NMONATTACKS ; i++) {
                         oldrec->atktypes[i]=newrec->atktypes[i];
                         oldrec->atkaccs[i]=newrec->atkaccs[i];
                         oldrec->atkpcts[i]=newrec->atkpcts[i];
                         oldrec->atkmins[i]=newrec->atkmins[i];
                         oldrec->atkmaxs[i]=newrec->atkmaxs[i];
                         oldrec->hitmsgs[i]=newrec->hitmsgs[i];
                         oldrec->defmsgs[i]=newrec->defmsgs[i];
                         oldrec->missmsgs[i]=newrec->missmsgs[i];
                         oldrec->atkenergies[i]=newrec->atkenergies[i];
                         oldrec->hitspells[i]=newrec->hitspells[i];
                    }
                    /* spells between combat rounds */
                    for (i=0 ; i < NMONSPELLS ; i++) {
                         oldrec->spells[i]=newrec->spells[i];
                         oldrec->spellpcts[i]=newrec->spellpcts[i];
                         oldrec->spelllvls[i]=newrec->spelllvls[i];
                    }
                    /* the cache slot must be written back to WCCKNMSR */
                    oldrec->dirty=1;
                    /* sysop-menu update: show one step of the wait spinner */
                    if (upddbopen == 0) {
                         prf_wait_cycle();
                         tell_user(usrnum);
                    }
               }
               else if (upddbopen == 0) {
                    /* unchanged: still one spinner step (sysop-menu update) */
                    prf_wait_cycle();
                    tell_user(usrnum);
               }
          }
     }
}

/*
Applies one game-message record (WCCMSG: the three texts shown to the
actor, the target and the room) from the update file to the message that
already exists.  oldrec is the message's slot in the message cache
(get_message_data() in apply_update_record()).  When any of the three
texts differs, all three are copied and the slot is marked modified so
that the cache writes it back.  The wait spinner is advanced the same
way as in apply_monster_update().
*/
STATIC void
apply_message_update(              /* update an existing game message      */
struct mudmsg *newrec,             /*   message from the update file       */
struct mudmsg *oldrec)             /*   cached message to bring up to date */
{
     if (newrec != NULL) {
          if (oldrec != NULL) {
               /* copy the texts only when one of them changed */
               if (strcmp(newrec->msgs[0],oldrec->msgs[0]) != 0
                || strcmp(newrec->msgs[1],oldrec->msgs[1]) != 0
                || strcmp(newrec->msgs[2],oldrec->msgs[2]) != 0) {
                    strcpy(oldrec->msgs[0],newrec->msgs[0]);
                    strcpy(oldrec->msgs[1],newrec->msgs[1]);
                    strcpy(oldrec->msgs[2],newrec->msgs[2]);
                    /* the cache slot must be written back to WCCMSG */
                    oldrec->modified=1;
                    /* sysop-menu update: show one step of the wait spinner */
                    if (upddbopen == 0) {
                         prf_wait_cycle();
                         tell_user(usrnum);
                    }
               }
               else if (upddbopen == 0) {
                    /* unchanged: still one spinner step (sysop-menu update) */
                    prf_wait_cycle();
                    tell_user(usrnum);
               }
          }
     }
}

#ifdef GCWINNT
/*
Applies one social-action record (WCCACTS) from the update file.  The
caller has just read the existing action with the same verb into oldrec,
so WCCACTS is positioned on it, and the new record simply replaces it
(dfaUpdateDup() updates the current record; it returns 0 instead of stopping
the BBS on a duplicate key, and the result is ignored here).  An existing
action whose targets field carries the AT_KEEP flag is protected from
the update: it is left as it is, and no spinner step is shown for it.
*/
#else
/*
Applies one social-action record (WCCACTS) from the update file.  The
caller has just read the existing action with the same verb into oldrec,
so WCCACTS is positioned on it, and the new record simply replaces it
(dupdbtv() updates the current record; it returns 0 instead of stopping
the BBS on a duplicate key, and the result is ignored here).  An existing
action whose targets field carries the AT_KEEP flag is protected from
the update: it is left as it is, and no spinner step is shown for it.
*/
#endif
STATIC void
apply_action_update(               /* replace an existing social action    */
struct action *newrec,             /*   action from the update file        */
struct action *oldrec)             /*   the action now in WCCACTS          */
{
     if (newrec != NULL && oldrec != NULL
      && !(oldrec->targets&AT_KEEP)) {
          /* overwrite the current WCCACTS record with the new one */
#ifdef GCWINNT
          dfaSetBlk(actbb);
          dfaUpdateDup(newrec);
          dfaRstBlk();
#else
          setbtv(actbb);
          dupdbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

#ifdef GCWINNT
/*
Applies one text-block record (WCCTEXT) from the update file.  The caller
has just read the existing block with the same number and part into
oldrec, so WCCTEXT is positioned on it.  When the two buffers differ
anywhere (the whole 2022-byte buffer is compared, including whatever
follows the end of the text), the new record replaces the current one.
The spinner step is shown for an unchanged block, and for a changed one
only when dfaUpdateDup() reports success (1; 0 means a duplicate key).

Note: the Developer's Guide says dfaUpdateDup() is not meant for files with
variable-length records such as WCCTEXT (dfaUpdateV() is), so how many bytes
this update writes depends on the GSBL library; that is not settled here
(open question).
*/
#else
/*
Applies one text-block record (WCCTEXT) from the update file.  The caller
has just read the existing block with the same number and part into
oldrec, so WCCTEXT is positioned on it.  When the two buffers differ
anywhere (the whole 2022-byte buffer is compared, including whatever
follows the end of the text), the new record replaces the current one.
The spinner step is shown for an unchanged block, and for a changed one
only when dupdbtv() reports success (1; 0 means a duplicate key).

Note: the Developer's Guide says dupdbtv() is not meant for files with
variable-length records such as WCCTEXT (upvbtv() is), so how many bytes
this update writes depends on the GSBL library; that is not settled here
(open question).
*/
#endif
STATIC void
apply_text_update(                 /* replace an existing text block       */
struct textblk *newrec,            /*   text block from the update file    */
struct textblk *oldrec)            /*   the block now in WCCTEXT           */
{
     if (newrec != NULL) {
          if (oldrec != NULL) {
               if (memcmp(newrec,oldrec,sizeof(struct textblk)) != 0) {
                    /* overwrite the current WCCTEXT record */
#ifdef GCWINNT
                    dfaSetBlk(textbb);
                    if (dfaUpdateDup(newrec) && upddbopen == 0) {
#else
                    setbtv(textbb);
                    if (dupdbtv(newrec) && upddbopen == 0) {
#endif
                         /* sysop-menu update: one spinner step */
                         prf_wait_cycle();
                         tell_user(usrnum);
                    }
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
               }
               else if (upddbopen == 0) {
                    /* unchanged: still one spinner step (sysop-menu update) */
                    prf_wait_cycle();
                    tell_user(usrnum);
               }
          }
     }
}

#ifdef GCWINNT
/*
The add_xxx_from_update() functions below insert an update record that
has no counterpart in the game's database yet: apply_update_record()
calls them when the record's number (or name) was not found.  Each one
inserts the record into its Btrieve file with dfaInsertDup(), which returns
0 instead of stopping the BBS when the key already exists (the result is
ignored), and then advances the wait spinner when the update was started
from the sysop menu.
*/
#else
/*
The add_xxx_from_update() functions below insert an update record that
has no counterpart in the game's database yet: apply_update_record()
calls them when the record's number (or name) was not found.  Each one
inserts the record into its Btrieve file with dinsbtv(), which returns
0 instead of stopping the BBS when the key already exists (the result is
ignored), and then advances the wait spinner when the update was started
from the sysop menu.
*/
#endif
STATIC void
add_race_from_update(              /* insert a new race                    */
struct race *newrec)               /*   race from the update file          */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(racebb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(racebb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new class (WCCCLASS) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_class_from_update(             /* insert a new class                   */
struct class *newrec)              /*   class from the update file         */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(classbb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(classbb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new room (WCCMP001) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_room_from_update(              /* insert a new room                    */
struct room *newrec)               /*   room from the update file          */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(roombb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(roombb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new shop (WCCSHOPS) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_shop_from_update(              /* insert a new shop                    */
struct shop *newrec)               /*   shop from the update file          */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(shopbb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(shopbb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new item (WCCITEMS) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_item_from_update(              /* insert a new item                    */
struct item *newrec)               /*   item from the update file          */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(itembb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(itembb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new spell (WCCSPELS) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_spell_from_update(             /* insert a new spell                   */
struct spell *newrec)              /*   spell from the update file         */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(spellbb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(spellbb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new known monster (WCCKNMSR) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_monster_from_update(           /* insert a new known monster           */
struct monster *newrec)            /*   monster from the update file       */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(knmonbb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(knmonbb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new game message (WCCMSG) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_message_from_update(           /* insert a new game message            */
struct mudmsg *newrec)             /*   message from the update file       */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(msgbb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(msgbb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

#ifdef GCWINNT
/*
Inserts a new text block (WCCTEXT) from the update file.  WCCTEXT has
variable-length records, so only the used part is written: the 22-byte
header (part, key bytes, number, link) plus the text and its closing
NUL, which is strlen(text)+23 bytes (dfaInsertV() inserts a record of the
given length).
*/
#else
/*
Inserts a new text block (WCCTEXT) from the update file.  WCCTEXT has
variable-length records, so only the used part is written: the 22-byte
header (part, key bytes, number, link) plus the text and its closing
NUL, which is strlen(text)+23 bytes (invbtv() inserts a record of the
given length).
*/
#endif
STATIC void
add_text_from_update(              /* insert a new text block              */
struct textblk *newrec)            /*   text block from the update file    */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(textbb);
          dfaInsertV(newrec,strlen(newrec->text)+TEXTOVERHEAD);
          dfaRstBlk();
#else
          setbtv(textbb);
          invbtv(newrec,strlen(newrec->text)+TEXTOVERHEAD);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Inserts a new social action (WCCACTS) from the update file, in the
same way as add_race_from_update() above.
*/
STATIC void
add_action_from_update(            /* insert a new social action           */
struct action *newrec)             /*   action from the update file        */
{
     if (newrec != NULL) {
#ifdef GCWINNT
          dfaSetBlk(actbb);
          dfaInsertDup(newrec);
          dfaRstBlk();
#else
          setbtv(actbb);
          dinsbtv(newrec);
          rstbtv();
#endif
          /* sysop-menu update: show one step of the wait spinner */
          if (upddbopen == 0) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
     }
}

/*
Applies one record of the database update file.  The record says what
kind of game record it carries (rec->type, one of the UPD_xxx codes) and
holds a complete image of that record in rec->data.

If the game already has a record with the same number (for a room: the
same room and map number; for a text block: the same number and part;
for an action: the same verb), the matching apply_..._update() function
copies the new values into it field by field.  Otherwise the matching
add_..._from_update() function inserts the record as a new one.  An
existing gang shop is never updated: the update only notes in the
activity log that it skipped it (presumably so that the gang's stock is
kept; inferred).

When the update was started from the sysop menu, those functions turn
the wait spinner and send it themselves; this function then calls
tell_user() once more after each record (the sysop's screen is simply
refreshed twice).  During the automatic update at startup (upddbopen
set) nothing is shown.  The text-block lookup buffer is allocated for
every call and freed at the end, whatever the record type.  Called once
per record by the two polling routines below.
*/
STATIC void
apply_update_record(               /* apply one update file record         */
struct updrec *rec)                /*   the record, NULL = none            */
{
     struct race *rac;             /* the game's copy of each kind of      */
     struct class *cls;            /*   record, NULL when it has none yet  */
     struct room *rm;
     struct shop *shp;
     struct item *itm;
     struct spell *spl;
     struct monster *kmon;
     struct mudmsg *msg;
     struct textblk *txt=allocate_text_block(); /* WCCTEXT lookup buffer   */
     struct action *act=(struct action *)recbuf; /* WCCACTS lookup buffer  */
#ifdef GCWINNT
     if (rec == NULL) {
          free_text_block(txt);
          return;
     }
     switch (rec->type) {
     case UPD_RACE:
          /* a race: replace the existing one or add it */
          rac=get_race_data(rec->data.race.number);
          if (rac != NULL) {
               apply_race_update(&rec->data.race,rac);
          }
          else {
               add_race_from_update(&rec->data.race);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);         /* send the screen again    */
          }
          break;
     case UPD_CLASS:
          /* a class */
          cls=get_class_data(rec->data.class.number);
          if (cls != NULL) {
               apply_class_update(&rec->data.class,cls);
          }
          else {
               add_class_from_update(&rec->data.class);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_ROOM:
          /* a room, found by its room and map number */
          rm=get_room_data(rec->data.room.roomnum,
                           rec->data.room.mapnum);
          if (rm != NULL) {
               apply_room_update(&rec->data.room,rm);
          }
          else {
               add_room_from_update(&rec->data.room);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_SHOP:
          /* a shop; an existing gang shop is left as it is */
          shp=get_shop_data(rec->data.shop.number);
          if (shp != NULL) {
               if (shp->type == SHOP_GANG) {
                    open_mmlog();
                    MMLog("AUTO UPDATE : skipping GANG SHOP.\r\n");
                    close_mmlog();
#else

     if (rec != NULL) {
          switch (rec->type) {
          case UPD_RACE:
               /* a race: replace the existing one or add it */
               rac=get_race_data(((struct race *)rec->data)->number);
               if (rac != NULL) {
                    apply_race_update((struct race *)rec->data,rac);
#endif
               }
               else {
#ifdef GCWINNT
                    apply_shop_update(&rec->data.shop,shp);
#else
                    add_race_from_update((struct race *)rec->data);
#endif
               }
#ifndef GCWINNT
               if (upddbopen == 0) {
                    tell_user(usrnum);         /* send the screen again    */
               }
               break;
          case UPD_CLASS:
               /* a class */
               cls=get_class_data(((struct class *)rec->data)->number);
               if (cls != NULL) {
                    apply_class_update((struct class *)rec->data,cls);
               }
               else {
                    add_class_from_update((struct class *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_ROOM:
               /* a room, found by its room and map number */
               rm=get_room_data(((struct room *)rec->data)->roomnum,
                                ((struct room *)rec->data)->mapnum);
               if (rm != NULL) {
                    apply_room_update((struct room *)rec->data,rm);
               }
               else {
                    add_room_from_update((struct room *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_SHOP:
               /* a shop; an existing gang shop is left as it is */
               shp=get_shop_data(((struct shop *)rec->data)->number);
               if (shp != NULL) {
                    if (shp->type == SHOP_GANG) {
                         open_mmlog();
                         mmlog("AUTO UPDATE : skipping GANG SHOP.\r\n");
                         close_mmlog();
                    }
                    else {
                         apply_shop_update((struct shop *)rec->data,shp);
                    }
               }
               else {
                    add_shop_from_update((struct shop *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_ITEM:
               /* an item */
               itm=get_item_data(((struct item *)rec->data)->number);
               if (itm != NULL) {
                    apply_item_update((struct item *)rec->data,itm);
               }
               else {
                    add_item_from_update((struct item *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_SPELL:
               /* a spell */
               spl=get_spell_data(((struct spell *)rec->data)->number);
               if (spl != NULL) {
                    apply_spell_update((struct spell *)rec->data,spl);
               }
               else {
                    add_spell_from_update((struct spell *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_KNMON:
               /* a known (master) monster */
               kmon=get_known_monster_data(
                    ((struct monster *)rec->data)->number);
               if (kmon != NULL) {
                    apply_monster_update((struct monster *)rec->data,kmon);
               }
               else {
                    add_monster_from_update((struct monster *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_MESSAGE:
               /* a game message */
               msg=get_message_data(((struct mudmsg *)rec->data)->number);
               if (msg != NULL) {
                    apply_message_update((struct mudmsg *)rec->data,msg);
               }
               else {
                    add_message_from_update((struct mudmsg *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_TEXT:
               /*
               A text block has no cache, so it is looked up in WCCTEXT
               directly: the first record at or after the block's number
               and part (key 0).  The block exists only if that record has
               exactly the same number and part.
               */
               setbtv(textbb);
               txt->number=((struct textblk *)rec->data)->number;
               txt->part=((struct textblk *)rec->data)->part;
               if (agebtv(txt,txt,0) != 0
                && txt->number == ((struct textblk *)rec->data)->number
                && ((struct textblk *)rec->data)->part == txt->part) {
                    rstbtv();
                    apply_text_update((struct textblk *)rec->data,txt);
               }
               else {
                    rstbtv();
                    add_text_from_update((struct textblk *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          case UPD_ACTION:
               /*
               A social action has no cache either.  It is looked up in
               WCCACTS by its verb (key 0), in the module's scratch record
               buffer: the first verb at or after the new one must be the
               same word (sameas() ignores case).
               */
               setbtv(actbb);
               setmem(act,sizeof(struct action),0);
               strcpy(act->name,((struct action *)rec->data)->name);
               if (agebtv(act,act,0) != 0
                && sameas(act->name,((struct action *)rec->data)->name)) {
                    rstbtv();
                    apply_action_update((struct action *)rec->data,act);
               }
               else {
                    rstbtv();
                    add_action_from_update((struct action *)rec->data);
               }
               if (upddbopen == 0) {
                    tell_user(usrnum);
               }
               break;
          default:
               /* an unknown record type is ignored */
               break;
#endif
          }
#ifdef GCWINNT
          else {
               add_shop_from_update(&rec->data.shop);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_ITEM:
          /* an item */
          itm=get_item_data(rec->data.item.number);
          if (itm != NULL) {
               apply_item_update(&rec->data.item,itm);
          }
          else {
               add_item_from_update(&rec->data.item);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_SPELL:
          /* a spell */
          spl=get_spell_data(rec->data.spell.number);
          if (spl != NULL) {
               apply_spell_update(&rec->data.spell,spl);
          }
          else {
               add_spell_from_update(&rec->data.spell);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_KNMON:
          /* a known (master) monster */
          kmon=get_known_monster_data(
               rec->data.monster.number);
          if (kmon != NULL) {
               apply_monster_update(&rec->data.monster,kmon);
          }
          else {
               add_monster_from_update(&rec->data.monster);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_MESSAGE:
          /* a game message */
          msg=get_message_data(rec->data.mudmsg.number);
          if (msg != NULL) {
               apply_message_update(&rec->data.mudmsg,msg);
          }
          else {
               add_message_from_update(&rec->data.mudmsg);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_TEXT:
          /*
          A text block has no cache, so it is looked up in WCCTEXT
          directly: the first record at or after the block's number
          and part (key 0).  The block exists only if that record has
          exactly the same number and part.
          */
          dfaSetBlk(textbb);
          txt->number=rec->data.textblk.number;
          txt->part=rec->data.textblk.part;
          if (dfaAcqGE(txt,txt,0) != 0
           && txt->number == rec->data.textblk.number
           && txt->part == rec->data.textblk.part) {
               dfaRstBlk();
               apply_text_update(&rec->data.textblk,txt);
          }
          else {
               dfaRstBlk();
               add_text_from_update(&rec->data.textblk);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     case UPD_ACTION:
          /*
          A social action has no cache either.  It is looked up in
          WCCACTS by its verb (key 0), in the module's scratch record
          buffer: the first verb at or after the new one must be the
          same word (sameas() ignores case).
          */
          dfaSetBlk(actbb);
          setmem(act,sizeof(struct action),0);
          strcpy(act->name,rec->data.action.name);
          if (dfaAcqGE(act,act,0) != 0
           && sameas(act->name,rec->data.action.name)) {
               dfaRstBlk();
               apply_action_update(&rec->data.action,act);
          }
          else {
               dfaRstBlk();
               add_action_from_update(&rec->data.action);
          }
          if (upddbopen == 0) {
               tell_user(usrnum);
          }
          break;
     default:
          /* an unknown record type is ignored */
          break;
#endif
     }
     /* release the text lookup buffer allocated at the top */
     free_text_block(txt);
}

/*
Polling routine of an update started from the sysop menu: begin_updating()
installs it on the sysop's channel with begin_polling(), so the kernel
calls it over and over while the sysop waits.  Each call applies the next
record of the update file, the first one whose sequence number is above
updseq, the last one applied.

When the file has no more records it is closed, the monster quick
references are rebuilt (now, and again 60 seconds later), the sysop sees
"Done" and gets the sysop menu prompt back, and polling stops.  If no
update file is open at all, the routine finishes the same way (without
the prompt) and then starts a quick reindex of the limited items.
*/
void EXPORT
update_polling_routine(void)       /* apply the next update record         */
{
     struct updrec *rec;           /* the update record just read          */

     /* developer status line: this polling routine is running */
     update_sysop_status(UST_UPDATE);
     if (updbb != NULL) {
#ifdef GCWINNT
          dfaSetBlk(updbb);
#else
          setbtv(updbb);
#endif
          /* the next record after the last one applied (key 0) */
#ifdef GCWINNT
          if (dfaAcqGT(NULL,&updseq,0)) {
#else
          if (agtbtv(NULL,&updseq,0)) {
#endif
               rec=(struct updrec *)updbb->data;
               updseq=rec->seqnum;
               apply_update_record(rec);
          }
          else {
               /* end of the file: close it */
#ifdef GCWINNT
               dfaRstBlk();
               dfaClose(updbb);
#else
               rstbtv();
               clsbtv(updbb);
#endif
               updbb=NULL;
               /* rebuild the quick references now and in 60 seconds */
               load_monster_quickreferences();
               rtkick(QREF_DELAY,load_monster_quickreferences);
               /* tell the sysop and give him the sysop menu again */
               prf("\bDone\r");
               stop_polling(usrnum);
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
               /* the next update starts from the first record */
               updseq=0L;
               /* database problem test (a stub that returns 0 in 1.11p) */
               check_database_problem();
               /* developer status line: finished, back to the kernel */
               update_sysop_status(UST_IDLE);
               return;
          }
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
     }
     else {
          /* no update file open: finish up and reindex the limited items */
          load_monster_quickreferences();
          rtkick(QREF_DELAY,load_monster_quickreferences);
          prf("\bDone Updating\r");
          stop_polling(usrnum);
          updseq=0L;
          /* database problem test (a stub that returns 0 in 1.11p) */
          check_database_problem();
          begin_refreshing_limited_items(0);   /* 0: quick reindex         */
     }
     /* developer status line: finished, back to the kernel */
     update_sysop_status(UST_IDLE);
}

/*
Closes the update file if it is open, which also ends an automatic update
still in progress.  Called when the module shuts down (ljngame_finrou()).
*/
void EXPORT
close_update_db(void)              /* close the update file                */
{
     if (updbb != NULL) {
#ifdef GCWINNT
          dfaClose(updbb);
#else
          clsbtv(updbb);
#endif
          updbb=NULL;
          upddbopen=0;
     }
}

/*
Polling routine of the automatic update at startup: check_begin_updating()
opened the file and set upddbopen, and LJNGAME and LJNBUFF call this
routine for as long as upddbopen stays set (paced by the UPDATE_SPEED
option, or all at once while a corrupt database is being repaired).  Each
call applies the next record of the update file.

When the file has no more records, or none is open, the update is over.
The file is closed; when the database is being repaired (dbcorrupt) or
UPDATE_SPEED is 5, every known monster in the cache is written back at
once.  The monster quick references are rebuilt (now, and again in 60
seconds), the console is told when the file was finished, and upddbopen
is cleared, which tells the callers that the update is over.
*/
void EXPORT
automatic_update_polling_routine(void) /* apply the next record (startup)  */
{
     struct updrec *rec;           /* the update record just read          */
     int i;                        /* known-monster cache slot             */
#ifndef GCWINNT

#endif
     /* developer status line: this polling routine is running */
     update_sysop_status(UST_AUTOUPDATE);
     if (updbb != NULL) {
#ifdef GCWINNT
          dfaSetBlk(updbb);
#else
          setbtv(updbb);
#endif
          /* the next record after the last one applied (key 0) */
#ifdef GCWINNT
          if (dfaAcqGT(NULL,&updseq,0)) {
#else
          if (agtbtv(NULL,&updseq,0)) {
#endif
               rec=(struct updrec *)updbb->data;
               updseq=rec->seqnum;
               apply_update_record(rec);
          }
          else {
               /* end of the file: close it */
#ifdef GCWINNT
               dfaRstBlk();
               dfaClose(updbb);
#else
               rstbtv();
               clsbtv(updbb);
#endif
               updbb=NULL;
               /* write back the cached known monsters at once if needed */
               if ((dbcorrupt != 0 || updspeed == UPDSPEED_ALL)
                && knowncache.tile != NULL) {
                    for (i=0 ; i <= kmonsbuf ; i++) {
                         save_known_monster_from_buffer(i);
                    }
               }
               /* rebuild the quick references now and in 60 seconds */
               load_monster_quickreferences();
               rtkick(QREF_DELAY,load_monster_quickreferences);
               shocst("MajorMUD Notice","Automatic Database Update Complete");
               /* the update is over */
               upddbopen=0;
               updseq=0L;
               /* database problem test (a stub that returns 0 in 1.11p) */
               check_database_problem();
               /* developer status line: finished, back to the kernel */
               update_sysop_status(UST_IDLE);
               return;
          }
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
     }
     else {
          /* no update file open: the update is over */
          if ((dbcorrupt != 0 || updspeed == UPDSPEED_ALL)
           && knowncache.tile != NULL) {
               for (i=0 ; i <= kmonsbuf ; i++) {
                    save_known_monster_from_buffer(i);
               }
          }
          load_monster_quickreferences();
          rtkick(QREF_DELAY,load_monster_quickreferences);
          upddbopen=0;
          updseq=0L;
          /* database problem test (a stub that returns 0 in 1.11p) */
          check_database_problem();
     }
     /* developer status line: finished, back to the kernel */
     update_sysop_status(UST_IDLE);
}

/*
Starts a database update from the sysop menu; filename is the update file
the sysop named.  This is refused while the automatic startup update is
still running.  When the file exists, its date, time and size are shown,
it is opened as a Btrieve file of update records and, if it holds at
least one record, update_polling_routine() is installed on the sysop's
channel to apply it one record at a time.  Returns 1 when the update has
started, 0 when it has not (automatic update running, no file, or an
empty file).
*/
char EXPORT                        /*   returns 1 if started               */
begin_updating(                    /* start an update from the sysop menu  */
char *filename)                    /*   update file name                   */
{
#ifdef GCWINNT
     
     USHORT tim;
     USHORT dat;                      /* DOS time of the file                 */
#else
     FILE *fp;
     long dtd;                     /* DOS date (high word), time (low)     */
     int tim;                      /* DOS time of the file                 */
     int dat;                      /* DOS date of the file                 */

#endif
     if (upddbopen) {
          prf("Automatic updating in progress.  Please wait.\r");
          tell_user(usrnum);
          return(0);
     }
     /* the file must exist */
#ifdef GCWINNT
     if (access(filename,0) == 0) {
          /* show the file's date, time and size */
          getFileTm(filename,&tim,&dat);
          cntdir(filename);
          prf("File: %s  Date: %s  Time: %s  Size: %s\r",filename,
               ncdate(dat),nctime(tim),spr("%ld",numbyts));
#else
     if (access(filename,0) != 0) {
          return(0);
     }
     /* show the file's date, time and size */
     fp=fopen(filename,"rb");
     if (fp != NULL) {
          dtd=getdtd(fp->fd);
          dat=(int)(dtd>>16);
          tim=(int)dtd;
          fclose(fp);
          cntdir(filename);                    /* sets numbyts             */
          prf("File: %s  Date: %s  Time: %s  Size: %s\r",filename,
              ncdate(dat),nctime(tim),spr("%ld",numbyts));
#endif
          tell_user(usrnum);
#ifdef GCWINNT
          /* open it as a Btrieve file; an empty one is closed again */
          updbb=dfaOpen(filename,sizeof(struct updrec),NULL);
          dfaSetBlk(updbb);
          if (dfaAcqHI(NULL,0) == 0) {
               dfaRstBlk();
               dfaClose(updbb);
               updbb=NULL;
               return(0);
          }
          else {
               dfaRstBlk();
               /* start with the first record */
               updseq=0L;
               begin_polling(usrnum,update_polling_routine);
               return(1);
          }
#else
     }
     /* open it as a Btrieve file; an empty one is closed again */
     updbb=opnbtv(filename,sizeof(struct updrec));
     setbtv(updbb);
     if (ahibtv(NULL,0) == 0) {
          rstbtv();
          clsbtv(updbb);
          updbb=NULL;
     }
     else {
          rstbtv();
          /* start with the first record */
          updseq=0L;
          begin_polling(usrnum,update_polling_routine);
          return(1);
#endif
     }
     return(0);
}

/*
Starts the automatic database update at startup when the update file
filename is present (called by preload_and_generate_buffers() in
LJNBUFF).  The file's date, time and size are shown on the console, the
file is opened and, if it holds at least one record, upddbopen is set so
that automatic_update_polling_routine() applies it.  Returns 1 when the
update has started, 0 when there is nothing to do.
*/
char EXPORT                        /*   returns 1 if started               */
check_begin_updating(              /* start the automatic update           */
char *filename)                    /*   update file name                   */
{
#ifdef GCWINNT
     USHORT tim;
     USHORT dat;                      /* DOS date of the file                 */
#else
     FILE *fp;
     long dtd;                     /* DOS date (high word), time (low)     */
     int tim;                      /* DOS time of the file                 */
     int dat;                      /* DOS date of the file                 */
#endif
     char buf[66];                 /* console text: date, time and size    */
#ifndef GCWINNT

#endif
     /* the file must exist */
#ifdef GCWINNT
     if (access(filename,0) == 0) {
          /* show the file's date, time and size on the console */
          getFileTm(filename,&tim,&dat);
          cntdir(filename);
          sprintf(buf,"%8.8s %8.8s (%s)",ncdate(dat),nctime(tim),
               spr("%ld",numbyts));
#else
     if (access(filename,0) != 0) {
          return(0);
     }
     /* show the file's date, time and size on the console */
     fp=fopen(filename,"rb");
     if (fp != NULL) {
          dtd=getdtd(fp->fd);
          dat=(int)(dtd>>16);
          tim=(int)dtd;
          fclose(fp);
          cntdir(filename);                    /* sets numbyts             */
          sprintf(buf,"%8.8s %8.8s (%s)",ncdate(dat),nctime(tim),
                  spr("%ld",numbyts));
#endif
          shocst("MajorMUD Found Database Update",buf);
#ifdef GCWINNT
          /* open it as a Btrieve file; an empty one is closed again */
          updbb=dfaOpen(filename,sizeof(struct updrec),NULL);
          dfaSetBlk(updbb);
          if (dfaAcqHI(NULL,0) == 0) {
               dfaRstBlk();
               dfaClose(updbb);
               updbb=NULL;
               return(0);
          }
          else {
               dfaRstBlk();
               /* start with the first record; the polling routine takes over */
               updseq=0L;
               upddbopen=1;
               return(1);
          }
#else
     }
     /* open it as a Btrieve file; an empty one is closed again */
     updbb=opnbtv(filename,sizeof(struct updrec));
     setbtv(updbb);
     if (ahibtv(NULL,0) == 0) {
          rstbtv();
          clsbtv(updbb);
          updbb=NULL;
     }
     else {
          rstbtv();
          /* start with the first record; the polling routine takes over */
          updseq=0L;
          upddbopen=1;
          return(1);
#endif
     }
     return(0);
}

/*
Limited-item reindex, active-monster phase (RFP_ACTIVE).  Each call looks
at one active monster, monnum, and checks the items it carries.  For
each of its item slots that holds the item being reindexed, WCCITOWN must
have a record saying that this monster owns it; if it has none, one is
added and the item's count of copies in play (item->active) goes up by
one.  (A record that is already on file is not counted per slot, so a
monster with two copies gets one record.)  Then monnum moves on.  When
every active monster has been seen, the reindex goes on to the
rooms phase.  Called by refresh_items_polling_routine().  Returns 0 if
there is no item or no record buffer, otherwise 1.
*/
char EXPORT                        /*   returns 1 to go on                 */
refresh_search_active(             /* reindex: search one active monster   */
struct item *itm)                  /*   the limited item being reindexed   */
{
     struct actmon *mon;           /* the active monster being searched    */
     int i;                        /* item slot of the monster             */
     char found;                   /* 1 = an owner record is on file       */
#ifndef GCWINNT

#endif
     /* the WCCITOWN record buffer is allocated on first use */
     if (ownrec == NULL) {
          ownrec=(struct itemown *)alczer(sizeof(struct itemown));
     }
     if (ownrec == NULL || itm == NULL) {
          return(0);
     }
     if (monnum < lastmon) {
          /* the next active monster, if that slot is in use */
          mon=get_monster_data(monnum);
          if (mon != NULL) {
               /* look for the item among the things it carries */
               for (i=0 ; i < NMONITEMS ; i++) {
                    if (mon->items[i] != itm->number) {
                         continue;
                    }
                    /* is this copy already on file for the monster? */
                    found=0;
#ifdef GCWINNT
                    dfaSetBlk(itownbb);
                    if (dfaStepLO(ownrec)) {
#else
                    setbtv(itownbb);
                    if (slobtv(ownrec)) {
#endif
                         do {
                              if (ownrec->itemnum == itm->number
                               && ownrec->owntype == OWN_MONSTER
                               && ownrec->monnum == mon->number) {
                                   found=1;
                              }
#ifdef GCWINNT
                         } while (found == 0 && dfaStepNX(ownrec));
#else
                         } while (found == 0 && snxbtv(ownrec));
#endif
                    }
                    if (found == 0) {
                         /*
                         No: count the copy and add an owner record.  Its
                         id is one above the highest id on file (key 0),
                         or 1 for the first record.
                         */
                         itm->dirty=1;
                         itm->active++;
                         setmem(ownrec,sizeof(*ownrec),0);
#ifdef GCWINNT
                         if (dfaAcqHI(ownrec,0)) {
#else
                         if (ahibtv(ownrec,0)) {
#endif
                              ownrec->id++;            /* next free id     */
                         }
                         else {
                              ownrec->id=1L;
                         }
                         ownrec->itemnum=itm->number;
                         ownrec->owntype=OWN_MONSTER;
                         ownrec->monnum=mon->number;
#ifdef GCWINNT
                         dfaInsertDup(ownrec);
#else
                         dinsbtv(ownrec);
#endif
                    }
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
               }
          }
          monnum++;
#ifdef GCWINNT
          return(1);
#endif
     }
     else {
          /* every active monster seen: search the rooms next */
          refphase=RFP_ROOMS;
          emptymaps=0;
          missrooms=0;
          roomfound=0;
          mapcounted=0;
#ifdef GCWINNT
          return(1);
#endif
     }
#ifndef GCWINNT
     return(1);
#endif
}

/*
Limited-item reindex, rooms phase (RFP_ROOMS).  Each call looks at one
room, room roomnum of map mapnum, and makes sure WCCITOWN has an owner
record for the item being reindexed wherever the room holds it: in the
stock of the room's shop (one record per copy in stock), lying in the
room, and hidden in the room.  For the lying and hidden items only one
record per room is made, however many slots hold the item.  Every record
added also counts one more copy of the item in play (itm->active).

Room numbers have gaps, so the walk goes on past missing rooms.  A map is
left after MAXMISSING missing room numbers (missrooms), and the next map
is started at room 1.  A map that had a missing room before any room was
found counts as empty (emptymaps, at most once per map); after
MAXMISSING empty maps the rooms phase ends and the reindex goes on to the
players.  Numbers above 0x7FFFFFFF, the largest positive long, also end
the walk.  Called by refresh_items_polling_routine().  Returns 0 if there
is no item or no record buffer, otherwise 1.
*/
char EXPORT                        /*   returns 1 to go on                 */
refresh_search_rooms(              /* reindex: search one room             */
struct item *itm)                  /*   the limited item being reindexed   */
{
     struct room *rm;              /* the room being searched              */
     struct shop *shp;             /* that room's shop, if it has one      */
     int i;                        /* slot index                           */
     char found;                   /* shop: owner records on file; room    */
#ifdef GCWINNT
     /*   slots: 1 = an owner record found */
#else
                                   /*   slots: 1 = an owner record found */

#endif
     /* the WCCITOWN record buffer is allocated on first use */
     if (ownrec == NULL) {
          ownrec=(struct itemown *)alczer(sizeof(struct itemown));
     }
     if (ownrec == NULL || itm == NULL) {
          return(0);
     }
     if (emptymaps < MAXMISSING && mapnum <= MAXPOSLONG) {
          if (missrooms < MAXMISSING && roomnum <= MAXPOSLONG) {
               rm=get_room_data(roomnum,mapnum);
               if (rm != NULL) {
                    roomfound=1;
                    /*
                    The room's shop: every copy in stock needs an owner
                    record for this room.  Here found counts the records
                    already on file, up to the quantity in stock, and the
                    missing ones are added.
                    */
                    if (rm->shopnum != 0) {
                         shp=get_shop_data(rm->shopnum);
                         if (shp != NULL) {
                              for (i=0 ; i < NSHOPITEMS ; i++) {
                                   if (shp->items[i] != itm->number) {
                                        continue;
                                   }
                                   found=0;
#ifdef GCWINNT
                                   dfaSetBlk(itownbb);
                                   if (dfaStepLO(ownrec)) {
#else
                                   setbtv(itownbb);
                                   if (slobtv(ownrec)) {
#endif
                                        do {
                                             if (ownrec->itemnum == itm->number
                                              && ownrec->owntype == OWN_ROOM
                                              && ownrec->roomnum == rm->roomnum
                                              && ownrec->mapnum
                                                  == rm->mapnum) {
                                                  found++;
                                             }
#ifdef GCWINNT
                                        } while (found < shp->qty[i]
                                              && dfaStepNX(ownrec));
#else
                                        } while (found < shp->qty[i]
                                              && snxbtv(ownrec));
#endif
                                   }
                                   /* add one for each copy not on file */
                                   while (found < shp->qty[i]) {
                                        found++;
                                        itm->dirty=1;
                                        itm->active++;
                                        setmem(ownrec,sizeof(*ownrec),0);
#ifdef GCWINNT
                                        if (dfaAcqHI(ownrec,0)) {
#else
                                        if (ahibtv(ownrec,0)) {
#endif
                                             ownrec->id++; /* next free id */
                                        }
                                        else {
                                             ownrec->id=1L;
                                        }
                                        ownrec->itemnum=itm->number;
                                        ownrec->owntype=OWN_ROOM;
                                        ownrec->mapnum=rm->mapnum;
                                        ownrec->roomnum=rm->roomnum;
#ifdef GCWINNT
                                        dfaInsertDup(ownrec);
#else
                                        dinsbtv(ownrec);
#endif
                                   }
#ifdef GCWINNT
                                   dfaRstBlk();
#else
                                   rstbtv();
#endif
                              }
                         }
                    }
                    /* the items lying in the room: one record for the room */
                    for (i=0 ; i < NROOMITEMS ; i++) {
                         if (rm->items[i] != itm->number) {
                              continue;
                         }
                         found=0;
#ifdef GCWINNT
                         dfaSetBlk(itownbb);
                         if (dfaStepLO(ownrec)) {
#else
                         setbtv(itownbb);
                         if (slobtv(ownrec)) {
#endif
                              do {
                                   if (ownrec->itemnum == itm->number
                                    && ownrec->owntype == OWN_ROOM
                                    && ownrec->roomnum == rm->roomnum
                                    && ownrec->mapnum == rm->mapnum) {
                                        found=1;
                                   }
#ifdef GCWINNT
                              } while (found == 0 && dfaStepNX(ownrec));
#else
                              } while (found == 0 && snxbtv(ownrec));
#endif
                         }
                         if (found == 0) {
                              /* none on file: count the copy, add one */
                              itm->dirty=1;
                              itm->active++;
                              setmem(ownrec,sizeof(*ownrec),0);
#ifdef GCWINNT
                              if (dfaAcqHI(ownrec,0)) {
#else
                              if (ahibtv(ownrec,0)) {
#endif
                                   ownrec->id++;       /* next free id     */
                              }
                              else {
                                   ownrec->id=1L;
                              }
                              ownrec->itemnum=itm->number;
                              ownrec->owntype=OWN_ROOM;
                              ownrec->mapnum=rm->mapnum;
                              ownrec->roomnum=rm->roomnum;
#ifdef GCWINNT
                              dfaInsertDup(ownrec);
#else
                              dinsbtv(ownrec);
#endif
                         }
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                    }
                    /* the items hidden in the room, the same way */
                    for (i=0 ; i < NHIDITEMS ; i++) {
                         if (rm->hiditems[i] != itm->number) {
                              continue;
                         }
                         found=0;
#ifdef GCWINNT
                         dfaSetBlk(itownbb);
                         if (dfaStepLO(ownrec)) {
#else
                         setbtv(itownbb);
                         if (slobtv(ownrec)) {
#endif
                              do {
                                   if (ownrec->itemnum == itm->number
                                    && ownrec->owntype == OWN_ROOM
                                    && ownrec->roomnum == rm->roomnum
                                    && ownrec->mapnum == rm->mapnum) {
                                        found=1;
                                   }
#ifdef GCWINNT
                              } while (found == 0 && dfaStepNX(ownrec));
#else
                              } while (found == 0 && snxbtv(ownrec));
#endif
                         }
                         if (found == 0) {
                              /* none on file: count the copy, add one */
                              itm->dirty=1;
                              itm->active++;
                              setmem(ownrec,sizeof(*ownrec),0);
#ifdef GCWINNT
                              if (dfaAcqHI(ownrec,0)) {
#else
                              if (ahibtv(ownrec,0)) {
#endif
                                   ownrec->id++;       /* next free id     */
                              }
                              else {
                                   ownrec->id=1L;
                              }
                              ownrec->itemnum=itm->number;
                              ownrec->owntype=OWN_ROOM;
                              ownrec->mapnum=rm->mapnum;
                              ownrec->roomnum=rm->roomnum;
#ifdef GCWINNT
                              dfaInsertDup(ownrec);
#else
                              dinsbtv(ownrec);
#endif
                         }
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                    }
               }
               else {
                    /* no such room: count the gap */
                    missrooms++;
                    if (roomfound == 0 && mapcounted == 0) {
                         emptymaps++;
                         mapcounted=1;
                    }
               }
               roomnum++;
          }
          else {
               /* this map is done: start the next one at room 1 */
               missrooms=0;
               roomfound=0;
               mapcounted=0;
               roomnum=1L;
               mapnum++;
          }
#ifdef GCWINNT
          return(1);
#endif
     }
     else {
          /* every map searched: search the players next */
          refphase=RFP_USERS;
#ifdef GCWINNT
          return(1);
#endif
     }
#ifndef GCWINNT
     return(1);
#endif
}

/*
Limited-item reindex, players phase (RFP_USERS).  Each call reads the next
character in WCCUSERS after userkey (by user-id, key 0) and makes sure
WCCITOWN has an owner record for every copy of the item being reindexed
in the character's inventory and among his keys.  The record of a player
who is online is saved first and the copy in memory is used instead
(presumably because it can be newer than the one on disk; inferred).
Every record added counts one more copy of the item in play
(itm->active).

When there are no more characters, this item is finished: refphase goes
back to RFP_COUNT and 0 is returned, which makes the polling routine
(refresh_items_polling_routine()) go on to the next item.  Returns 1 while
characters are left, 0 when the phase is over or there is no item or
record buffer.
*/
char EXPORT                        /*   returns 1 to go on                 */
refresh_search_users(              /* reindex: search one player           */
struct item *itm)                  /*   the limited item being reindexed   */
{
     struct player *plr;           /* the character read from WCCUSERS     */
     int i;                        /* channel number, then array index     */
     char found;                   /* 1 = an owner record is on file       */

     /* the WCCITOWN record buffer is allocated on first use */
     if (ownrec == NULL) {
          ownrec=(struct itemown *)alczer(sizeof(struct itemown));
     }
     if (ownrec == NULL || itm == NULL) {
          return(0);
     }
#ifdef GCWINNT
     dfaSetBlk(userbb);
     if (dfaAcqGT(NULL,userkey,0)) {
#else
     setbtv(userbb);
     if (agtbtv(NULL,userkey,0)) {
#endif
          plr=(struct player *)userbb->data;
          if (plr != NULL) {
               /* remember where to go on next time */
               strncpy(userkey,plr->userid,UIDSIZ-1);
               userkey[UIDSIZ-1]='\0';
               /* online?  (channel of the player with this game-id, -1=no) */
               i=get_user_number(plr->firstname,1);
               if (i > -1) {
                    save_player(i);
                    plr=get_player(i);
               }
               if (plr != NULL) {
                    /* the player's inventory */
                    for (i=0 ; i < NINVITEMS ; i++) {
                         if (plr->items[i] != itm->number) {
                              continue;
                         }
                         found=0;
#ifdef GCWINNT
                         dfaSetBlk(itownbb);
                         if (dfaStepLO(ownrec)) {
#else
                         setbtv(itownbb);
                         if (slobtv(ownrec)) {
#endif
                              do {
                                   if (ownrec->itemnum == itm->number
                                    && ownrec->owntype == OWN_USER
                                    && sameas(ownrec->userid,plr->userid)) {
                                        found=1;
                                   }
#ifdef GCWINNT
                              } while (found == 0 && dfaStepNX(ownrec));
#else
                              } while (found == 0 && snxbtv(ownrec));
#endif
                         }
                         if (found == 0) {
                              /* none on file: count the copy, add one */
                              itm->dirty=1;
                              itm->active++;
                              setmem(ownrec,sizeof(*ownrec),0);
#ifdef GCWINNT
                              if (dfaAcqHI(ownrec,0)) {
#else
                              if (ahibtv(ownrec,0)) {
#endif
                                   ownrec->id++;       /* next free id     */
                              }
                              else {
                                   ownrec->id=1L;
                              }
                              ownrec->itemnum=itm->number;
                              ownrec->owntype=OWN_USER;
                              strcpy(ownrec->userid,plr->userid);
#ifdef GCWINNT
                              dfaInsertDup(ownrec);
#else
                              dinsbtv(ownrec);
#endif
                         }
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                    }
                    /* the player's keys, the same way */
                    for (i=0 ; i < NKEYS ; i++) {
                         if (plr->keys[i] != itm->number) {
                              continue;
                         }
                         found=0;
#ifdef GCWINNT
                         dfaSetBlk(itownbb);
                         if (dfaStepLO(ownrec)) {
#else
                         setbtv(itownbb);
                         if (slobtv(ownrec)) {
#endif
                              do {
                                   if (ownrec->itemnum == itm->number
                                    && ownrec->owntype == OWN_USER
                                    && sameas(ownrec->userid,plr->userid)) {
                                        found=1;
                                   }
#ifdef GCWINNT
                              } while (found == 0 && dfaStepNX(ownrec));
#else
                              } while (found == 0 && snxbtv(ownrec));
#endif
                         }
                         if (found == 0) {
                              /* none on file: count the copy, add one */
                              itm->dirty=1;
                              itm->active++;
                              setmem(ownrec,sizeof(*ownrec),0);
#ifdef GCWINNT
                              if (dfaAcqHI(ownrec,0)) {
#else
                              if (ahibtv(ownrec,0)) {
#endif
                                   ownrec->id++;       /* next free id     */
                              }
                              else {
                                   ownrec->id=1L;
                              }
                              ownrec->itemnum=itm->number;
                              ownrec->owntype=OWN_USER;
                              strcpy(ownrec->userid,plr->userid);
#ifdef GCWINNT
                              dfaInsertDup(ownrec);
#else
                              dinsbtv(ownrec);
#endif
                         }
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                    }
               }
          }
          else {
               /* no record buffer: treat it as the end of the file */
               refphase=RFP_COUNT;
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               return(0);
          }
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          return(1);
     }
     /* no more characters: this item is done */
     refphase=RFP_COUNT;
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(0);
}

/*
Phase RFP_COUNT of the limited-item reindex, for one item.  Walks
WCCITOWN (the table that records where each copy of a limited item is:
lying in a room, carried by a player or carried by an active monster)
and checks every record of this item against the place it names:

  * a room: the item must be among the room's visible or hidden items,
    or for sale in the room's shop (with stock left);
  * a player: the item must be in the player's inventory or key ring
    (the player's record is saved first if they are online, so that
    the copy on disk is current);
  * an active monster: the item must be among the monster's items.

The copies found are counted (a room slot counts its extra copies too,
a shop counts its stock).  A WCCITOWN record whose item is no longer
where it says is deleted at once, and the function returns 1 so that
the polling routine calls it again for the same item on the next cycle.

When every record checks out, the count of copies found is compared
with the item's "active" count (copies in play).  If more copies were
found than the item says, the new count is simply stored.  If fewer
were found, it is stored too, and since the item is then thought to
have copies that WCCITOWN does not know about, the item goes on to the
full search (phase RFP_ACTIVE, then the rooms and the players).  In a
full reindex (quickref is 0) every item goes on to the full search.
Returns 1 when the item needs more work, 0 when it is finished (or
nothing could be done) and the polling routine can move on to the next
item.
*/
char EXPORT                        /*   returns 1 to go on                 */
refresh_search_none(               /* check an item's WCCITOWN records     */
struct item *itm)                  /*   the limited item being reindexed   */
{
     int i;                        /* slot index (and a channel number)    */
#ifdef GCWINNT
     int cnt;                 /* copies of the item found so far      */
#else
     unsigned cnt;                 /* copies of the item found so far      */
#endif
     long pos;                     /* position of the WCCITOWN record      */
     struct actmon *mon;           /* owner: an active monster             */
     struct room *rm;              /* owner: a room                        */
     struct player *plr;           /* owner: a player (scratch copy)       */
     struct shop *shp;             /* shop of the owning room              */
#ifdef GCWINNT
     char found;              /* the item's own active count          */
#else
     char found;                   /* 1 = item is where the record says    */
     unsigned oldcnt;              /* the item's own active count          */

#endif
     /* the WCCITOWN record buffer is allocated on first use */
     if (ownrec == NULL) {
          ownrec=(struct itemown *)alczer(sizeof(struct itemown));
     }
#ifdef GCWINNT
     if (ownrec == NULL || itm == NULL) {
                    return(0);
               }
     {
          /* developer mode: show which item is being checked, and its limit */
          if (devmode) {
               prf("\b%s (%d) ",itm->name,itm->limit);
          }
          dfaSetBlk(itownbb);
          cnt=0;
          /* go through all of WCCITOWN in physical order */
          if (dfaStepLO(ownrec)) {
               do {
                    /* remember where this record is, to delete it if needed */
                    pos=dfaAbs();
                    if (ownrec->itemnum == itm->number) {
                         found=0;
                         switch (ownrec->owntype) {
                         case OWN_ROOM:
                              /* lying in a room (or for sale in its shop) */
                              rm=get_room_data(ownrec->roomnum,ownrec->mapnum);
                              if (rm != NULL) {
                                   /* visible items; a slot may hold several */
                                   for (i=0 ; i < NROOMITEMS ; i++) {
                                        if (rm->items[i] == ownrec->itemnum) {
                                             found=1;
                                             cnt++;
                                             cnt+=rm->itemcounts[i];
                                        }
#else
     if (ownrec == NULL) {
          return(0);
     }
     if (itm == NULL) {
          return(0);
     }
     /* developer mode: show which item is being checked, and its limit */
     if (devmode) {
          prf("\b%s (%d) ",itm->name,itm->limit);
     }
     setbtv(itownbb);
     cnt=0;
     /* go through all of WCCITOWN in physical order */
     if (slobtv(ownrec)) {
          do {
               /* remember where this record is, to delete it if needed */
               pos=absbtv();
               if (ownrec->itemnum == itm->number) {
                    found=0;
                    switch (ownrec->owntype) {
                    case OWN_ROOM:
                         /* lying in a room (or for sale in its shop) */
                         rm=get_room_data(ownrec->roomnum,ownrec->mapnum);
                         if (rm != NULL) {
                              /* visible items; a slot may hold several */
                              for (i=0 ; i < NROOMITEMS ; i++) {
                                   if (rm->items[i] == ownrec->itemnum) {
                                        found=1;
                                        cnt++;
                                        cnt+=rm->itemcounts[i];
#endif
                                   }
#ifdef GCWINNT
                                   /* hidden items, counted the same way */
                                   for (i=0 ; i < NHIDITEMS ; i++) {
                                        if (rm->hiditems[i] == ownrec->itemnum) {
                                             found=1;
                                             cnt++;
                                             cnt+=rm->hidcounts[i];
                                        }
#else
                              }
                              /* hidden items, counted the same way */
                              for (i=0 ; i < NHIDITEMS ; i++) {
                                   if (rm->hiditems[i] == ownrec->itemnum) {
                                        found=1;
                                        cnt++;
                                        cnt+=rm->hidcounts[i];
#endif
                                   }
#ifdef GCWINNT
                                   /* the room's shop: the stock counts */
                                   if (rm->shopnum != 0) {
                                        shp=get_shop_data(rm->shopnum);
                                        if (shp != NULL) {
                                             for (i=0 ; !found
                                               && i < NSHOPITEMS ; i++) {
                                                  if (shp->items[i]
                                                      == ownrec->itemnum
                                                   && shp->qty[i] > 0) {
                                                       found=1;
                                                       cnt=shp->qty[i]+cnt;
                                                  }
#else
                              }
                              /* the room's shop: the stock counts */
                              if (rm->shopnum != 0) {
                                   shp=get_shop_data(rm->shopnum);
                                   if (shp != NULL) {
                                        for (i=0 ; !found
                                          && i < NSHOPITEMS ; i++) {
                                             if (shp->items[i]
                                                 == ownrec->itemnum
                                              && shp->qty[i] > 0) {
                                                  found=1;
                                                  cnt=shp->qty[i]+cnt;
#endif
                                             }
                                        }
                                   }
                              }
#ifdef GCWINNT
                              break;
                         case OWN_USER:
                              /* carried by a player: make sure the record */
                              /* name is terminated, save the player if online */
                              /* (i briefly holds the player's channel number, */
                              /* -1 when the player is not online) */
                              ownrec->userid[UIDSIZ-1]='\0';
                              i=get_user_number_from_id(ownrec->userid);
                              if (i > -1) {
                                   save_player(i);
                              }
                              /* read the player's record into a scratch copy */
                              plr=(struct player *)alczer(sizeof(struct player));
                              if (plr != NULL) {
                                   dfaSetBlk(userbb);
                                   if (dfaAcqEQ(plr,ownrec->userid,0)) {
                                        /* inventory, one copy per slot */
                                        for (i=0 ; i < NINVITEMS ; i++) {
                                             if (plr->items[i]
                                                 == ownrec->itemnum) {
                                                  found=1;
                                                  cnt++;
                                             }
                                        }
                                        /* key ring, one copy per slot */
                                        for (i=0 ; i < NKEYS ; i++) {
                                             if (plr->keys[i]
                                                 == ownrec->itemnum) {
                                                  found=1;
                                                  cnt++;
                                             }
#else
                         }
                         break;
                    case OWN_USER:
                         /* carried by a player: make sure the record */
                         /* name is terminated, save the player if online */
                         /* (i briefly holds the player's channel number, */
                         /* -1 when the player is not online) */
                         ownrec->userid[UIDSIZ-1]='\0';
                         i=get_user_number_from_id(ownrec->userid);
                         if (i > -1) {
                              save_player(i);
                         }
                         /* read the player's record into a scratch copy */
                         plr=(struct player *)alczer(sizeof(struct player));
                         if (plr != NULL) {
                              setbtv(userbb);
                              if (acqbtv(plr,ownrec->userid,0)) {
                                   /* inventory, one copy per slot */
                                   for (i=0 ; i < NINVITEMS ; i++) {
                                        if (plr->items[i]
                                            == ownrec->itemnum) {
                                             found=1;
                                             cnt++;
#endif
                                        }
                                   }
#ifdef GCWINNT
                                   dfaRstBlk();
                                   galfree(plr);
                              }
                              break;
                         case OWN_MONSTER:
                              /* carried by an active monster */
                              mon=get_monster_data(ownrec->monnum);
                              if (mon != NULL) {
                                   for (i=0 ; i < NMONITEMS ; i++) {
                                        if (mon->items[i] == ownrec->itemnum) {
#else
                                   /* key ring, one copy per slot */
                                   for (i=0 ; i < NKEYS ; i++) {
                                        if (plr->keys[i]
                                            == ownrec->itemnum) {
#endif
                                             found=1;
                                             cnt++;
                                        }
                                   }
                              }
#ifdef GCWINNT
                              break;
                         case OWN_UNKNOWN:
                         default:
                              /* "Unknown" or a bad type: nothing to look in, */
                              /* so the record is treated as stale below */
                              break;
#else
                              rstbtv();
                              galfree(plr);
#endif
                         }
#ifdef GCWINNT
                         /*
                         The item is not where the record says: delete the
                         record (re-read at its saved position) and come back
                         to this item on the next cycle.
                         */
                         if (!found) {
                              if (dfaAcqAbs(ownrec,pos,0)) {
                                   dfaAbsRec(ownrec,0);
                                   dfaDelete();
#else
                         break;
                    case OWN_MONSTER:
                         /* carried by an active monster */
                         mon=get_monster_data(ownrec->monnum);
                         if (mon != NULL) {
                              for (i=0 ; i < NMONITEMS ; i++) {
                                   if (mon->items[i] == ownrec->itemnum) {
                                        found=1;
                                        cnt++;
                                   }
#endif
                              }
#ifdef GCWINNT
                              dfaRstBlk();
                              return(1);
#endif
                         }
#ifndef GCWINNT
                         break;
                    case OWN_UNKNOWN:
                    default:
                         /* "Unknown" or a bad type: nothing to look in, */
                         /* so the record is treated as stale below */
                         break;
#endif
                    }
#ifdef GCWINNT
               } while (dfaStepNX(ownrec));
          }
          dfaRstBlk();
          /* developer mode: show the number of copies found */
          if (devmode) {
               prf("%d\rReindexing Limited Items:  ",cnt);
               tell_user(usrnum);
          }
          /* compare with the copies the item thinks are in play (the item's */
          /* "active" count); the old count is kept for the second test */
          if (cnt > itm->active) {
               /* more copies than recorded: just store the new count */
               itm->dirty=1;
               itm->active=cnt;
          }
          else if (cnt < itm->active) {
               /*
               Fewer copies than recorded: store the count, then search the
               active monsters, rooms and players for the missing copies.
               */
               itm->dirty=1;
               itm->active=cnt;
               roomnum=1L;
               mapnum=1L;
               monnum=1;
               /* the search starts again from the first player; every reset */
               /* of userkey is written with the literal "\0": the compiler */
               /* lets it share the end of the literal stored just before it */
               strcpy(userkey,"\0");
               refphase=RFP_ACTIVE;
               lastmon=get_last_active_monster_number();
               return(1);
          }
          /* full reindex: always go on to the full search, from room 1 of */
          /* map 1, active monster 1 and the first player */
          if (!quickref) {
               roomnum=1L;
               mapnum=1L;
               monnum=1;
               strcpy(userkey,"\0");
               refphase=RFP_ACTIVE;
               lastmon=get_last_active_monster_number();
               return(1);
          }
#else
                    /*
                    The item is not where the record says: delete the
                    record (re-read at its saved position) and come back
                    to this item on the next cycle.
                    */
                    if (!found) {
                         if (aabbtv(ownrec,pos,0)) {
                              gcrbtv(ownrec,0);
                              delbtv();
                         }
                         rstbtv();
                         return(1);
                    }
               }
          } while (snxbtv(ownrec));
     }
     rstbtv();
     /* developer mode: show the number of copies found */
     if (devmode) {
          prf(REINDEX_MSG,cnt);
          tell_user(usrnum);
     }
     /* compare with the copies the item thinks are in play (the item's */
     /* "active" count); the old count is kept for the second test */
     if ((oldcnt=itm->active) < cnt) {
          /* more copies than recorded: just store the new count */
          itm->dirty=1;
          itm->active=cnt;
     }
     else if (oldcnt > cnt) {
          /*
          Fewer copies than recorded: store the count, then search the
          active monsters, rooms and players for the missing copies.
          */
          itm->dirty=1;
          itm->active=cnt;
          roomnum=1L;
          mapnum=1L;
          monnum=1;
          /* the search starts again from the first player; this literal */
          /* is a separate 2-byte "\0" (ds58:01BF) in the original, not */
          /* the "" that every other reset uses (EMPTY_KEY, ds58:01BE) */
          strcpy(userkey,"\0");
          refphase=RFP_ACTIVE;
          lastmon=get_last_active_monster_number();
          return(1);
     }
     /* full reindex: always go on to the full search, from room 1 of */
     /* map 1, active monster 1 and the first player */
     if (!quickref) {
          roomnum=1L;
          mapnum=1L;
          monnum=1;
          strcpy(userkey,EMPTY_KEY);
          refphase=RFP_ACTIVE;
          lastmon=get_last_active_monster_number();
          return(1);
#endif
     }
     /* quick reindex: the item is done */
     return(0);
}

/*
Polling routine of the limited-item reindex (sysop menu).  It is started
by begin_refreshing_limited_items(), and the kernel calls it once per
cycle while the sysop waits.  Each call does one step for the item
curitem, in the phase refphase (see RFP_xxx): the step functions return
1 while the item still needs work, 0 when it is finished, and then the
next item number is taken.  Items that do not exist or are not limited
are skipped.  After the last item, the reindex stops: "Done Reindexing
Items", back to the sysop menu, and the WCCITOWN buffer is freed.
*/
void EXPORT
refresh_items_polling_routine(void) /* one reindex step                    */
{
     struct item *itm;             /* the item being reindexed             */

     if (curitem > lastitem) {
          /* every item done: stop polling and return to the sysop menu */
          prf("\bDone Reindexing Items\r");
          stop_polling(usrnum);
          prf("\r" PROMPT_SYSOP);
          prf(ANSI_NORMAL);
          tell_user(usrnum);
          usrptr->substt=SUBST_SYSOP_MENU;
          /* forget the item range and free the WCCITOWN record buffer */
          lastitem=0L;
          curitem=0L;
          if (ownrec != NULL) {
               galfree(ownrec);
               ownrec=NULL;
          }
     }
     else {
          /* show the "working" indicator */
          prf_wait_cycle();
          tell_user(usrnum);
          itm=get_item_data(curitem);
          /* only limited items (limit != 0) are reindexed */
          if (itm != NULL && itm->limit != 0) {
               /* one step of the current phase; 1 = more to do for this */
               /* item, so stay on it until the next cycle */
               switch (refphase) {
               case RFP_ACTIVE:
                    if (refresh_search_active(itm)) {
                         return;
                    }
                    break;
               case RFP_ROOMS:
                    if (refresh_search_rooms(itm)) {
                         return;
                    }
                    break;
               case RFP_USERS:
                    if (refresh_search_users(itm)) {
                         return;
                    }
                    break;
               case RFP_COUNT:
               default:
                    if (refresh_search_none(itm)) {
                         return;
                    }
                    break;
               }
          }
          /* this item is finished: the next one on the next cycle */
          curitem++;
     }
}

/*
Starts the limited-item reindex from the sysop menu.  mode 'F' (either
case) asks for the full reindex, in which every limited item is searched
for in all active monsters, rooms and players; any other mode is the
quick reindex, which searches only for items whose WCCITOWN records do
not account for all their copies.  The work is then done a step per
cycle by the polling routine, refresh_items_polling_routine(), from
item 1 to the highest item number.
*/
void EXPORT
begin_refreshing_limited_items(    /* start reindexing the limited items   */
char mode)                         /*   'F'/'f' = full, other = quick      */
{
     /* the channel shows the reindex until it ends (X stops it) */
     usrptr->substt=SUBST_REINDEXING;
     prf(ANSI_NORMAL);
     prf("We highly recommend running the fast-offline recovery "
         "instead of using this routine.\r");
     prf("Reindexing Limited Items:  ");
     tell_user(usrnum);
     /* 'F' = full reindex, anything else = quick */
     if (mode == 'F' || mode == 'f') {
          quickref=0;
     }
     else {
          quickref=1;
     }
     /* items 1 to the highest item number, each from phase RFP_COUNT */
     lastitem=get_last_item_number();
     curitem=1L;
     refphase=RFP_COUNT;
     /* from now on the kernel calls the polling routine every cycle */
     begin_polling(usrnum,refresh_items_polling_routine);
}

/*
Polling routine of the sysop's "check for deleted users", which is
started by begin_user_xref().  Each cycle reads the next WCCUSERS
record after userkey (in user-id order) and looks for the BBS account
of the same user-id.  A character is offered for deletion when its account no
longer exists ("Cannot find ... -- Delete?") or when it looks defunct
by the limits set in the sysop menu: played fewer than purgemins
minutes, or not played for more than purgedays days, or fewer than
purgeexp experience points.  The details are shown and the sysop is
asked "Delete this user?"; the answer is read by LJNGAME, which sets
xrefdelete and puts the channel back into SUBST_XREF_USERS, and the
next call deletes the character if the answer was yes.  After the last
record the check ends and the sysop menu is shown again.

The routine does nothing while the sysop is answering (substate other
than SUBST_XREF_USERS).
*/
void EXPORT
xref_users_polling_routine(void)   /* one step of the deleted-user check   */
{
     struct player *plr;           /* the character just read              */
#ifndef GCWINNT

#endif
     if (usrptr->substt == SUBST_XREF_USERS) {
          /* the sysop answered the last question: delete if asked to */
          if (xrefasked) {
               xrefasked=0;
               if (xrefdelete) {
                    prf("Deleting %s\rChecking for deleted users:  ",
                        userkey);
                    tell_user(usrnum);
                    delete_offline_mmud_user(userkey);
               }
          }
          /* show the "working" indicator, except during the automatic */
          /* startup update */
          if (!upddbopen) {
               prf_wait_cycle();
               tell_user(usrnum);
          }
          tell_user(usrnum);
          /*
          The next character after the last one checked (key 0 greater
          than userkey); Btrieve leaves it in userbb's own buffer.  The
          comma form "(plr=...,plr) != NULL" is what reproduces the
          original code: it tests plr after storing it.
          */
#ifdef GCWINNT
          dfaSetBlk(userbb);
          if (dfaAcqGT(NULL,userkey,0)) {
               plr=(struct player *)userbb->data;
               if (plr != NULL) {
                    /* remember where to continue on the next cycle */
                    strcpy(userkey,plr->userid);
                    /* look for the BBS account with the same user-id */
                    dfaSetBlk(accbb);
                    if (!dfaAcqEQ(NULL,userkey,0)) {
                         /* the BBS account is gone: ask at once; LJNGAME reads */
                         /* the answer in SUBST_XREF_DELETE */
                         prf("\b\rCannot find %s -- Delete? ",userkey);
                         tell_user(usrnum);
                         usrptr->substt=SUBST_XREF_DELETE;
                         xrefasked=1;
                    }
                    /*
                    Any one of the sysop's limits makes the character look
                    defunct: too few minutes played, too many days since it
                    last played, or too little experience.
                    */
                    else if (plr->lifemins < purgemins
                     || cofdat(today())-cofdat(plr->lastdate) > purgedays
                     || plr->exp < purgeexp) {
                         /* show the character and its BBS account, then ask */
                         prf(ANSI_CLRLINE);
                         prf("\rUser %s, game-id %s\r",plr->userid,
                             plr->firstname);
                         prf("Total Time played: %s minutes\r",
                             spr("%lu",plr->lifemins));
                         prf("Last played on %s (%d days ago)\r",
                             ncedat(plr->lastdate),
                             cofdat(today())-cofdat(plr->lastdate));
                         prf("Last logged in on %s (%d days ago)  "
                             "BBS Class: %s/%s\r",
                             ncedat(((struct usracc *)accbb->data)->usedat),
                             cofdat(today())
                             -cofdat(((struct usracc *)accbb->data)->usedat),
                             ((struct usracc *)accbb->data)->curcls,
                             ((struct usracc *)accbb->data)->prmcls);
                         prf("Current experience: %s\r",spr("%lu",plr->exp));
                         prf("Delete this user? (THERE IS NO UNDO) :");
                         tell_user(usrnum);
                         usrptr->substt=SUBST_XREF_DELETE;
                         xrefasked=1;
                    }
                    /* back from accbb to userbb */
                    dfaRstBlk();
               }
               else {
                    prf("\bDone Checking Users\r");
                    stop_polling(usrnum);
                    prf("\r" PROMPT_SYSOP);
                    prf(ANSI_NORMAL);
#else
          setbtv(userbb);
          if (agtbtv(NULL,userkey,0)
           && (plr=(struct player *)userbb->data,plr) != NULL) {
               /* remember where to continue on the next cycle */
               strcpy(userkey,plr->userid);
               /* look for the BBS account with the same user-id */
               setbtv(accbb);
               if (!acqbtv(NULL,userkey,0)) {
                    /* the BBS account is gone: ask at once; LJNGAME reads */
                    /* the answer in SUBST_XREF_DELETE */
                    prf("\b\rCannot find %s -- Delete? ",userkey);
#endif
                    tell_user(usrnum);
#ifdef GCWINNT
                    usrptr->substt=SUBST_SYSOP_MENU;
#else
                    usrptr->substt=SUBST_XREF_DELETE;
                    xrefasked=1;
#endif
               }
#ifndef GCWINNT
               /*
               Any one of the sysop's limits makes the character look
               defunct: too few minutes played, too many days since it
               last played, or too little experience.
               */
               else if (purgemins > plr->lifemins
                     || cofdat(today())-cofdat(plr->lastdate) > purgedays
                     || purgeexp > plr->exp) {
                    /* show the character and its BBS account, then ask */
                    prf(ANSI_CLRLINE);
                    prf("\rUser %s, game-id %s\r",plr->userid,
                        plr->firstname);
                    prf("Total Time played: %s minutes\r",
                        spr("%lu",plr->lifemins));
                    prf("Last played on %s (%d days ago)\r",
                        ncedat(plr->lastdate),
                        cofdat(today())-cofdat(plr->lastdate));
                    prf("Last logged in on %s (%d days ago)  "
                        "BBS Class: %s/%s\r",
                        ncedat(((struct usracc *)accbb->data)->usedat),
                        cofdat(today())
                        -cofdat(((struct usracc *)accbb->data)->usedat),
                        ((struct usracc *)accbb->data)->curcls,
                        ((struct usracc *)accbb->data)->prmcls);
                    prf("Current experience: %s\r",spr("%lu",plr->exp));
                    prf("Delete this user? (THERE IS NO UNDO) :");
                    tell_user(usrnum);
                    usrptr->substt=SUBST_XREF_DELETE;
                    xrefasked=1;
               }
               /* back from accbb to userbb */
               rstbtv();
#endif
          }
          else {
               /* no more characters: back to the sysop menu */
               prf("\bDone Checking Users\r");
               stop_polling(usrnum);
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
          }
          /* back to the file that was current before */
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
     }
}

/*
Clears the key where the user checks resume, so that the next check
starts with the first character.  Called by LJNGAME when the sysop
stops a check with X.
*/
void
reset_user_check_key(void)         /* user checks restart from the top     */
{
#ifdef GCWINNT
     strcpy(userkey,"\0");
#else
     strcpy(userkey,EMPTY_KEY);
#endif
}

/*
Polling routine of the sysop's "check for users with limited items",
started by begin_user_item_xref().  Each cycle reads the next WCCUSERS
record after userkey and lists the limited items in its inventory and
key ring.  When it has any, the character's details are shown and the
sysop is asked "Remove ALL limited items from this user?"; LJNGAME reads
the answer, sets xrefitems and puts the channel back into
SUBST_XREF_ITEMS.  On the next call, if the answer was yes and the
player is not online, every limited item is taken from the character:
unequipped (worn or wielded), its weight taken off, its ownership record
removed, and the record written back.  After the last record the check
ends and the sysop menu is shown again.

The module's shared record buffer userbuf holds the character's record.
The routine does nothing while the sysop is answering (substate other
than SUBST_XREF_ITEMS).
*/
void EXPORT
xref_users_items_polling_routine(void) /* one limited-item check step      */
{
     struct player *plr;           /* the character (shared record buffer) */
     struct item *itm;             /* the item in the slot being looked at */
     int i;                        /* inventory or key slot                */
     int j;                        /* worn slot                            */
     char found;                   /* 1 = the character has a limited item */
#ifdef GCWINNT
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
#else

#endif
     /* work in the shared record buffer; only on the checking channel */
     plr=userbuf;
     if (usrptr == NULL) {
          return;
     }
     if (usrptr->substt != SUBST_XREF_ITEMS) {
          return;
     }
     setmem(plr,sizeof(struct player),0);
     /* the sysop answered the last question: strip the items if asked */
     if (itmxrefasked) {
          itmxrefasked=0;
          if (xrefitems) {
               if (get_user_number_from_id(userkey) != -1) {
                    /* the player is online: their record cannot be */
                    /* changed on disk */
                    prf("%s is online - no action taken.\r",userkey);
                    prf("Checking for users with limited items: \r ");
                    tell_user(usrnum);
               }
               else {
                    prf("Removing limited items from %s\r",userkey);
                    prf("Checking for users with limited items: \r ");
                    tell_user(usrnum);
                    /* read the character's record by user-id (key 0) */
#ifdef GCWINNT
                    dfaSetBlk(userbb);
                    if (dfaAcqEQ(plr,userkey,0)) {
                         dfaRstBlk();
#else
                    setbtv(userbb);
                    if (acqbtv(plr,userkey,0)) {
                         rstbtv();
#endif
                         if (plr != NULL) {
                              /* every limited item in the inventory */
                              for (i=0 ; i < NINVITEMS ; i++) {
                                   if (plr->items[i] != 0
                                    && (itm=get_item_data(plr->items[i]),
                                        itm) != NULL
                                    && itm->limit != 0) {
                                        /* take it out of the slot (-1 = */
                                        /* no uses: an empty slot) */
                                        plr->wgt-=itm->weight;
                                        plr->items[i]=0L;
                                        plr->itemuses[i]=-1;
                                        /* unequip it if worn ... */
                                        for (j=0 ; j < NWORN ; j++) {
                                             if (plr->worn[j]
                                                 == itm->number) {
                                                  unequip_apply_item_abilities(
                                                       -1,plr,itm);
                                                  plr->worn[j]=0L;
                                             }
                                        }
                                        /* ... or wielded */
#ifdef GCWINNT
                                        if (itm->number == plr->weapon) {
#else
                                        if (plr->weapon == itm->number) {
#endif
                                             unequip_apply_item_abilities(
                                                  -1,plr,itm);
                                             plr->weapon=0L;
                                        }
                                        /* drop its WCCITOWN record */
                                        remove_logical_from_user(itm,
                                             plr->userid);
                                   }
                              }
                              /* every limited item on the key ring */
                              for (i=0 ; i < NKEYS ; i++) {
                                   if (plr->keys[i] != 0
                                    && (itm=get_item_data(plr->keys[i]),
                                        itm) != NULL
                                    && itm->limit != 0) {
                                        /* same as above; -2 marks an */
                                        /* empty key slot (inferred, as */
                                        /* in LJNMISC5) */
                                        plr->wgt-=itm->weight;
                                        plr->keys[i]=0L;
                                        plr->keyuses[i]=-2;
                                        /* a key can be worn as well */
                                        for (j=0 ; j < NWORN ; j++) {
                                             if (plr->worn[j]
                                                 == itm->number) {
                                                  unequip_apply_item_abilities(
                                                       -1,plr,itm);
                                                  plr->worn[j]=0L;
                                             }
                                        }
                                        /* drop its WCCITOWN record */
                                        remove_logical_from_user(itm,
                                             plr->userid);
                                   }
                              }
                              /* write the stripped record back over the */
                              /* one on disk (re-acquired by user-id) */
#ifdef GCWINNT
                              dfaSetBlk(userbb);
                              if (dfaAcqEQ(NULL,userkey,0)) {
                                   if (!dfaUpdateDup(plr)) {
#else
                              setbtv(userbb);
                              if (acqbtv(NULL,userkey,0)) {
                                   if (!dupdbtv(plr)) {
#endif
                                        prf("ERROR Updating %s!!!\r ",
                                            userkey);
                                        tell_user(usrnum);
                                   }
                              }
#ifdef GCWINNT
                              dfaRstBlk();
#else
                              rstbtv();
#endif
                         }
                    }
                    else {
                         /* no such character any more: nothing to do */
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                    }
               }
          }
     }
     /* show the "working" indicator */
     prf_wait_cycle();
     tell_user(usrnum);
     /* the next character after the last one checked */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     if (dfaAcqGT(plr,userkey,0)) {
          dfaRstBlk();
#else
     setbtv(userbb);
     if (agtbtv(plr,userkey,0)) {
          rstbtv();
#endif
          if (plr != NULL) {
               /* remember where to continue on the next cycle */
               found=0;
               setmem(userkey,UIDSIZ,0);
               strcpy(userkey,plr->userid);
               /* list the limited items in the inventory ... */
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (plr->items[i] != 0
                     && (itm=get_item_data(plr->items[i]),itm) != NULL
                     && itm->limit != 0) {
                         /* "user:item (limit)" on the progress line */
                         prf("\b%s:%s (%d) \r ",userkey,itm->name,
                             itm->limit);
                         found=1;
                    }
               }
               /* ... and on the key ring */
               for (i=0 ; i < NKEYS ; i++) {
                    if (plr->keys[i] != 0
                     && (itm=get_item_data(plr->keys[i]),itm) != NULL
                     && itm->limit != 0) {
                         prf("\b%s:%s (%d) \r ",userkey,itm->name,
                             itm->limit);
                         found=1;
                    }
               }
               /* any found: show the character and ask the sysop */
               if (found) {
                    prf(ANSI_CLRLINE);
                    prf("\rUser %s, game-id %s\r",plr->userid,
                        plr->firstname);
                    prf("Race %s, Class %s, EP %d\r",
                        get_race_name(plr->race),
                        get_class_name(plr->class),plr->evil);
                    prf("Total Time played: %s minutes\r",
                        spr("%lu",plr->lifemins));
                    prf("Last played on %s (%d days ago)\r",
                        ncedat(plr->lastdate),
                        cofdat(today())-cofdat(plr->lastdate));
                    prf("Current experience: %s\r",spr("%lu",plr->exp));
                    prf("This user has at least one limited item in "
                        "their possession.\r");
                    prf("Remove ALL limited items from this user? "
                        "(THERE IS NO UNDO) :");
                    tell_user(usrnum);
                    /* LJNGAME reads the answer in SUBST_XREF_STRIP */
                    usrptr->substt=SUBST_XREF_STRIP;
                    xrefitems=0;
                    itmxrefasked=1;
               }
               /* continue with the next character on the next cycle */
#ifdef GCWINNT
          }
          else {
               prf("\bDone Checking Users\r");
               stop_polling(usrnum);
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               strcpy(userkey,"\0");
               usrptr->substt=SUBST_SYSOP_MENU;
#else
               return;
#endif
          }
     }
     else {
#ifdef GCWINNT
          dfaRstBlk();
          prf("\bDone Checking Users\r");
          stop_polling(usrnum);
          prf("\r" PROMPT_SYSOP);
          prf(ANSI_NORMAL);
          tell_user(usrnum);
          strcpy(userkey,"\0");
          usrptr->substt=SUBST_SYSOP_MENU;
#else
          rstbtv();
#endif
     }
#ifndef GCWINNT
     /* no more characters: back to the sysop menu, and clear the key so */
     /* that the next check (on any channel) starts afresh */
     prf("\bDone Checking Users\r");
     stop_polling(usrnum);
     prf("\r" PROMPT_SYSOP);
     prf(ANSI_NORMAL);
     tell_user(usrnum);
     strcpy(userkey,EMPTY_KEY);
     usrptr->substt=SUBST_SYSOP_MENU;
#endif
}

/*
Starts the sysop's "check for deleted users" (sysop menu).  The channel
goes into SUBST_XREF_USERS, and from then on the kernel calls the
polling routine, xref_users_polling_routine(), every cycle; it walks
WCCUSERS from the first character, a record per cycle.
*/
void EXPORT
begin_user_xref(void)              /* start the deleted-user check         */
{
     /* no question pending; the channel shows the check (X stops it) */
     xrefasked=0;
     usrptr->substt=SUBST_XREF_USERS;
     prf(ANSI_NORMAL);
     prf("Checking for deleted users:  ");
     tell_user(usrnum);
     /* start from the first character, then poll every cycle */
#ifdef GCWINNT
     strcpy(userkey,"\0");
#else
     strcpy(userkey,EMPTY_KEY);
#endif
     begin_polling(usrnum,xref_users_polling_routine);
}

/*
Starts the sysop's "check for users with limited items" (sysop menu).
The channel goes into SUBST_XREF_ITEMS, and from then on the polling
routine, xref_users_items_polling_routine(), walks WCCUSERS from the
first character, a record per cycle.  If userkey is not empty, a check is
probably still running on another channel (the key is shared), and the
sysop is warned that two checks at once may strip the wrong person.
*/
void EXPORT
begin_user_item_xref(void)         /* start the limited-item user check    */
{
     /* (sic) clears the deleted-user check's flag; itmxrefasked was */
     /* evidently meant (seg21:6166 writes ds58:004A, not 004B) */
     xrefasked=0;
     /* the channel shows the check (X stops it) */
     usrptr->substt=SUBST_XREF_ITEMS;
     prf(ANSI_NORMAL);
     prf("Checking for users with limited items:  \r ");
     tell_user(usrnum);
     /* a check left a key behind: someone else may be running one */
     if (strlen(userkey) > 0) {
          prf("Another sysop may already be checking for limited items.\r");
          prf("It is strongly recommended that you both immediately exit "
              "this process\r");
          prf("and have only ONE person enter it at a time or you may "
              "remove items\r");
          prf("from the wrong person.\r");
          tell_user(usrnum);
     }
     /* start from the first character, then poll every cycle */
#ifdef GCWINNT
     strcpy(userkey,"\0");
#else
     strcpy(userkey,EMPTY_KEY);
#endif
     begin_polling(usrnum,xref_users_items_polling_routine);
}

/*
Builds the known-monster quick reference list: for each WCCKNMSR record,
in physical order, its number, generation type and generation index, so
that the monster generator can pick candidates without reading the file.
The list holds at most MAXQREFS (2000) monsters, the size of monqref[],
which LJNGAME allocates.  Called once at startup by init__wccmmud, and
again by the update routines when an update ends (now, and once more
QREF_DELAY seconds later through rtkick()), because an update can add
or change known monsters.  Returns nothing; an empty file leaves the
list as it was.
*/
void EXPORT
load_monster_quickreferences(void) /* build the known-monster quick list   */
{
#ifdef GCWINNT
     struct monster *kmon;
     char done;
#else
     struct monster *kmon;         /* record read from WCCKNMSR            */
     char done;                    /* 1 = last record reached              */
#endif

     kmon=(struct monster *)recbuf;
     done=0;
#ifdef GCWINNT
     dfaSetBlk(knmonbb);
     if (!dfaStepLO(kmon)) {
          dfaRstBlk();
          return;
     }
     nmonqref=0;
     while (!done && nmonqref < MAXQREFS) {
          monqref[nmonqref].number=kmon->number;
          monqref[nmonqref].montype=kmon->montype;
          monqref[nmonqref].genindex=kmon->genindex;
          nmonqref++;
          if (!dfaStepNX(kmon)) {
               done=1;
#else
     setbtv(knmonbb);
     if (slobtv(kmon)) {
          nmonqref=0;
          while (!done && nmonqref < MAXQREFS) {
               /* copy the fields the generator needs */
               monqref[nmonqref].number=kmon->number;
               monqref[nmonqref].montype=kmon->montype;
               monqref[nmonqref].genindex=kmon->genindex;
               nmonqref++;
               /* next record; stop after the last one */
               if (!snxbtv(kmon)) {
                    done=1;
               }
#endif
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}
