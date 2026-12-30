/***************************************************************************
 *                                                                         *
 *   LJNMONST.C                                                            *
 *                                                                         *
 *   Active monsters: everything that happens to a monster once it is      *
 *   spawned.  generate_monster() creates an active monster (a WCCACMSR    *
 *   record) from a known monster when the room's spawn rules allow it;    *
 *   check_kill_monster() and remove_active_monster() take it out of the   *
 *   world again (room counters, coins and items left in the room, death   *
 *   spells); move_monster(), handle_following_monsters() and              *
 *   give_monsters_a_free_attack() deal with monsters and moving players;  *
 *   monster_cast(), monster_cast_area() and their helpers let a monster   *
 *   cast spells at a player, at everyone in the room or at itself.  Small *
 *   combat helpers are here too: check_monster_confusion() (a confused    *
 *   monster loses its turn), user_can_hit_monster() and                   *
 *   spell_can_hit_monster() (monsters that need a particular weapon or    *
 *   spell to be hurt) and monster_rob_user() (the rob attack, not         *
 *   implemented).  The file also keeps the list of freed active-monster   *
 *   numbers, which get_unique_active_monster_number() hands out again     *
 *   before it issues new ones, build_free_monster_list() which fills that *
 *   list at start-up, and the sysop's usage report on it.  It works with  *
 *   LJNBUFF.C (the record caches), LJNCOMBT.C and LJNSPELL.C (which call  *
 *   the kill and cast routines), LJNUTIL.C (player moves) and LJNBKGND.C  *
 *   (the background cycle that spawns, moves and updates monsters).       *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

#define RNDNAMSIZ  30              /* size of a random monster name        */
#define CASTMSGSIZ 82              /* length of one WCCMSG text line       */
#define NAMELINES  1000            /* most lines of a name list examined   */
#define NHUNTERS   10              /* hunters an active monster can track  */
#define MINSPERDAY 1440            /* minutes in a day (24 hours of 60)    */
#define NOACTNUM   65535L          /* active number without a record       */
#define NOMONSTER  0xFFFF          /* "no monster" in a kill report        */
#define NOEXIT     11L             /* exit number that is no real exit     */
#define ANYGENIDX  65000U          /* highest genindex: effectively no cap */
#define CALC_KEEPCURRENT 2         /* calculate_secondary_stats() mode:    */
                                   /*   recompute, keep current hp, mana   */
                                   /*   (meaning taken from LJNMISC5.C)    */

#ifdef GCWINNT
/*
RESISTED_VALUE(amt,s,p,val) sets amt to the part of the value val of
the attack spell s that gets through player p's resistance to the
spell's element.  Attack spells (types Auto-Combat, Poison and the
"Change me" type 2) of the elements Cold, Hot, Stone, Poison, Water and
Lightning are cut by the matching resistance ability (Cold and Hot
Attack Defence, Resist Stone, Poison Immunity, Resist Water, Resist
Lightning): each point of it takes 1% off.  General spells and the
"Normal" element keep the full value.  monster_cast_area() uses it for
its damage, steal-hit-points and energy abilities.  The macro is ours,
to keep that deeply nested function readable; it expands to exactly
the code the original has at each of those places (the same switch
is written out in monster_add_duration_spell_to_room()).
*/
#else
/*
RESISTED_VALUE(amt,s,p,val) sets amt to the part of the value val of
the attack spell s that gets through player p's resistance to the
spell's element.  Attack spells (types Auto-Combat, Poison and the
"Change me" type 2) of the elements Cold, Hot, Stone, Poison, Water and
Lightning are cut by the matching resistance ability (Cold and Hot
Attack Defence, Resist Stone, Poison Immunity, Resist Water, Resist
Lightning): each point of it takes 1% off.  General spells and the
"Normal" element keep the full value.  monster_cast_area() uses it for
its damage, steal-hit-points and energy abilities.  The macro is ours,
to keep that deeply nested function readable; it expands to exactly
the code the original has at each of those places (the same switch
is written out in monster_add_duration_spell_to_ro()).
*/
#endif
#define RESISTED_VALUE(amt,s,p,val)                                       \
     switch ((s)->type) {                                                 \
     case SPT_GENERAL:                                                    \
     default:                                                             \
          (amt)=(val);                                                    \
          break;                                                          \
     case SPT_AUTOCOMBAT:                                                 \
     case SPT_POISON:                                                     \
     case SPT_CHANGEME:                                                   \
          switch ((s)->element) {                                         \
          case ELEM_COLD:                                                 \
               (amt)=(100-get_user_ability_value(ABL_COLDDEFENCE,-1,(p),  \
                                                 0,NULL))*(val)/100;      \
               break;                                                     \
          case ELEM_HOT:                                                  \
               (amt)=(100-get_user_ability_value(ABL_HOTDEFENCE,-1,(p),   \
                                                 0,NULL))*(val)/100;      \
               break;                                                     \
          case ELEM_STONE:                                                \
               (amt)=(100-get_user_ability_value(ABL_RESISTSTONE,-1,(p),  \
                                                 0,NULL))*(val)/100;      \
               break;                                                     \
          case ELEM_POISON:                                               \
               (amt)=(100-get_user_ability_value(ABL_POISONIMMUNE,-1,(p), \
                                                 0,NULL))*(val)/100;      \
               break;                                                     \
          case ELEM_WATER:                                                \
               (amt)=(100-get_user_ability_value(ABL_RESISTWATER,-1,(p),  \
                                                 0,NULL))*(val)/100;      \
               break;                                                     \
          case ELEM_LIGHTNING:                                            \
               (amt)=(100-get_user_ability_value(ABL_RESISTLIGHTNING,-1,  \
                                                 (p),0,NULL))*(val)/100;  \
               break;                                                     \
          default:                                                        \
               (amt)=(val);                                               \
               break;                                                     \
          }                                                               \
          break;                                                          \
     }

/* spell helpers used only inside this file */
STATIC int add_spell_effect_to_monster(struct actmon *mon,struct spell *spell,
                                       int duration,int effect);
STATIC void monster_cast_self_spell(struct actmon *mon,struct monster *km,
                                    struct spell *spell,char level);
#ifdef GCWINNT
STATIC void monster_cast_spell_by_number(USHORT spellnum,char level,
                                         struct monster *km,struct actmon *mon,
                                         int usrnum,struct player *plr);
#else
STATIC void monster_cast_spell_by_number(int spellnum,char level,
                                         struct monster *km,struct actmon *mon,
                                         int usrnum,struct player *plr);
#endif

/*
All of this file's variables are uninitialised (the whole data area up to
ds40:00DE is zero in the DLL), and all of them are used only inside this
file.  They sit in this order at ds40:0000-00DD; the string literals
follow from ds40:00DE.  The order and the sizes are fixed by the bytes:
do not reorder, resize or initialise them.
*/

/*
The free list of active-monster numbers (ds40:0000, ds40:0004).  When a
monster dies or is removed, check_kill_monster() and
remove_active_monster() delete its WCCACMSR record and put its active
number into a new struct amonfree node (alczer(12)) at the head of this
list.  build_free_monster_list(), called from LJNBUFF's
preload_and_generate_buffers() (at start-up, inferred), fills the list
with the numbers missing from WCCACMSR.
get_unique_active_monster_number() takes the oldest number from the tail
before it issues a new one, which keeps the numbers from growing
(inferred purpose).
The list is empty when freehead is NULL; freetail is not cleared when
the last node is taken, so always test freehead first.
dump_active_monster_stats() calls the two ends "Head" and "Current".
*/
#ifdef GCWINNT
static struct amonfree *freehead=NULL; /* ds40:0000 newest freed number        */
static struct amonfree *freetail=NULL; /* ds40:0004 oldest, handed out next    */
#else
static struct amonfree *freehead;  /* ds40:0000 newest freed number        */
static struct amonfree *freetail;  /* ds40:0004 oldest, handed out next    */
#endif

/*
Where a monster's Teleport Room / Teleport Map spell (abilities 140 and
141, ABL_TELEPORTROOM and ABL_TELEPORTMAP) sends the player it hits.
monster_cast() zeroes both before it applies a spell's abilities, sets
them from the ability values (an int, sign-extended), and when both are
non-zero and is_addon_activated(tpmap) is true, moves the player there
with set_user_location(unum,tproom,tpmap,0) (8:5EFC-5F4E).  Only
monster_cast() uses them.  They are file variables because they sit
before lastactnum in the data segment: uninitialised statics of
monster_cast(), a function this late in the file, would lie after
randname[] instead.  (As statics initialised with =0L they would also
fit; the original's wording is unknown and the bytes are the same.)
*/
#ifdef GCWINNT
static long tproom=0;              /* ds40:0008 teleport target room       */
static long tpmap=0;               /* ds40:000C teleport target map        */
#else
static long tproom;                /* ds40:0008 teleport target room       */
static long tpmap;                 /* ds40:000C teleport target map        */
#endif

/*
Active-monster number bookkeeping of get_unique_active_monster_number().
lastactnum starts at 0 and is loaded from get_last_active_monster_number()
(LJNBUFF; the highest number in WCCACMSR, inferred) on first use; each new
number is lastactnum+1.  The two counters count the numbers handed out
since the module started: newnums the fresh ones ("Db Usage" in the
sysop's report), reusednums those taken from the free list ("Node Usage").
dump_active_monster_stats() divides them with unsigned long division
(ludiv@ at 8:6E9F, 8:6ED9), hence unsigned long.
*/
#ifdef GCWINNT
static unsigned long lastactnum=0; /* ds40:0010 last active number issued  */
static unsigned long reusednums=0; /* ds40:0014 numbers reused from list   */
static unsigned long newnums=0;    /* ds40:0018 brand-new numbers issued   */
#else
static unsigned long lastactnum;   /* ds40:0010 last active number issued  */
static unsigned long reusednums;   /* ds40:0014 numbers reused from list   */
static unsigned long newnums;      /* ds40:0018 brand-new numbers issued   */
#endif

/*
get_random_name() builds a monster's random name here and returns a
pointer to it (8:050E: mov dx,ds; mov ax,0x1C).  It copies at most
RNDNAMSIZ-1 characters (strncpy(...,0x1D) at 8:04A6).  Only
get_random_name() uses it, so it may have been a static local of that
function in the original; the bytes are the same either way.
*/
static char randname[RNDNAMSIZ];   /* ds40:001C random monster name        */

/*
monster_display_spell_success() copies the spell's WCCMSG cast texts
here (mudmsg.msgs[1] at +0x56 and msgs[2] at +0xA8, strcpy at 8:24D8
and 8:24EE), or the defaults "%s cast %s on you." and "%s cast %s on
%s." when the spell has no message record.  Only that function uses
them, so ds40:003A and ds40:008C may have been static locals of that
function in the original; the bytes are the same either way.
*/
static char tgtmsg[CASTMSGSIZ];    /* ds40:003A text shown to the target   */
static char roommsg[CASTMSGSIZ];   /* ds40:008C text shown to the room     */

/*
Hands out the number for a new active monster (the key of its WCCACMSR
record).  Numbers freed by dead or removed monsters are reused first,
oldest first, from the free list kept in freehead/freetail; only when
that list is empty is a brand-new number issued, one above the highest
number used so far.  generate_monster() calls it for every monster it
creates.  The usage counters newnums and reusednums feed the sysop's
report (dump_active_monster_stats()).  Returns the number to use.
*/
long EXPORT
get_unique_active_monster_number(void) /* next free active-monster number  */
{
     long num;                     /* the number to hand out               */
     struct amonfree *node;        /* free-list node being taken           */

     /* first call since start-up: continue after the highest number on file */
     if (lastactnum == 0L) {
          lastactnum=get_last_active_monster_number();
     }
     if (freehead == NULL) {
          /* no freed numbers waiting: issue a brand-new one */
          newnums++;
          lastactnum++;
          num=lastactnum;
     }
     else {
          /* reuse the oldest freed number, from the tail of the list */
          reusednums++;
          if (freetail == freehead) {
               /*
               (sic) Only one node is left.  The original clears freehead
               before it frees it, so galfree() is handed NULL: the node
               leaks, and freetail keeps pointing at it.  It evidently
               meant to free the node first.  The list still reads as
               empty, because everything tests freehead.
               */
               num=freehead->number;
               freehead=NULL;
               galfree(freehead);
          }
          else {
               /* unhook the tail node; the one before it becomes the tail */
               node=freetail;
               freetail=freetail->prev;
               freetail->next=NULL;
               num=node->number;
               galfree(node);
          }
     }
     return(num);
}

/*
Works out how many minutes have passed from an earlier date and time
(olddate/oldtime) to a later one (nowdate/nowtime).  The dates are day
counts as cofdat() returns them; the times are packed DOS times (hours in
bits 11-15, minutes in bits 5-10; the seconds are ignored).  Returns 0
when the "old" moment lies after the "now" one.  generate_monster() uses
it to see how long ago a rare monster was killed.  In developer mode a
sysop with debugging on is shown the calculation.
*/
long EXPORT
calc_minutes_difference(           /* minutes from old date/time to now    */
unsigned nowdate,                  /*   later date (cofdat day count)      */
unsigned nowtime,                  /*   later time (packed DOS time)       */
unsigned olddate,                  /*   earlier date (cofdat day count)    */
unsigned oldtime)                  /*   earlier time (packed DOS time)     */
{
     unsigned long diff;           /* the answer, in minutes               */
     unsigned long days;           /* whole days between the dates         */
     unsigned long nowhr;          /* hours of the later time              */
     unsigned long nowmin;         /* minutes of the later time            */
     unsigned long oldhr;          /* hours of the earlier time            */
     unsigned long oldmin;         /* minutes of the earlier time          */

     /* split both packed DOS times into hours and minutes */
     nowhr=nowtime>>11;
     nowmin=(nowtime-(nowhr<<11))>>5;
     oldhr=oldtime>>11;
     oldmin=(oldtime-(oldhr<<11))>>5;
     /* developer mode: show a debugging sysop what is being subtracted */
     if (devmode && usrnum >= 0 && usrnum < nterms && uflags[usrnum].debug) {
          /*
          (sic) The arguments are mixed up: the later date is printed with
          the earlier time and the other way round.  The hours and
          minutes are also unsigned longs passed to %d, so each prints as
          two numbers (low word, then high word) and the line comes out
          garbled.
          */
          prf("Subtracting %d-%d:%d from %d-%d:%d\r",nowdate,oldhr,oldmin,
              olddate,nowhr,nowmin);
          tell_user(usrnum);
     }
     /* the "old" moment must not lie in the future */
     if (olddate > nowdate) {
          return(0L);
     }
     if (olddate == nowdate) {
          if (oldtime > nowtime) {
               return(0L);
          }
          /* same day: just the difference of the two times */
          diff=(nowhr-oldhr)*60;
          diff+=nowmin;
          diff-=oldmin;
     }
     else {
          /*
          Different days: the rest of the old day, plus the part of
          today that has passed, plus 1440 minutes for every whole day
          in between.
          */
          days=nowdate-olddate-1;
          diff=(23-oldhr)*60;
          diff+=60-oldmin;
          diff+=nowhr*60;
          diff+=nowmin;
          diff+=days*MINSPERDAY;
     }
     /* developer mode: show the result as well */
     if (devmode && usrnum >= 0 && usrnum < nterms && uflags[usrnum].debug) {
          prf("Returning %s\r",spr("%lu",diff));
          tell_user(usrnum);
     }
     return(diff);
}

/*
Picks a random name for a monster from a WCCTEXT text block (the known
monster's namelist).  Each line of the block is one choice, and a line
may start with a letter and a colon that says how to use it:

     N:        the monster's own name (defname)
     F:text    "text" as the full name
     B:text    "text" before the monster's name ("text defname")
     A:text    "text" after the monster's name ("defname text")
     other     the whole line as the name

The block is read line by line; each line replaces the name built so far,
and after each one there is a 10% chance to stop there.  When no stop
comes, the last line read stands (at most 1000 lines are looked at), so
in a short list the last line is by far the most likely choice and each
earlier one has only about a 10% chance.  The name is built in
randname[] (at most RNDNAMSIZ-1 characters), which is also what is
returned; when the block cannot be read, or the name came out empty, it
is defname.  Called by generate_monster(), which copies the result at
once (the next call overwrites it).
*/
char * EXPORT
get_random_name(                   /* random name from a name-list block   */
long textblk,                      /*   WCCTEXT block with the names       */
char *defname)                     /*   the monster's own name             */
{
     struct textblk *blk;          /* WCCTEXT block buffer                 */
     char *cp;                     /* reading position in the text         */
     char *line;                   /* start of the line being read         */
#ifdef GCWINNT
     int cnt;
#else
     int cnt;                      /* lines read so far                    */
#endif

#ifdef GCWINNT
     blk=NULL;
     blk=NULL;
     blk=NULL;                      /* lines read so far                    */
#endif
     blk=allocate_text_block();
     cnt=0;
#ifdef GCWINNT
     if (blk != NULL && get_text_block(textblk,0,blk)) {
#else
     if (blk == NULL || !get_text_block(textblk,0,blk)) {
          /* no buffer, or no such block: keep the monster's own name */
          strcpy(randname,defname);
     }
     else {
#endif
          /* walk the block's lines, cp running ahead of the line start */
#ifdef GCWINNT
          line=cp=blk->text;
          for ( ; *cp != '\0' && cnt < NAMELINES ; line=cp) {
#else
          cp=blk->text;
          for (line=cp ; *cp != '\0' && cnt < NAMELINES ; line=cp) {
#endif
               cnt++;
               /* find the end of this line and cut it off there */
               while (*cp != '\0' && *cp != '\n') {
                    cp++;
               }
               if (*cp != '\0') {
                    *cp='\0';
                    cp++;
               }
               /* build the name this line describes */
               if (line[1] == ':') {
                    switch (line[0]) {
                    default:
                         /* unknown prefix: the whole line is the name */
                         strncpy(randname,line,RNDNAMSIZ-1);
                         break;
                    case 'N':
                         /* "N:" the monster's own name */
                         strncpy(randname,defname,RNDNAMSIZ-1);
                         break;
                    case 'F':
                         /* "F:text" the text is the full name */
                         strncpy(randname,line+2,RNDNAMSIZ-1);
                         break;
                    case 'B':
                         /* "B:text" the text, a space, the monster's name */
                         strncpy(randname,line+2,RNDNAMSIZ-2);
                         strcat(randname," ");
                         strncat(randname,defname,
                                 sizeof(randname)-1-strlen(randname));
                         break;
                    case 'A':
                         /* "A:text" the monster's name, a space, the text */
                         strcpy(randname,defname);
                         strcat(randname," ");
                         strncat(randname,line+2,
                                 sizeof(randname)-1-strlen(randname));
                         break;
                    }
               }
               else {
                    /* a plain line is the name */
                    strncpy(randname,line,RNDNAMSIZ-1);
               }
               /*
               A 10% chance to settle on this line (genrdn(0,100) gives
               0-99, and 0-9 settles it).  The original finishes the
               function right here, with the same steps as after the
               loop; the compiler shares most of that code, which is why
               they are written twice.
               */
               if (genrdn(0,100) < 10) {
                    if (randname[0] == '\0') {
                         strcpy(randname,defname);
                    }
                    free_text_block(blk);
                    return(randname);
               }
          }
          /*
          Nothing was built: use the monster's own name.  Note that a
          block whose text is empty never enters the loop, so randname[]
          still holds the previous call's name, and that name is used
          again for this monster (original behaviour).
          */
          if (randname[0] == '\0') {
               strcpy(randname,defname);
          }
#ifdef GCWINNT
          free_text_block(blk);
          return(randname);
#endif
     }
#ifdef GCWINNT
     else {
          /* no buffer, or no such block: keep the monster's own name */
          strcpy(randname,defname);
          free_text_block(blk);
          return(randname);
     }
#else
     free_text_block(blk);
     return(randname);
#endif
}

/*
Creates a new active monster in a room: the spawn routine of the game.
It is called by the background cycle (generate_monsters_near_users in
LJNBKGND), at start-up (preload_and_generate_buffers in LJNBUFF), by the
spell code (the cast_..._target routines of LJNSPELL, the room spells of
LJNROOMC), by matched actions (LJNSPEC), by user_allowed_in_room()
(LJNUTIL), by this file's summon spells and by the sysop command
(cmd_sysop in LJNCMDB).  Either a specific known monster is asked for
(monnum), or one is picked at random from the quick-reference table among
the monsters of the given generation type (areatype, -1 for any) and
generation index range (minlevel..maxlevel).  A random pick needs a
non-zero maxlevel: with monnum 0 and maxlevel 0 the function returns at
once, so "0 for no limit" holds only for minlevel.  Callers that want no
upper limit pass ANYGENIDX.

Unless force is set, the room's spawn rules are honoured: the room's
monster limit, its regeneration delay since the last kill, and the area
limit of its controlling room.  A known monster with a maximum alive
count is only created below that count, and a unique one (maximum 1)
only when its regeneration time since its last death has passed.

The new monster is copied from the known monster (hit points, energy,
armour, coins rolled up to the known monster's maxima, items rolled by
their chances), given a random name if the known monster has a name list,
inserted into WCCACMSR, added to the room, announced to the players
there (and as a noise to the neighbouring rooms), and its "creation"
spell, if any, is cast.  An owner (a player's channel) makes it follow
that player, as a friend when ally is set.

Returns the new active-monster number, or 0 when no monster was created.
*/
long EXPORT
generate_monster(                  /* spawn an active monster in a room    */
long roomno,                       /*   room to create it in               */
long mapno,                        /*   map of that room                   */
int areatype,                      /*   montype to pick from, -1 any       */
long monnum,                       /*   known monster wanted, 0 = random   */
unsigned minlevel,                 /*   lowest genindex to pick, 0 any     */
unsigned maxlevel,                 /*   highest genindex to pick           */
int owner,                         /*   channel it follows, -1 none        */
char ally,                         /*   1 = a friend of that player        */
char force)                        /*   1 = ignore the room's spawn rules  */
{
     struct monster *kmon;         /* the known monster it is made from    */
     struct mudmsg *msg;           /* its arrival message record           */
     struct room *rm;              /* the room it appears in               */
     struct room *crm;             /* that room's controlling room         */
     char found;                   /* loop exit flag (free slot, pick)     */
     int j;                        /* loop counter; also a 1-99 roll       */
     int k;                        /* loop counter; also the insert pass   */
     signed char dir;              /* exit it seems to come by, -1 none    */
     char *name;                   /* owner's name, then random name       */
     int i;                        /* loop counter                         */
#ifdef GCWINNT
     int rc;                       /* dfaInsertDup() result, 0 = number taken   */
#else
     int rc;                       /* dinsbtv() result, 0 = number taken   */
#endif
     int pick;                     /* chosen monqref[] entry, -1 none      */
     struct actmon newmon;         /* the new WCCACMSR record              */
     struct actmon oldmon;         /* record that holds a clashing number  */
     struct monster oldkmon;       /* known monster of that record         */

     /*
     A note on layout: a few locals are declared inside the blocks that
     use them (the regeneration times, the item pointer, the new
     monster's cache pointer).  The compiler gives such block locals one
     shared stack slot, which is how the original's stack frame is laid
     out; it does not change what the code does.
     */

     /* nothing to choose from: no specific monster and no highest genindex */
     if (maxlevel == 0 && monnum == 0L) {
          return(0L);
     }
     /* never while the buffers are being recovered */
     if (recovering) {
          return(0L);
     }
     /*
     The room must exist and have room for another monster; a room's own
     specific monster may always come back.  (sic) With force set, a
     missing room is not caught here, and the slot search below then
     reads through the NULL room pointer.
     */
     rm=get_room_data(roomno,mapno);
     if ((rm == NULL
       || (rm->nummonsters >= rm->maxmonsters
        && (monnum == 0L || rm->specmon != monnum)))
      && !force) {
          return(0L);
     }
     /* there must be a free monster slot in the room */
     found=0;
     for (i=0 ; i < NROOMMONS && !found ; i++) {
          if (rm->monsters[i] == 0) {
               found=1;
          }
     }
     if (!found) {
          return(0L);
     }
     /*
     Regeneration delay: after a kill in this room (lastkill, the minute
     of the kill) no new monster appears until the room's regeneration
     delay, or the REGENMINS default, has passed.  Arenas, forced spawns
     and the room's specific monster are exempt.  The minute counts are
     minutes of the day; bootmin is the minute the game started, and a
     time below it means midnight has passed since, so a day (1440
     minutes) is added to keep counting from the start-up day
     (inferred from the arithmetic).
     */
     if (rm->type != ROOM_ARENA && !force && rm->lastkill != 0
      && (monnum == 0L || rm->specmon != monnum)) {
          {
#ifdef GCWINNT
               USHORT mins;
#else
               unsigned mins;
#endif

               mins=dos_time_to_minutes(now());
               /* past midnight since start-up: count on from that day */
               if (bootmin > mins) {
                    mins+=MINSPERDAY;
               }
               /* the last kill lies within the delay before now: wait */
               if (rm->lastkill <= mins) {
                    if (rm->regendelay != 0) {
                         mins-=rm->regendelay;
                    }
                    else {
                         mins-=regenmins;
                    }
                    if (rm->lastkill >= mins) {
                         return(0L);
                    }
               }
          }
     }
     /*
     Area limit: a room may be controlled by another room that counts the
     monsters of a whole area (areacount) against a maximum (areamax).
     A controlling room that no longer exists is forgotten.
     */
     if (rm->ctlroom != 0 && (monnum == 0L || rm->specmon != monnum)) {
          crm=get_room_data(rm->ctlroom,mapno);
          if (crm != NULL) {
               if (crm->areacount >= crm->areamax && !force) {
                    return(0L);
               }
               /* fetch our room again: the lookup may have moved it */
               rm=get_room_data(roomno,mapno);
          }
          else {
               rm->ctlroom=0;
               rm->changed=1;
          }
     }
     /* start the new monster from a clean record, fighting nobody */
     setmem(&newmon,sizeof(struct actmon),0);
     newmon.target=-1;
     if (monnum != 0L) {
          /* a specific monster: not if the room's specific one is alive */
          if (rm->specmon == monnum && (rm->flags&RF_SPECALIVE)) {
               return(0L);
          }
          kmon=get_known_monster_data(monnum);
     }
     else {
          /*
          Pick at random among the monsters that fit: the first fitting
          one is taken.  For each later one genrdn(1,100) rolls 1-99; a
          roll below 30 (about 3 times in 10) makes it replace the choice,
          and a roll of 99 (1 in 99) stops the search early.
          */
          pick=-1;
          found=0;
          for (i=0 ; i < nmonqref && !found ; i++) {
               if ((areatype == -1 || monqref[i].montype == areatype)
                && (minlevel == 0 || monqref[i].genindex >= minlevel)
                && (maxlevel == 0 || monqref[i].genindex <= maxlevel)) {
                    if (pick == -1) {
                         pick=i;
                    }
                    else {
                         j=genrdn(1,100);
                         if (j < 30) {
                              pick=i;
                         }
                         else if (j >= 99) {
                              found=1;
                         }
                    }
               }
          }
          if (pick == -1) {
               /* developer mode: no monster fits; note it in the audit */
               if (devmode) {
                    shocst("Check mongen stats","Room: %d, Map: %d",
                           (int)roomno,(int)mapno);
               }
               return(0L);
          }
          kmon=get_known_monster_data(monqref[pick].number);
     }
     if (kmon == NULL) {
          return(0L);
     }
     /* tournament play on (tournament 2): no guards and no angels */
     if (tournament == 2
      && (kmon->montype == MTYPE_GUARD || kmon->montype == MTYPE_ANGEL)) {
          return(0L);
     }
     /* monsters with a limit on how many may be alive at once */
     if (kmon->maxalive > 0) {
#ifdef GCWINNT
          if (kmon->curalive < kmon->maxalive) {
               if (kmon->maxalive == 1 && kmon->killdate != 0
               && kmon->killtime != 0 && kmon->regenhrs != 0) {
                    unsigned long since;
                    unsigned long regen;
                    long variation;
                    since=calc_minutes_difference(cofdat(today()),now(),
                                                  cofdat(kmon->killdate),
                                                  kmon->killtime);
                    regen=kmon->regenhrs*60;
                    variation=lngrnd(0L,regen>>2)-(regen>>3);
                    regen+=variation;
                    if (since < regen) {
                         return(0L);
                    }
               }
               kmon->curalive++;
               kmon->dirty=1;
          }
          else {
#else
          if (kmon->curalive >= kmon->maxalive) {
#endif
               return(0L);
          }
#ifndef GCWINNT
          /*
          A unique monster (one alive at most) that has been killed comes
          back only after its regeneration time: regenhrs hours, plus a
          random amount from minus one eighth to plus one eighth of that
          (lngrnd(0,quarter) less an eighth).
          */
          if (kmon->maxalive == 1 && kmon->killdate != 0
           && kmon->killtime != 0 && kmon->regenhrs != 0) {
               unsigned long since;
               unsigned long regen;
               long variation;

               since=calc_minutes_difference(cofdat(today()),now(),
                                             cofdat(kmon->killdate),
                                             kmon->killtime);
               regen=kmon->regenhrs*60;
               variation=lngrnd(0L,regen>>2)-(regen>>3);
               regen+=variation;
               if (since < regen) {
                    return(0L);
               }
          }
          kmon->curalive++;
          kmon->dirty=1;
#endif
     }
     /* give it a number; undo the alive count if none is to be had */
     newmon.number=get_unique_active_monster_number();
     if (newmon.number == 0L) {
          if (kmon->maxalive > 0) {
               kmon->curalive--;
          }
          return(0L);
     }
     /* copy the known monster's statistics */
     newmon.knownnum=kmon->number;
     newmon.level=kmon->level;
     newmon.map=mapno;
     newmon.room=roomno;
     newmon.genroom=roomno;
     newmon.poison=0;
     newmon.energy=kmon->energy;
     newmon.hp=kmon->maxhp;
     newmon.hpregen=kmon->hpregen;
#ifdef GCWINNT
     newmon.spareeff1=kmon->spareeff1;
     newmon.spareeff2=kmon->spareeff2;
#else
     newmon.unk_0x12C=kmon->unk_0x19F;
     newmon.unk_0x12E=kmon->unk_0x1A1;
#endif
     newmon.hunting=0L;
     newmon.exp=kmon->exp;
     newmon.ac=kmon->ac;
     newmon.dr=kmon->dr;
#ifdef GCWINNT
     newmon.sparekind=kmon->sparekind;
#else
     newmon.unk_0x08C=kmon->unk_0x0AB;
#endif
     newmon.maxhp=kmon->maxhp;
     newmon.alignment=kmon->alignment;
     newmon.followpct=kmon->followpct;
     newmon.maxenergy=kmon->energy;
     newmon.montype=kmon->montype;
     newmon.grouprole=kmon->grouprole;
#ifdef GCWINNT
     newmon.spareeff4=kmon->spareeff4;
     newmon.spareeff3=kmon->spareeff3;
#else
     newmon.unk_0x131=kmon->unk_0x1A4;
     newmon.unk_0x130=kmon->unk_0x1A3;
#endif
     newmon.created=now();
     /* coins: each currency a random amount up to the known maximum */
     newmon.cash[0]=newmon.cash[1]=newmon.cash[2]=newmon.cash[3]
                   =newmon.cash[4]=0L;
     if (kmon->cash[0] > 0) {
          newmon.cash[0]=lngrnd(0L,kmon->cash[0]+1);
     }
     if (kmon->cash[1] > 0) {
          newmon.cash[1]=lngrnd(0L,kmon->cash[1]+1);
     }
     if (kmon->cash[2] > 0) {
          newmon.cash[2]=lngrnd(0L,kmon->cash[2]+1);
     }
     if (kmon->cash[3] > 0) {
          newmon.cash[3]=lngrnd(0L,kmon->cash[3]+1);
     }
     if (kmon->cash[4] > 0) {
          newmon.cash[4]=lngrnd(0L,kmon->cash[4]+1);
     }
     /* nobody hunts it yet, no spells on it, it follows nobody */
     for (j=0 ; j < NHUNTERS ; j++) {
          newmon.hunters[j]=0L;
     }
     for (j=0 ; j < NMONSPELLS ; j++) {
          newmon.spells[j]=newmon.spellvals[j]=newmon.spelldurs[j]=0;
     }
     /*
     The original's literal is "\0" (two zero bytes at ds40:013B), not
     "": the compiler would merge "" into the end of an earlier string,
     and the data segment shows it did not.
     */
     strcpy(newmon.following,"\0");
     /* the worn item and weapon always come along */
     newmon.wornitem=kmon->wornitem;
     newmon.weapon=kmon->weapon;
     /*
     Carried items: each by its percent chance; a limited monster that has
     never been killed carries all of them.  An item is only given when
     its record exists and add_logical_to_monster() accepts it (limited
     items have to be available).
     */
     for (j=0 ; j < NMONITEMS ; j++) {
          struct item *itm;

#ifdef GCWINNT
          if (kmon->items[j] != 0) {
               if ((kmon->maxalive != 0 && kmon->killdate == 0)
               || genrdn(1,100) <= kmon->itempcts[j]) {
                    itm=get_item_data(kmon->items[j]);
                    if (itm != NULL && add_logical_to_monster(itm,newmon.number)) {
                         newmon.items[j]=kmon->items[j];
                         newmon.itemuses[j]=kmon->itemuses[j];
                    }
                    else {
                         newmon.items[j]=0L;
                         newmon.itemuses[j]=0;
                    }
#else
          if (kmon->items[j] != 0
           && ((kmon->maxalive != 0 && kmon->killdate == 0)
            || genrdn(1,100) <= kmon->itempcts[j])) {
               itm=get_item_data(kmon->items[j]);
               if (itm != NULL && add_logical_to_monster(itm,newmon.number)) {
                    newmon.items[j]=kmon->items[j];
                    newmon.itemuses[j]=kmon->itemuses[j];
#endif
               }
               else {
                    newmon.items[j]=0L;
                    newmon.itemuses[j]=0;
               }
          }
          else {
               newmon.items[j]=0L;
               newmon.itemuses[j]=0;
          }
     }
     newmon.dirty=0;
     /* summoned for a player: it follows him, as a friend if allied */
     if (owner != -1) {
          name=get_user_name(owner);
          if (name != NULL) {
               strcpy(newmon.following,name);
               newmon.friendly=ally;
          }
     }
     /* its name: from the known monster's name list, or the plain name */
     if (kmon->namelist != 0) {
          name=get_random_name(kmon->namelist,kmon->name);
          if (name != NULL) {
               strncpy(newmon.name,name,sizeof(newmon.name)-1);
               newmon.name[sizeof(newmon.name)-1]='\0';
          }
     }
     else {
          strcpy(newmon.name,kmon->name);
     }
#ifdef GCWINNT
     /*
     Store the record in WCCACMSR.  dfaInsertDup() returns 0 when the number is
     already taken; then a new number is tried, up to four more times,
     and the clash is logged with the name of the monster that holds the
     number.
     */
     dfaSetBlk(acmonbb);
     rc=dfaInsertDup(&newmon);
#else
     /*
     Store the record in WCCACMSR.  dinsbtv() returns 0 when the number is
     already taken; then a new number is tried, up to four more times,
     and the clash is logged with the name of the monster that holds the
     number.
     */
     setbtv(acmonbb);
     rc=dinsbtv(&newmon);
#endif
     k=0;
     while (rc == 0 && k <= 3) {
          newmon.number=get_unique_active_monster_number();
#ifdef GCWINNT
          MMLog("Failed to insert monster %lu (%s) Pass %s\n",newmon.number,
                newmon.name,spr("%d",k));
          if (dfaAcqEQ(&oldmon,&newmon.number,0)) {
#else
          mmlog("Failed to insert monster %lu (%s) Pass %s\n",newmon.number,
                newmon.name,spr("%d",k));
          if (acqbtv(&oldmon,&newmon.number,0)) {
#endif
               /* find the known monster of the record in the way */
#ifdef GCWINNT
               dfaSetBlk(knmonbb);
               if (dfaAcqEQ(&oldkmon,&oldmon.knownnum,0)) {
#else
               setbtv(knmonbb);
               if (acqbtv(&oldkmon,&oldmon.knownnum,0)) {
#endif
                    /*
                    (sic) The two arguments are swapped: the line prints
                    the known-monster number first and the monster's name
                    where the number belongs.
                    */
#ifdef GCWINNT
                    MMLog("\t\t%s currently owns Active Number %s\n",
                          spr("%lu",oldkmon.number),oldkmon.name);
#else
                    mmlog("\t\t%s currently owns Active Number %s\n",
                          spr("%lu",oldkmon.number),oldkmon.name);
#endif
               }
               else {
#ifdef GCWINNT
                    MMLog("\t\t(%s) Not found in Known Dat\n",
                          spr("%lu",oldmon.knownnum));
#else
                    mmlog("\t\t(%s) Not found in Known Dat\n",
                          spr("%lu",oldmon.knownnum));
#endif
               }
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
          }
          k++;
#ifdef GCWINNT
          rc=dfaInsertDup(&newmon);
#else
          rc=dinsbtv(&newmon);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /* still no free number: report it (no user involved, -1) and give up */
     if (rc == 0) {
          internal_error("Failedtoinsertmonster",-1);
          return(0L);
     }
     /* put it into the room and update the room's counters */
     if (add_monster_to_room(rm,roomno,mapno,newmon.number) != -1) {
          if (rm->specmon == newmon.knownnum) {
               /* the room's specific monster is now alive */
               rm->flags|=RF_SPECALIVE;
          }
          else {
               /*
               (sic) crm is only set when the room had a controlling room
               above; otherwise this tests an uninitialised local.
               */
               if (crm != NULL) {
                    crm=get_room_data(rm->ctlroom,mapno);
                    if (crm != NULL) {
                         crm->areacount++;
                         crm->changed=1;
                    }
                    rm=get_room_data(roomno,mapno);
               }
               rm->nummonsters++;
          }
          rm->changed=1;
     }
     else {
          /* the cleanup will repair the room lists */
#ifdef GCWINNT
          MMLog("Failed to add monster to room - will recover at cleanup");
#else
          mmlog("Failed to add monster to room - will recover at cleanup");
#endif
          needrecov=1;
          return(0L);
     }
     /*
     Choose the direction it seems to arrive from.  Only the eight
     compass exits (not up or down) of normal type count.  The first one
     found is taken, and each later one replaces it on a roll of 6-9 out
     of the 1-9 that genrdn(1,10) gives (4 chances in 9).  With no such
     exit it comes "from nowhere".
     */
     dir=-1;
     for (k=0 ; k < DIR_UP ; k++) {
#ifdef GCWINNT
          if (rm->exits[k] != 0 && rm->exittypes[k] == EXIT_NORMAL) {
               if (dir != -1 && genrdn(1,10) > 5) {
                    dir=k;
               }
               else if (dir == -1) {
                    dir=k;
               }
#else
          if (rm->exits[k] != 0 && rm->exittypes[k] == EXIT_NORMAL
           && ((dir != -1 && genrdn(1,10) > 5) || dir == -1)) {
               dir=k;
#endif
          }
     }
     /* announce the arrival to the room */
     prf(ANSI_CLRLINE ANSI_YELLOW);
     if (kmon->arrivemsg != 0) {
          /* the known monster has its own arrival message (WCCMSG) */
          msg=get_message_data(kmon->arrivemsg);
          if (msg != NULL && msg->msgs[0][0] != '\0') {
               /*
               Open question: with a random name the message gets the
               name first and the direction second; without one, the
               direction first and the name second.  The DLL alone does
               not show which order the message texts expect.
               */
               if (kmon->namelist != 0) {
                    if (dir == -1) {
                         prf(msg->msgs[0],spr("%s%s",newmon.name,ANSI_GREEN),
                             "nowhere");
                    }
                    else {
                         prf(msg->msgs[0],spr("%s%s",newmon.name,ANSI_GREEN),
                             spr("the %s",dirnames[dir]));
                    }
               }
               else if (dir == -1) {
                    prf(msg->msgs[0],"nowhere",newmon.name);
               }
               else {
                    prf(msg->msgs[0],spr("the %s",dirnames[dir]),newmon.name);
               }
               prf("\r");
          }
          else if (msg == NULL) {
               /* the message record is missing: a standard line */
               if (dir == -1) {
                    prf("%s%s moves into the room from nowhere.\r",
                        newmon.name,ANSI_GREEN);
               }
               else {
                    prf("%s%s moves into the room from the %s.\r",
                        newmon.name,ANSI_GREEN,dirnames[dir]);
               }
          }
     }
     else if (dir == -1) {
          /* no arrival message: the standard line */
          prf("%s%s just arrived from nowhere.\r",newmon.name,ANSI_GREEN);
     }
     else {
          prf("%s%s just arrived from the %s.\r",newmon.name,ANSI_GREEN,
              dirnames[dir]);
     }
     tell_room(mapno,roomno,-1,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
               TELL_NOCOLOR);
     clrprf();
     /* exit 11 is no real exit, so every neighbouring room hears it */
     display_entry_movement(NOEXIT,roomno,mapno);
     /* cast the known monster's creation spell, if it has one */
     if (kmon->createspell != 0) {
          {
               struct actmon *mon;

               mon=get_monster_data(newmon.number);
               if (mon != NULL) {
                    monster_cast_spell_by_number(kmon->createspell,1,kmon,mon,
                                                 -1,NULL);
               }
          }
     }
     return(newmon.number);
}

/*
Finishes off an active monster whose hit points have run out.  Called by
the combat code (LJNCOMBT), the spell code (LJNSPELL), the background
monster update (LJNBKGND) and LJNBUFF's start-up clean-up, with usrnum
the player who struck the last blow, or a negative number when no player
did.

In order it:
  - fixes up the room where the monster was generated: a room's specific
    monster is no longer alive, or else the room's count of generated
    monsters goes down and the regeneration clock restarts, and the
    controlling room's area count goes down too;
  - restarts the regeneration clock of the room it died in and takes it
    out of that room's monster list;
  - drops the coins it carried on the floor and tells the killer (with
    no killer the coin lines are thrown away);
  - casts the known monster's death spell, shows its death message to
    the room and leaves the items it carried in the room (or, when the
    room is full, in a room nearby: dispose_of_item_in_room());
  - lowers the known monster's alive count and notes the kill time;
  - deletes its WCCACMSR record and puts its active number on the free
    list, so that get_unique_active_monster_number() can reuse it.

Returns 0 when the monster is not dead (or missing), or when the room it
is in cannot be loaded while a player killed it; 1 otherwise.
*/
int EXPORT
check_kill_monster(                /* remove a monster that has died       */
struct actmon *mon,                /*   the active monster                 */
int usrnum)                        /*   killer's channel, <0 none          */
{
     struct room *rm;              /* room being updated                   */
     struct monster *kmon;         /* known monster of the dead one        */
     struct mudmsg *msg;           /* its death message record             */
     struct item *itm;             /* item it carried                      */
     struct amonfree *node;        /* new free-list node                   */
     long num;                     /* its active number                    */
     int i;                        /* loop counter                         */
#ifndef GCWINNT

#endif
     /* nothing to do unless there is a monster and it is really dead */
     if (mon == NULL || mon->hp > 0) {
          return(0);
     }
     /*
     First the room where the monster was generated: its spawn counters
     only go down when one of its own monsters dies.
     */
     rm=get_room_data(mon->genroom,mon->map);
     if (rm != NULL) {
          if (mon->knownnum == rm->specmon) {
               /* the room's own specific monster died: it may come back */
               rm->changed=1;
               rm->flags&=~RF_SPECALIVE;
          }
          else {
               /* one fewer monster generated by this room */
               if (rm->nummonsters > 0) {
                    rm->nummonsters--;
               }
               /*
               Restart the regeneration clock.  lastkill is in minutes of
               the day; a kill before the start-up minute (bootmin) must
               be after midnight, so it is counted as the next day by
               adding 1440 minutes (24 hours).
               */
               rm->lastkill=dos_time_to_minutes(now());
               if (rm->lastkill < bootmin) {
                    rm->lastkill+=MINSPERDAY;
               }
               rm->changed=1;
               /*
               Rooms grouped under a controlling room share an area
               monster count, which is kept in the controlling room.
               */
               if (rm->ctlroom != 0) {
                    if (rm->roomnum == rm->ctlroom) {
                         /* this room is the controlling room itself */
                         if (rm->areacount > 0) {
                              rm->areacount--;
                              rm->changed=1;
                         }
                    }
                    else {
                         rm=get_room_data(rm->ctlroom,mon->map);
                         if (rm != NULL && rm->areacount > 0) {
                              rm->changed=1;
                              rm->areacount--;
                         }
                    }
               }
          }
     }
     /* now the room where the monster died */
     rm=get_room_data(mon->room,mon->map);
     if (rm != NULL) {
          /* restart its regeneration clock as above */
          rm->changed=1;
          rm->lastkill=dos_time_to_minutes(now());
          if (rm->lastkill < bootmin) {
               rm->lastkill+=MINSPERDAY;
          }
          /* and take the monster out of the room's monster list */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] == mon->number) {
                    rm->monsters[i]=0;
               }
          }
     }
     else if (usrnum >= 0) {
          /* a player killed it in a room that cannot be loaded */
          return(0);
     }
     /*
     Drop the monster's coins on the room floor, one currency at a time,
     and build the message for the room in the prf() buffer.
     */
     if (rm != NULL) {
          prf(ANSI_CLRLINE);
          if (mon->cash[0] > 0) {
               rm->changed=1;
               rm->runic+=mon->cash[0];
               /* the top currency's name is configurable (usrcurnm) */
               prf("%s %s drop to the ground.\r",l2as(mon->cash[0]),usrcurnm);
          }
          if (mon->cash[1] > 0) {
               rm->changed=1;
               rm->platinum+=mon->cash[1];
               prf("%s platinum drop to the ground.\r",l2as(mon->cash[1]));
          }
          if (mon->cash[2] > 0) {
               rm->changed=1;
               rm->gold+=mon->cash[2];
               prf("%s gold drop to the ground.\r",l2as(mon->cash[2]));
          }
          if (mon->cash[3] > 0) {
               rm->changed=1;
               rm->silver+=mon->cash[3];
               prf("%s silver drop to the ground.\r",l2as(mon->cash[3]));
          }
          if (mon->cash[4] > 0) {
               rm->changed=1;
               rm->copper+=mon->cash[4];
               prf("%s copper drop to the ground.\r",l2as(mon->cash[4]));
          }
     }
     /* the killer sees the coin lines; with no killer they are dropped */
     if (usrnum >= 0) {
          tell_user(usrnum);
     }
     else {
          clrprf();
     }
     /* what the known-monster record says happens when one dies */
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon != NULL) {
          /*
          a death spell goes off at level 1, cast by the dying monster
          at no player in particular (-1, no player record)
          */
          if (kmon->deathspell != 0) {
               monster_cast_spell_by_number(kmon->deathspell,1,kmon,mon,-1,
                                            NULL);
          }
          /* show the death message (WCCMSG text for the room) to all */
          if (kmon->deathmsg != 0) {
               msg=get_message_data(kmon->deathmsg);
               if (msg != NULL) {
                    prf(ANSI_CLRLINE);
                    prf("%s\r",msg->msgs[2]);
                    tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          /*
          The items the monster carried: each one is released by
          remove_logical_from_monster() (which deletes a limited item's
          owner record) and left in the room, or nearby when the room is
          full, with its remaining uses.
          */
          for (i=0 ; i < NMONITEMS ; i++) {
               if (mon->items[i] != 0) {
                    itm=get_item_data(mon->items[i]);
                    if (itm != NULL
                     && remove_logical_from_monster(itm,mon->number)) {
                         dispose_of_item_in_room(mon->room,mon->map,
                                                 mon->items[i],
                                                 mon->itemuses[i]);
                    }
               }
          }
          /* one fewer of this kind alive; note when it was last killed */
          if (kmon->curalive > 0) {
               kmon->dirty=1;
               kmon->curalive--;
               kmon->killdate=today();
               kmon->killtime=now();
          }
     }
     /*
     Active number 65535 (NOACTNUM) marks a freed cache slot
     (delete_monster(), LJNBUFF) rather than a real record: there is
     nothing to delete or free (inferred).
     */
     num=mon->number;
#ifdef GCWINNT
     if (num != NOACTNUM) {
          /* delete the record (0 = deleted); a number not found is not freed */
          if (delete_monster(mon->number) == 0) {
               /*
               Put the freed number at the head of the free list.  If no node can
               be allocated the sysop is warned on the console; the code then goes
               on to use the NULL node anyway (sic: original has no return here).
               */
               node=(struct amonfree *)alczer(sizeof(struct amonfree));
               if (node == NULL) {
                    shocst("MajorMud - Warning unable to create node",
                           spr("Please reset your %s","WCCACMS2.DAT"));
               }
               node->next=NULL;
               node->prev=NULL;
               node->number=num;
               if (freehead == NULL) {
                    /* the list was empty: the node is both head and tail */
                    freehead=node;
                                        freetail=freehead;
                                   }
                                   else {
                                        freehead->prev=node;
                                        node->next=freehead;
                    freehead=node;
               }
          }
#else
     if (num == NOACTNUM) {
          return(1);
     }
     /* delete the record (0 = deleted); a number not found is not freed */
     if (delete_monster(mon->number) != 0) {
          return(1);
     }
     /*
     Put the freed number at the head of the free list.  If no node can
     be allocated the sysop is warned on the console; the code then goes
     on to use the NULL node anyway (sic: original has no return here).
     */
     node=(struct amonfree *)alczer(sizeof(struct amonfree));
     if (node == NULL) {
          shocst("MajorMud - Warning unable to create node",
                 spr("Please reset your %s","WCCACMSR.DAT"));
     }
     node->next=NULL;
     node->prev=NULL;
     node->number=num;
     if (freehead == NULL) {
          /* the list was empty: the node is both head and tail */
          freehead=node;
          freetail=node;
     }
     else {
          /* link it in front of the old head */
          freehead->prev=node;
          node->next=freehead;
          freehead=node;
#endif
     }
     return(1);
}

#ifdef GCWINNT
/*
Moves an active monster one room through the exit in direction dir.
Called by the background monster updates (LJNBKGND:
medium_update_monster, fast_update_monster and do_monster_combat), by
perform_routine_spell_monster_upkeep (LJNSPELL), run_room_exit_action
(LJNSUPP) and handle_following_monsters (this file, 8:6339), and by
itself to take a group leader's followers along.  usrnum is the
channel of a player who caused the move (that player gets his own copy
of the arrival message), or -1; follow is nonzero when the monster
moves because its leader moved.

The monster stays where it is when:
  - it is held (Hold person) or, half of the time, slowed (Slowness);
  - it is knocked down: it loses one of its knocked-down rounds instead;
  - it is a group member moving on its own while a leader of its group
    is in the room (for a leader: a leader of higher level), because
    the members move only with their leader;
  - it is stationary, there is no exit that way, or the target room's
    monster group does not admit it (Angel, Quest and Guard monsters
    have their own rules below);
  - the exit is of a kind monsters cannot pass (closed doors and gates,
    locked doors, spell, item, toll, hidden, map-change and remote
    exits).
Trap and Spell Trap exits hurt the monster on the way through.

When the move works, the room it left and the room it entered are told
("just left to the ...", "moves into the room from the ..."), the rooms
next door hear movement, and a group leader takes up to maxfollow
members of its group along.

Returns 1 if the monster moved, 0 if it did not, 2 if there is no such
active monster.

Maintenance note: the block-local declarations (isleader; fromrm and
torm; cnt) are not just style.  The original's stack frame puts isleader
at the same place as fromrm, which only sibling blocks give (8:1BB4 and
8:1D36 both use the bytes at bp-0x23).  Keep them where they are.
*/
#else
/*
Moves an active monster one room through the exit in direction dir.
Called by the background monster updates (LJNBKGND:
medium_update_monster, fast_update_monster and do_monster_combat), by
perform_routine_spell_monster_up (LJNSPELL), run_room_exit_action
(LJNSUPP) and handle_following_monsters (this file, 8:6339), and by
itself to take a group leader's followers along.  usrnum is the
channel of a player who caused the move (that player gets his own copy
of the arrival message), or -1; follow is nonzero when the monster
moves because its leader moved.

The monster stays where it is when:
  - it is held (Hold person) or, half of the time, slowed (Slowness);
  - it is knocked down: it loses one of its knocked-down rounds instead;
  - it is a group member moving on its own while a leader of its group
    is in the room (for a leader: a leader of higher level), because
    the members move only with their leader;
  - it is stationary, there is no exit that way, or the target room's
    monster group does not admit it (Angel, Quest and Guard monsters
    have their own rules below);
  - the exit is of a kind monsters cannot pass (closed doors and gates,
    locked doors, spell, item, toll, hidden, map-change and remote
    exits).
Trap and Spell Trap exits hurt the monster on the way through.

When the move works, the room it left and the room it entered are told
("just left to the ...", "moves into the room from the ..."), the rooms
next door hear movement, and a group leader takes up to maxfollow
members of its group along.

Returns 1 if the monster moved, 0 if it did not, 2 if there is no such
active monster.

Maintenance note: the block-local declarations (isleader; fromrm and
torm; cnt) are not just style.  The original's stack frame puts isleader
at the same place as fromrm, which only sibling blocks give (8:1BB4 and
8:1D36 both use the bytes at bp-0x23).  Keep them where they are.
*/
#endif
char EXPORT
move_monster(                      /* move a monster through an exit       */
long monnum,                       /*   active monster number              */
int dir,                           /*   direction, DIR_                    */
int usrnum,                        /*   player who caused it, -1 none      */
char follow)                       /*   moving after its group leader      */
{
     long toroom;                  /* room the exit leads to               */
     char rc;                      /* result: 0 stayed, 1 moved, 2 none    */
     int i;                        /* loop counter                         */
     struct room *rm;              /* room scanned for group members       */
     struct monster *kmon;         /* known monster (reused, see sic)      */
#ifdef GCWINNT
     USHORT group;                    /* its group number                     */
#else
     int group;                    /* its group number                     */
#endif
     unsigned long level;          /* its level                            */
     long roomnum;                 /* room it started in                   */
     long mapnum;                  /* map of that room                     */
     struct actmon *mon;           /* the active monster                   */

     rc=0;
     mon=get_monster_data(monnum);
     if (mon != NULL) {
          kmon=get_known_monster_data(mon->knownnum);
          if (kmon == NULL) {
               return(rc);
          }
          /* a held monster cannot move at all, a slowed one half the time */
          if (monster_has_ability(ABL_HOLDPERSON,0,mon,kmon)) {
               return(rc);
          }
          if (monster_has_ability(ABL_SLOWNESS,0,mon,kmon)
           && genrdn(0,100) < 50) {
               return(rc);
          }
          /* knocked down: spend this turn getting up instead */
          if (mon->flags&AMF_DOWN) {
               mon->downrounds--;
               if (mon->downrounds <= 0) {
                    mon->flags&=~AMF_DOWN;
               }
               mon->dirty=1;
               return(rc);
          }
          /* remember where it starts, for the followers further down */
          roomnum=mon->room;
          mapnum=mon->map;
          /*
          A group member moving on its own: if a leader of the same group
          (known-monster group number) is in the room, it waits for the
          leader instead.  A leader also stays put while a leader of its
          group with a higher level is here.
          */
          if (!follow && (mon->grouprole == FOLLOW_FOLLOWER
                       || mon->grouprole == FOLLOW_LEADER)) {
               char isleader;

               /* 1 for a leader (the ?: form gives the original's code) */
               isleader=(mon->grouprole == FOLLOW_LEADER) ? 1 : 0;
               group=kmon->group;
               level=kmon->level;
               rm=get_room_data(roomnum,mapnum);
               if (rm == NULL) {
                    return(rc);
               }
               for (i=0 ; i < NROOMMONS ; i++) {
                    if (rm->monsters[i] != 0 && rm->monsters[i] != monnum) {
                         mon=get_monster_data(rm->monsters[i]);
                         if (mon != NULL && mon->grouprole == FOLLOW_LEADER) {
#ifdef GCWINNT
                              if (!isleader || level < mon->level) {
#else
                              if (!isleader || mon->level > level) {
#endif
                                   kmon=get_known_monster_data(mon->knownnum);
                                   if (kmon != NULL && kmon->group == group) {
                                        return(rc);
                                   }
                              }
                         }
                    }
               }
               /* the loop used mon and kmon: load our monster again */
               mon=get_monster_data(monnum);
               if (mon == NULL) {
                    return(rc);
               }
               kmon=get_known_monster_data(mon->knownnum);
               if (kmon == NULL) {
                    return(rc);
               }
          }
          /*
          Stationary monsters never move.  Everything below works
          with the room the monster is in and the room the exit
          leads to.
          */
          if (mon->grouprole != FOLLOW_STATIONARY) {
               struct room *fromrm;
               struct room *torm;

               /* find the room on the other side of the exit */
               fromrm=get_room_data(mon->room,mon->map);
#ifdef GCWINNT
               if (fromrm != NULL && fromrm->exits[dir] != 0) {
                    toroom=fromrm->exits[dir];
                    torm=get_room_data(toroom,mon->map);
                    if (torm != NULL
                     && (torm->mongroup == mon->montype
                     || (mon->montype == MTYPE_ANGEL
                     && (!torm->flags&RF_PROTECTED)
                     && torm->type != ROOM_COLLISEUM)
                     || mon->montype == MTYPE_QUEST
                     || (mon->montype == MTYPE_GUARD
                     && (torm->flags&RF_PATROL)
                     && fromrm->exittypes[dir] != EXIT_BLOCKGUARD))) {
                         switch (fromrm->exittypes[dir]) {
                         case EXIT_TRAP:
                              /*
                              A trap hurts the monster when its trap kind (exitpar2s)
                              is 0, 2 or 3 (the kinds that affect monsters, inferred):
                              genrdn() picks the damage from half the trap's damage
                              value (exitpar1s) up to the whole value (the top end
                              of genrdn()'s range is excluded, hence the +1).  Hit
                              points may go below zero here.
                              */
                              switch (fromrm->exitpar2s[dir]) {
                              case 0:
                              case 2:
                              case 3:
                                   mon->hp-=genrdn(fromrm->exitpar1s[dir]/2,
                                                   fromrm->exitpar1s[dir]+1);
                                   break;
                              }
                              break;
                         case EXIT_SPELLTRAP:
                              /* the same damage, but hit points stop at zero */
                              switch (fromrm->exitpar2s[dir]) {
                              case 0:
                              case 2:
                              case 3:
                                   mon->hp-=genrdn(fromrm->exitpar1s[dir]/2,
                                                   fromrm->exitpar1s[dir]+1);
                                   if (mon->hp < 0) {
                                        mon->hp=0;
                                   }
                                   break;
                              }
                              break;
                         case EXIT_KEY:
                              /* a locked door (exitpar2s set): only Quest monsters */
                              if (fromrm->exitpar2s[dir] != 0
                               && mon->montype != MTYPE_QUEST) {
#else
               if (fromrm == NULL) {
                    return(rc);
               }
               if (fromrm->exits[dir] == 0) {
                    return(rc);
               }
               toroom=fromrm->exits[dir];
               torm=get_room_data(toroom,mon->map);
               if (torm == NULL) {
                    return(rc);
               }
               /*
               Monsters keep to the rooms whose monster group matches their
               type.  The exceptions: an Angel may go anywhere except into
               a Colliseum room (the game's spelling) and, as written,
               only into rooms without any flags; a Quest monster goes
               anywhere; and a Guard patrols rooms flagged RF_PATROL but
               never passes a Block Guard exit.
               */
               if (torm->mongroup != mon->montype) {
                    /*
                    (sic) !torm->flags&RF_PROTECTED is (!torm->flags)&1:
                    true only when the room has no flags at all; it was
                    evidently meant as !(torm->flags&RF_PROTECTED)
                    */
                    if (mon->montype != MTYPE_ANGEL
                     || !(!torm->flags&RF_PROTECTED)
                     || torm->type == ROOM_COLLISEUM) {
                         if (mon->montype != MTYPE_QUEST) {
                              if (mon->montype != MTYPE_GUARD) {
#endif
                                   return(rc);
                              }
#ifdef GCWINNT
                              break;
                         case EXIT_GATE:
                              /*
                              a closed gate (exitpar1s set): only Guard and Quest
                              monsters go through
                              */
                              if (fromrm->exitpar1s[dir] != 0
                               && mon->montype != MTYPE_GUARD
                               && mon->montype != MTYPE_QUEST) {
#else
                              if (!(torm->flags&RF_PATROL)) {
#endif
                                   return(rc);
                              }
#ifdef GCWINNT
                              break;
                         case EXIT_DOOR:
                              /* a closed door: the same as a closed gate */
                              if (fromrm->exitpar1s[dir] != 0
                               && mon->montype != MTYPE_GUARD
                               && mon->montype != MTYPE_QUEST) {
#else
                              if (fromrm->exittypes[dir] == EXIT_BLOCKGUARD) {
#endif
                                   return(rc);
                              }
#ifdef GCWINNT
                              break;
                         case EXIT_TIMED:
                              break;
                         case EXIT_SPELL:
                         case EXIT_ITEM:
                         case EXIT_TOLL:
                         case EXIT_HIDDEN:
                         case EXIT_MAPCHANGE:
                         case EXIT_REMOTE:
                              /*
                              exits that need a spell, an item, money, searching or
                              an action: monsters never use them
                              */
                              return(rc);
#endif
                         }
#ifdef GCWINNT
                         /* the move itself: note the direction, change rooms */
                         mon->dirty=1;
                         mon->lastdir=dir;
                         if (take_monster_from_room(fromrm,mon->room,mon->map,
                                                    monnum) != -1) {
                              if (add_monster_to_room(torm,toroom,mon->map,
                                                      monnum) != -1) {
                                   rc=1;
                                   /*
                                   tell the room it left, except the player who
                                   caused it (yellow name, green text)
                                   */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   if (dir == DIR_UP) {
                                        prf("%s%s just left upwards.\r",mon->name,
                                            ANSI_GREEN);
                                   }
                                   else if (dir == DIR_DOWN) {
                                        prf("%s%s just left downwards.\r",mon->name,
                                            ANSI_GREEN);
                                   }
                                   else {
                                        prf("%s%s just left to the %s.\r",mon->name,
                                            ANSI_GREEN,dirnames[dir]);
                                   }
                                   tell_room(mon->map,mon->room,usrnum,-1,TRN_ALWAYS,
                                             TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                                   /*
                                   Into the new room: the trail of rooms passed moves
                                   down one place (the oldest drops off) and the new
                                   room becomes trail[0].
                                   */
                                   mon->room=toroom;
                                   movmem(&mon->trail[0],&mon->trail[1],
                                          (NAMTRAIL-1)*sizeof(long));
                                   mon->trail[0]=mon->room;
                                   /* tell the new room where it came from (revdir[]) */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   if (revdir[dir] == DIR_UP) {
                                        prf("%s%s moves into the room from above.\r",
                                            mon->name,ANSI_GREEN);
                                   }
                                   else if (revdir[dir] == DIR_DOWN) {
                                        prf("%s%s moves into the room from below.\r",
                                            mon->name,ANSI_GREEN);
                                   }
                                   else {
                                        prf("%s%s moves into the room from the %s.\r",
                                            mon->name,ANSI_GREEN,dirnames[revdir[dir]]);
                                   }
                                   if (usrnum != -1) {
                                        /*
                                        The player who caused the move gets the message
                                        just built; everyone else in the room gets it
                                        again from a second copy of the text, which
                                        (sic) leaves out the word "room" in "moves into
                                        the from the ...".
                                        */
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE ANSI_YELLOW);
                                        if (revdir[dir] == DIR_UP) {
                                             prf("%s%s moves into the room from "
                                                 "above.\r",mon->name,ANSI_GREEN);
                                        }
                                        else if (revdir[dir] == DIR_DOWN) {
                                             prf("%s%s moves into the room from "
                                                 "below.\r",mon->name,ANSI_GREEN);
                                        }
                                        else {
                                             prf("%s%s moves into the from the %s.\r",
                                                 mon->name,ANSI_GREEN,
                                                 dirnames[revdir[dir]]);
                                        }
                                        tell_room(mon->map,mon->room,usrnum,-1,
                                                  TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                                  TELL_NOCOLOR);
                                   }
                                   else {
                                        tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,
                                                  TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   /* the rooms next door hear movement */
                                   display_entry_movement(revdir[dir],toroom,
                                                          fromrm->mapnum);
#else
                    }
               }
               /* now the kind of exit: can a monster pass it? */
               switch (fromrm->exittypes[dir]) {
               case EXIT_TRAP:
                    /*
                    A trap hurts the monster when its trap kind (exitpar2s)
                    is 0, 2 or 3 (the kinds that affect monsters, inferred):
                    genrdn() picks the damage from half the trap's damage
                    value (exitpar1s) up to the whole value (the top end
                    of genrdn()'s range is excluded, hence the +1).  Hit
                    points may go below zero here.
                    */
                    switch (fromrm->exitpar2s[dir]) {
                    case 0:
                    case 2:
                    case 3:
                         mon->hp-=genrdn(fromrm->exitpar1s[dir]/2,
                                         fromrm->exitpar1s[dir]+1);
                         break;
                    }
                    break;
               case EXIT_SPELLTRAP:
                    /* the same damage, but hit points stop at zero */
                    switch (fromrm->exitpar2s[dir]) {
                    case 0:
                    case 2:
                    case 3:
                         mon->hp-=genrdn(fromrm->exitpar1s[dir]/2,
                                         fromrm->exitpar1s[dir]+1);
                         if (mon->hp < 0) {
                              mon->hp=0;
                         }
                         break;
                    }
                    break;
               case EXIT_KEY:
                    /* a locked door (exitpar2s set): only Quest monsters */
                    if (fromrm->exitpar2s[dir] != 0
                     && mon->montype != MTYPE_QUEST) {
                         return(rc);
                    }
                    break;
               case EXIT_GATE:
                    /*
                    a closed gate (exitpar1s set): only Guard and Quest
                    monsters go through
                    */
                    if (fromrm->exitpar1s[dir] != 0
                     && mon->montype != MTYPE_GUARD
                     && mon->montype != MTYPE_QUEST) {
                         return(rc);
                    }
                    break;
               case EXIT_DOOR:
                    /* a closed door: the same as a closed gate */
                    if (fromrm->exitpar1s[dir] != 0
                     && mon->montype != MTYPE_GUARD
                     && mon->montype != MTYPE_QUEST) {
                         return(rc);
                    }
                    break;
               case EXIT_SPELL:
               case EXIT_ITEM:
               case EXIT_TOLL:
               case EXIT_HIDDEN:
               case EXIT_MAPCHANGE:
               case EXIT_REMOTE:
                    /*
                    exits that need a spell, an item, money, searching or
                    an action: monsters never use them
                    */
                    return(rc);
               }
               /* the move itself: note the direction, change rooms */
               mon->dirty=1;
               mon->lastdir=dir;
               if (take_monster_from_room(fromrm,mon->room,mon->map,
                                          monnum) != -1) {
                    if (add_monster_to_room(torm,toroom,mon->map,
                                            monnum) != -1) {
                         rc=1;
                         /*
                         tell the room it left, except the player who
                         caused it (yellow name, green text)
                         */
                         prf(ANSI_CLRLINE ANSI_YELLOW);
                         if (dir == DIR_UP) {
                              prf("%s%s just left upwards.\r",mon->name,
                                  ANSI_GREEN);
                         }
                         else if (dir == DIR_DOWN) {
                              prf("%s%s just left downwards.\r",mon->name,
                                  ANSI_GREEN);
                         }
                         else {
                              prf("%s%s just left to the %s.\r",mon->name,
                                  ANSI_GREEN,dirnames[dir]);
                         }
                         tell_room(mon->map,mon->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         /*
                         Into the new room: the trail of rooms passed moves
                         down one place (the oldest drops off) and the new
                         room becomes trail[0].
                         */
                         mon->room=toroom;
                         movmem(&mon->trail[0],&mon->trail[1],
                                (NAMTRAIL-1)*sizeof(long));
                         mon->trail[0]=mon->room;
                         /* tell the new room where it came from (revdir[]) */
                         prf(ANSI_CLRLINE ANSI_YELLOW);
                         if (revdir[dir] == DIR_UP) {
                              prf("%s%s moves into the room from above.\r",
                                  mon->name,ANSI_GREEN);
                         }
                         else if (revdir[dir] == DIR_DOWN) {
                              prf("%s%s moves into the room from below.\r",
                                  mon->name,ANSI_GREEN);
                         }
                         else {
                              prf("%s%s moves into the room from the %s.\r",
                                  mon->name,ANSI_GREEN,dirnames[revdir[dir]]);
                         }
                         if (usrnum != -1) {
                              /*
                              The player who caused the move gets the message
                              just built; everyone else in the room gets it
                              again from a second copy of the text, which
                              (sic) leaves out the word "room" in "moves into
                              the from the ...".
                              */
                              tell_user(usrnum);
                              prf(ANSI_CLRLINE ANSI_YELLOW);
                              if (revdir[dir] == DIR_UP) {
                                   prf("%s%s moves into the room from "
                                       "above.\r",mon->name,ANSI_GREEN);
                              }
                              else if (revdir[dir] == DIR_DOWN) {
                                   prf("%s%s moves into the room from "
                                       "below.\r",mon->name,ANSI_GREEN);
#endif
                              }
                              else {
#ifdef GCWINNT
                                   /*
                                   it could not be added to the new room (full,
                                   inferred): put it back where it was
                                   */
                                   add_monster_to_room(fromrm,mon->room,mon->map,monnum);
#else
                                   prf("%s%s moves into the from the %s.\r",
                                       mon->name,ANSI_GREEN,
                                       dirnames[revdir[dir]]);
#endif
                              }
#ifndef GCWINNT
                              tell_room(mon->map,mon->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
#endif
                         }
#ifdef GCWINNT
                         /*
                         A group leader that moved on its own takes its followers along:
                         members of the same group in the room it left, and leaders of
                         that group with a lower level, up to maxfollow of them.
                         */
                         if (rc && !follow && mon->grouprole == FOLLOW_LEADER) {
                              int cnt;
#else
                         else {
                              tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,
                                        TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         }
                         /* the rooms next door hear movement */
                         display_entry_movement(revdir[dir],toroom,
                                                fromrm->mapnum);
                    }
                    else {
                         /*
                         it could not be added to the new room (full,
                         inferred): put it back where it was
                         */
                         add_monster_to_room(fromrm,mon->room,mon->map,monnum);
                    }
               }
               /*
               A group leader that moved on its own takes its followers along:
               members of the same group in the room it left, and leaders of
               that group with a lower level, up to maxfollow of them.
               */
               if (rc && !follow && mon->grouprole == FOLLOW_LEADER) {
                    int cnt;
#endif

#ifdef GCWINNT
                              cnt=0;
                              group=kmon->group;
                              level=kmon->level;
                              rm=get_room_data(roomnum,mapnum);
                              if (rm == NULL) {
                                   return(rc);
                              }
                              /*
                              (sic) kmon is reused for each follower below, so from the
                              first follower on the maxfollow limit is the follower's,
                              not the leader's.
                              */
                              for (i=0 ; i < NROOMMONS && cnt < kmon->maxfollow ; i++) {
                                   if (rm->monsters[i] != 0) {
                                        mon=get_monster_data(rm->monsters[i]);
                                        if (mon != NULL
                                         && (mon->grouprole == FOLLOW_FOLLOWER
                                          || (mon->grouprole == FOLLOW_LEADER
                                           && mon->level < level))) {
                                             kmon=get_known_monster_data(mon->knownnum);
                                             if (kmon != NULL && kmon->group == group) {
                                                  cnt++;
                                                  move_monster(mon->number,dir,usrnum,1);
                                                  /* the move changed the room's list */
                                                  rm=get_room_data(roomnum,mapnum);
                                                  if (rm == NULL) {
                                                       return(rc);
                                                  }
                                             }
#else
                    cnt=0;
                    group=kmon->group;
                    level=kmon->level;
                    rm=get_room_data(roomnum,mapnum);
                    if (rm == NULL) {
                         return(rc);
                    }
                    /*
                    (sic) kmon is reused for each follower below, so from the
                    first follower on the maxfollow limit is the follower's,
                    not the leader's.
                    */
                    for (i=0 ; i < NROOMMONS && cnt < kmon->maxfollow ; i++) {
                         if (rm->monsters[i] != 0) {
                              mon=get_monster_data(rm->monsters[i]);
                              if (mon != NULL
                               && (mon->grouprole == FOLLOW_FOLLOWER
                                || (mon->grouprole == FOLLOW_LEADER
                                 && mon->level < level))) {
                                   kmon=get_known_monster_data(mon->knownnum);
                                   if (kmon != NULL && kmon->group == group) {
                                        cnt++;
                                        move_monster(mon->number,dir,usrnum,1);
                                        /* the move changed the room's list */
                                        rm=get_room_data(roomnum,mapnum);
                                        if (rm == NULL) {
                                             return(rc);
#endif
                                        }
                                   }
                              }
                         }
#ifdef GCWINNT
                         return(rc);
#endif
                    }
               }
          }
     }
     else {
          /* no such active monster */
          rc=2;
     }
     return(rc);
}

/*
Shows that a monster's spell worked: to the player it hit (if a player
was hit) and to everyone else in the room.  Called after a successful
cast by monster_add_cast_spell_to_user() below, monster_cast_area(),
monster_cast() and monster_cast_self_spell() (all in this file, near
calls 8:2A1D-8:6991).  tgtname is the target's name as the room sees
it, damage the damage or value of the spell.

The texts come from the spell's WCCMSG record (spell.msgnum): msgs[1]
for the target, msgs[2] for the room, copied into tgtmsg[] and
roommsg[]; without a record the defaults "%s cast %s on you." and "%s
cast %s on %s." are used.  The spell's "Starting Message" ability
(ABL_STARTMSG) names a WCCMSG record shown before them, and its
"Descriptive Message" (ABL_DESCMSG) one whose room line the target sees
after them.

Spells with "alternate messaging" (SPF_ALTMSG) use texts written from
the target's point of view: the target's text gets only the damage, the
room text the target's name, the damage word and two "*" (filling any
further %s, inferred).  Normal texts get the monster's name and the
spell's name first.  The first letter of each line is capitalised.

The WCCMSG texts are used as printf formats, and each one is copied
with "%s\r" into the 80-byte buf.  (sic) A text of 79 characters or
more (a WCCMSG line holds up to 81) overruns buf by up to three bytes.
The texts come from the sysop's message file, not from players, so
this is a robustness defect rather than one players can reach.
*/
void EXPORT
monster_display_spell_success(     /* show a monster's successful cast     */
int usrnum,                        /*   player hit, <0 none                */
struct spell *spell,               /*   the spell                          */
struct actmon *mon,                /*   the casting monster                */
char *tgtname,                     /*   target's name for the room         */
int damage)                        /*   damage or value of the spell       */
{
     struct mudmsg *msg;           /* spell cast-text record               */
     struct mudmsg *startmsg;      /* Starting Message record              */
     long msgnum;                  /* WCCMSG number from an ability        */
     char buf[80];                 /* one line being formatted             */
#ifndef GCWINNT

#endif
     msg=NULL;
     startmsg=NULL;
     /* the spell's own cast texts, if it has a WCCMSG record */
     if (spell->msgnum != 0) {
          msg=get_message_data(spell->msgnum);
          if (msg != NULL) {
               strcpy(tgtmsg,msg->msgs[1]);
               strcpy(roommsg,msg->msgs[2]);
          }
     }
     if (msg != NULL) {
          /* texts copied; msg is reused for the Descriptive Message */
          msg=NULL;
     }
     else {
          /* no record: the plain defaults */
          strcpy(tgtmsg,"%s cast %s on you.");
          strcpy(roommsg,"%s cast %s on %s.");
     }
     /* extra texts named by the spell's abilities (WCCMSG numbers) */
     msgnum=get_spell_ability_value(ABL_DESCMSG,0,spell);
     if (msgnum != 0) {
          msg=get_message_data(msgnum);
     }
     msgnum=get_spell_ability_value(ABL_STARTMSG,0,spell);
     if (msgnum != 0) {
          startmsg=get_message_data(msgnum);
     }
     if (spell->flags&SPF_ALTMSG) {
          /* alternate messaging: first the target player, if any */
          if (usrnum >= 0 && usrnum < nterms) {
               prf(ANSI_CLRLINE ANSI_LTRED);
               if (startmsg != NULL && startmsg->msgs[1][0] != '\0') {
                    prf(startmsg->msgs[1],mon->name);
                    prf("\r");
               }
               /* (tgtmsg is an array, so it is never NULL) */
               if (tgtmsg != NULL && tgtmsg[0] != '\0') {
                    sprintf(buf,"%s\r",tgtmsg);
                    buf[0]=toupper(buf[0]);
                    prf(buf,damage);
               }
               if (msg != NULL && msg->msgs[2][0] != '\0') {
                    prf("%s\r",msg->msgs[2]);
               }
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          /* then the room */
          prf(ANSI_CLRLINE ANSI_LTRED);
          if (startmsg != NULL && startmsg->msgs[2][0] != '\0') {
               prf(startmsg->msgs[2],mon->name,tgtname);
               prf("\r");
          }
          if (roommsg != NULL && roommsg[0] != '\0') {
               /*
               the room line is formatted into recbuf (kernel's
               shared work buffer) before it is shown
               */
               sprintf(buf,"%s\r",roommsg);
               sprintf(recbuf,buf,tgtname,get_damage_descriptor(damage),"*",
                       "*");
               recbuf[0]=toupper(recbuf[0]);
               prf("%s",recbuf);
          }
#ifdef GCWINNT
          /* send the room text to everyone in the room but the target */
          tell_room(mon->map,mon->room,-1,usrnum,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                    TELL_NOCOLOR);
#endif
     }
     else {
          /* normal messaging: first the target player, if any */
          if (usrnum >= 0 && usrnum < nterms) {
               prf(ANSI_CLRLINE ANSI_LTRED);
               if (startmsg != NULL && startmsg->msgs[1][0] != '\0') {
                    prf(startmsg->msgs[1],mon->name);
                    prf("\r");
               }
               if (tgtmsg != NULL && tgtmsg[0] != '\0') {
                    /* "<monster> cast <spell> on you." with the damage */
                    sprintf(buf,"%s\r",tgtmsg);
                    sprintf(recbuf,buf,mon->name,spell->name,damage);
                    recbuf[0]=toupper(recbuf[0]);
                    prf("%s",recbuf);
               }
               if (msg != NULL && msg->msgs[2][0] != '\0') {
                    prf("%s\r",msg->msgs[2]);
               }
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          /* then the room */
          prf(ANSI_CLRLINE ANSI_LTRED);
          if (startmsg != NULL && startmsg->msgs[2][0] != '\0') {
               prf(startmsg->msgs[2],mon->name,tgtname);
               prf("\r");
          }
          if (roommsg != NULL && roommsg[0] != '\0') {
               /* "<monster> cast <spell> on <target>." + damage word */
               sprintf(buf,"%s\r",roommsg);
               sprintf(recbuf,buf,mon->name,spell->name,tgtname,
                       get_damage_descriptor(damage));
               recbuf[0]=toupper(recbuf[0]);
               prf("%s",recbuf);
          }
#ifdef GCWINNT
          tell_room(mon->map,mon->room,-1,usrnum,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                    TELL_NOCOLOR);
#endif
     }
#ifndef GCWINNT
     /* send the room text to everyone in the room but the target */
     tell_room(mon->map,mon->room,-1,usrnum,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
               TELL_NOCOLOR);
#endif
}

#ifdef GCWINNT
/*
Puts a lasting spell cast by a monster on a player: the spell goes into
the player's list of spells in effect (player.spells[], with the value
in spellvals[] and the rounds left in spellrnds[]), and then the
function monster_display_spell_success() shows the cast to the player
and the room.  Called by monster_add_duration_spell_to_room() (8:2DDA) and
monster_cast() (8:4F21-8:5EB8) in this file.

If the spell is already on the player, it is only renewed when extend
is set and the new value is larger (value and rounds are replaced);
otherwise nothing changes.  A new spell takes a free slot (the last free
one found).

Returns the slot used, -2 when the spell was already on the player and
was not renewed, or -1 when the player or spell is missing or all slots
are taken.  The callers in this file treat every negative result as a
refusal.
*/
#else
/*
Puts a lasting spell cast by a monster on a player: the spell goes into
the player's list of spells in effect (player.spells[], with the value
in spellvals[] and the rounds left in spellrnds[]), and then the
function monster_display_spell_success() shows the cast to the player
and the room.  Called by monster_add_duration_spell_to_ro() (8:2DDA) and
monster_cast() (8:4F21-8:5EB8) in this file.

If the spell is already on the player, it is only renewed when extend
is set and the new value is larger (value and rounds are replaced);
otherwise nothing changes.  A new spell takes a free slot (the last free
one found).

Returns the slot used, -2 when the spell was already on the player and
was not renewed, or -1 when the player or spell is missing or all slots
are taken.  The callers in this file treat every negative result as a
refusal.
*/
#endif
int EXPORT
monster_add_cast_spell_to_user(    /* put a monster's spell on a player    */
int usrnum,                        /*   player's channel                   */
int spellnum,                      /*   spell number                       */
int duration,                      /*   rounds it lasts                    */
int effect,                        /*   its value (e.g. damage per round)  */
struct spell *spell,               /*   the spell record                   */
struct actmon *mon,                /*   the casting monster                */
char extend)                       /*   renew it if already in effect      */
{
     int i;
     struct player *plr;           /* the player's record                  */
     int slot;                     /* free slot found, -1 none             */

     /* the player's record; nothing happens without it or the spell */
     plr=get_player(usrnum);
     if (plr != NULL && spell != NULL) {
          /*
          Look for the spell among those in effect, and for a free slot.
          The "&& 1" changes nothing when the game runs.  It reproduces the
          original's loop layout: there the loop condition is tested
          before the first pass (8:29AF jumps to the test at 8:2A49),
          which BC 4.52 only does when the condition is not a plain
          "i < constant".  The original's exact wording is unknown.
          */
          slot=-1;
#ifdef GCWINNT
          for (i=0 ; i < NSPELLCAST ; i++) {
#else
          for (i=0 ; i < NSPELLCAST && 1 ; i++) {
#endif
               if (plr->spells[i] == spellnum) {
                    /* already on him: renew only with a stronger value */
                    if (extend && plr->spellvals[i] < effect) {
                         plr->spellvals[i]=effect;
                         plr->spellrnds[i]=duration;
                         monster_display_spell_success(usrnum,spell,mon,
                                                       plr->firstname,effect);
                         return(i);
                    }
                    /* not renewed: the weaker or equal cast is ignored */
                    return(-2);
               }
               /* remember an empty slot (0 = no spell there) */
               if (plr->spells[i] == 0) {
                    slot=i;
               }
          }
          /* a new spell: fill the free slot and show the cast */
          if (slot != -1) {
               plr->spells[slot]=spellnum;
               plr->spellrnds[slot]=duration;
               plr->spellvals[slot]=effect;
               monster_display_spell_success(usrnum,spell,mon,plr->firstname,
                                             effect);
               return(slot);
          }
     }
     /* no player, no spell record, or every slot is taken */
     return(-1);
}

#ifdef GCWINNT
/*
Counts the players an area spell of a monster will affect, and marks them.
The area-spell code, monster_cast_area(), calls it (8:303E) before it
applies an area spell: every player who is in the game and stands in the
monster's room is a candidate.  A candidate is skipped when an item he
carries resists the spell, or when he wins the magic resistance roll
(always rolled for "resist always" spells, and for "resist if Anti Magic"
spells when he has Anti Magic).  Every player who is not skipped is
counted in *nhit and marked with ST2_AREATARGET.  Two functions look
for that mark afterwards: monster_add_duration_spell_to_room() puts the
spell on the marked players, and monster_update_room_users_stats()
works out their stats again.  Returns *nhit+*nmiss, or 0 when any
pointer is NULL.

The mark is never taken off a player who resists this time, and nothing
in the recovered files clears it after a cast (a log-on resets
status2), so a player marked by an earlier cast may still carry it
*(inferred; see the open questions in src_LJNMONST.md)*.
*/
#else
/*
Counts the players an area spell of a monster will affect, and marks them.
The area-spell code, monster_cast_area(), calls it (8:303E) before it
applies an area spell: every player who is in the game and stands in the
monster's room is a candidate.  A candidate is skipped when an item he
carries resists the spell, or when he wins the magic resistance roll
(always rolled for "resist always" spells, and for "resist if Anti Magic"
spells when he has Anti Magic).  Every player who is not skipped is
counted in *nhit and marked with ST2_AREATARGET.  Two functions look
for that mark afterwards: monster_add_duration_spell_to_ro() puts the
spell on the marked players, and monster_update_room_users_stats()
works out their stats again.  Returns *nhit+*nmiss, or 0 when any
pointer is NULL.

The mark is never taken off a player who resists this time, and nothing
in the recovered files clears it after a cast (a log-on resets
status2), so a player marked by an earlier cast may still carry it
*(inferred; see the open questions in src_LJNMONST.md)*.
*/
#endif
int EXPORT
monster_count_valid_targets(       /* count and mark area spell targets    */
struct spell *spl,                 /*   spell the monster casts            */
struct actmon *mon,                /*   monster casting it                 */
int *nhit,                         /*   returns number of players hit      */
int *nmiss)                        /*   returns number who resisted (sic)  */
{
     int unum;                     /* channel being looked at              */
     struct player *plr;           /* that channel's player                */
     int spellnum;                 /* spell number (cache may move)        */
     char resisted;                /* 1 = this player resists              */
#ifndef GCWINNT

#endif
     /* nothing to do without a spell, a caster and both counters */
     if (spl == NULL || mon == NULL || nhit == NULL || nmiss == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /*
     Remember the spell's number: the calls below can reload the spell
     cache, so the spell pointer is fetched again when its record has
     been replaced by another spell.
     */
     spellnum=spl->number;
     *nhit=0;
     *nmiss=0;
#ifndef GCWINNT

#endif
     /* look at every channel for players in the monster's room */
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               plr=get_player(unum);
               if (plr != NULL) {
                    if (plr->room == mon->room && plr->map == mon->map) {
                         /*
                         The player resists when an item of his resists
                         this spell, or when the roll genrdn(1,100)
                         (1-99) comes up at or below half his magic
                         resistance (capped at 97, so a spell always
                         gets through on at least 2 rolls in 99).  The
                         roll is made only for spells that allow
                         resistance (see the description above).
                         */
                         resisted=0;
#ifdef GCWINNT
                         if (user_item_resists_spell(plr,spl->number)) {
#else
                         if (user_item_resists_spell(plr,spl->number)
                          || ((spl->resmode == SRES_ALWAYS
                            || (spl->resmode == SRES_ANTIMAG
                             && user_has_ability(ABL_ANTIMAGIC,-1,plr)))
                           && genrdn(1,100) <= ((int)(plr->mr/2) > 97 ? 97
                                                : (int)(plr->mr/2)))) {
#endif
                              resisted=1;
                         }
#ifdef GCWINNT
                         else if ((spl->resmode == SRES_ALWAYS
                                                     || (spl->resmode == SRES_ANTIMAG
                                                      && user_has_ability(ABL_ANTIMAGIC,-1,plr)))
                                                    && genrdn(1,100) <= ((int)(plr->mr/2) > 97 ? 97
                                                                         : (int)(plr->mr/2))) {
                              resisted=1;
                         }
#else

#endif
                         /*
                         Count the player and mark him as a target of
                         this spell.  (sic) A player who resisted is not
                         counted in *nmiss, which stays 0, so the
                         function only ever returns the number hit.
                         */
                         if (!resisted) {
                              (*nhit)++;
                              plr->status2|=ST2_AREATARGET;
                         }
                    }
               }
          }
#ifndef GCWINNT

#endif
          /* fetch the spell again if the cache slot was reused */
          if (spl->number != spellnum) {
               spl=get_spell_data(spellnum);
          }
     }
     return(*nhit+*nmiss);
}

/*
Puts a lasting spell of a monster on every player in the monster's room
that the target count, monster_count_valid_targets(), marked with
ST2_AREATARGET.  The area-spell code calls it for its duration spells
(seven call sites in monster_cast_area(), 8:34FC-8:45BF).  For attack
spells (spell types Auto-Combat, Poison and the "Change me" type 2) the
value is cut by the player's resistance to the spell's element: Cold,
Hot, Stone, Lightning and Water use the matching resistance ability,
Poison uses Poison Immunity, and each point of the ability takes 1% off.
"Normal" attacks and General spells keep the full value.  The spell is
then added to the player with monster_add_cast_spell_to_user(), which
also shows the cast messages.
Returns 1 when the spell took on at least one player.  When the spell is
refused by a player before it has taken on anyone, the function stops at
once and returns 0, so the players after him are not tried; once it has
taken on someone, later refusals are skipped.
The second parameter, value, is the effect of the spell (a damage or
strength figure).  monster_add_cast_spell_to_user() stores it in
player.spellvals[] (+0x054); the number of rounds comes from
spell.duration.
A refusal is any negative result of monster_add_cast_spell_to_user():
all of the player's slots are taken, or he already has the spell with an
equal or larger value (-2).
The exported name is cut to 32 characters by the compiler; the original
is probably monster_add_duration_spell_to_room *(inferred)*.
*/
char EXPORT
#ifdef GCWINNT
monster_add_duration_spell_to_room(  /* put a lasting area spell on targets  */
struct spell *spl,                 /*   spell the monster casts            */
int value,                         /*   value (effect) of the spell        */
struct actmon *mon)                /*   monster casting it                 */
#else
monster_add_duration_spell_to_ro(  /* put a lasting area spell on targets  */
struct spell *spl,                 /*   spell the monster casts            */
int value,                         /*   value (effect) of the spell        */
struct actmon *mon)                /*   monster casting it                 */
#endif
{
     int unum;                     /* channel being looked at              */
     struct player *plr;           /* a marked player                      */
     int spellnum;                 /* spell number (cache may move)        */
#ifdef GCWINNT
     int amount;                   /* value after element resistance       */
#endif
     char added;                   /* 1 = put on at least one player       */
#ifndef GCWINNT
     int amount;                   /* value after element resistance       */

#endif
     added=0;
#ifndef GCWINNT

#endif
     /* nothing to do without a caster and a spell */
     if (mon == NULL || spl == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* the spell cache may be reloaded below, so keep the number */
     spellnum=spl->number;
#ifndef GCWINNT

#endif
     /* look at every channel for marked players in the monster's room */
     for (unum=0 ; unum < nterms ; unum++) {
          if (!user_is_in_game(unum)) {
               continue;
          }
          plr=get_player(unum);
          if (plr == NULL) {
               continue;
          }
          if (plr->room != mon->room || plr->map != mon->map) {
               continue;
          }
          if (!(plr->status2&ST2_AREATARGET)) {
               continue;
          }
#ifndef GCWINNT

#endif
          /*
          Attack spells are weakened by the player's resistance to their
          element: amount = value*(100-resistance)/100.  (The default
          case comes first: that order is what reproduces the original
          code layout.)
          */
          switch (spl->type) {
          case SPT_GENERAL:                      /* no element to resist */
          default:
               amount=value;
               break;
          case SPT_AUTOCOMBAT:
          case SPT_POISON:
          case SPT_CHANGEME:
               switch (spl->element) {
               case ELEM_COLD:
                    amount=(100-get_user_ability_value(ABL_COLDDEFENCE,-1,
                                                       plr,0,NULL))*value/100;
                    break;
               case ELEM_HOT:
                    amount=(100-get_user_ability_value(ABL_HOTDEFENCE,-1,
                                                       plr,0,NULL))*value/100;
                    break;
               case ELEM_STONE:
                    amount=(100-get_user_ability_value(ABL_RESISTSTONE,-1,
                                                       plr,0,NULL))*value/100;
                    break;
               case ELEM_POISON:
                    amount=(100-get_user_ability_value(ABL_POISONIMMUNE,-1,
                                                       plr,0,NULL))*value/100;
                    break;
               case ELEM_WATER:
                    amount=(100-get_user_ability_value(ABL_RESISTWATER,-1,
                                                       plr,0,NULL))*value/100;
                    break;
               case ELEM_LIGHTNING:
                    amount=(100-get_user_ability_value(ABL_RESISTLIGHTNING,-1,
                                                       plr,0,NULL))*value/100;
                    break;
               default:                       /* ELEM_NORMAL: no resistance */
                    amount=value;
                    break;
               }
               break;
          }
#ifndef GCWINNT

#endif
          /*
          Add the spell to the player for the spell's base number of
          rounds (the final 1 lets a stronger casting replace a weaker
          one already on him).  A refusal before anyone has taken the
          spell ends the whole cast with 0; after one success, refusals
          are skipped.
          */
          if (monster_add_cast_spell_to_user(unum,spl->number,spl->duration,
                                             amount,spl,mon,1) < 0) {
               if (!added) {
                    return(0);
               }
          }
          else {
               added=1;
          }
#ifndef GCWINNT

#endif
          /* the call may have reloaded the spell cache */
          spl=get_spell_data(spellnum);
     }
     return(added);
}

/*
Records a spell effect on an active monster.  The monster has five spell
slots (spells[], spelldurs[], spellvals[]).  When the spell is already
in a slot, that slot is renewed with the new duration and value;
otherwise the first empty slot is taken.  The cache slot is marked
modified so that the record is written back.  Called from the area-spell
code, monster_cast_area() (8:4289), and from the monster's self-spell
code (8:69BA).  Returns the slot used, or -1 when a pointer is NULL or all
five slots hold other spells.
*/
STATIC int
add_spell_effect_to_monster(       /* put a spell effect on a monster      */
struct actmon *mon,                /*   monster to affect                  */
struct spell *spl,                 /*   spell to record                    */
int duration,                      /*   rounds it lasts                    */
int effect)                        /*   its value                          */
{
     int i;                        /* monster spell slot                   */

#ifdef GCWINNT
     if (mon != NULL && spl != NULL) {
#else
     if (mon == NULL || spl == NULL) {
          return(-1);
     }
#endif

#ifdef GCWINNT
          /* the same spell already on the monster: renew that slot */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (mon->spells[i] == spl->number) {
                    mon->spelldurs[i]=duration;
                    mon->spellvals[i]=effect;
                    mon->dirty=1;
                    return(i);
               }
          }

          /* otherwise use the first free slot */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (mon->spells[i] == 0) {
                    mon->spells[i]=spl->number;
                    mon->spelldurs[i]=duration;
                    mon->spellvals[i]=effect;
                    mon->dirty=1;
                    return(i);
               }
#else
     /* the same spell already on the monster: renew that slot */
     for (i=0 ; i < NMONSPELLS ; i++) {
          if (mon->spells[i] == spl->number) {
               mon->spelldurs[i]=duration;
               mon->spellvals[i]=effect;
               mon->dirty=1;
               return(i);
#endif
          }
     }
#ifndef GCWINNT

     /* otherwise use the first free slot */
     for (i=0 ; i < NMONSPELLS ; i++) {
          if (mon->spells[i] == 0) {
               mon->spells[i]=spl->number;
               mon->spelldurs[i]=duration;
               mon->spellvals[i]=effect;
               mon->dirty=1;
               return(i);
          }
     }

#endif
     /* no room for another spell */
     return(-1);
}

/*
Works out the derived stats again (calculate_secondary_stats() mode 2)
of every player marked ST2_AREATARGET, so that the area spell just cast
by a monster shows in their stats at once.  monster_cast_area() calls it
after its loop (8:45E0).  The mark is not cleared here.  Despite the
name, the room is not checked: the mark already limits it to the
players in the monster's room.
*/
void EXPORT
monster_update_room_users_stats(void) /* refresh marked targets' stats   */
{
     int unum;                     /* channel being looked at              */
     struct player *plr;           /* that channel's player                */

     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               plr=get_player(unum);
               if (plr != NULL && (plr->status2&ST2_AREATARGET)) {
                    calculate_secondary_stats(unum,CALC_KEEPCURRENT);
               }
          }
     }
}

/*
Lets a monster cast a spell on the room: mainly the area spells, whose
target types (the "Divided ..." and "Full ..." types) cover the players
in the room rather than one player.  monster_cast() hands over every
spell whose target type is not Single, Self or Single, Monster or
Single or Any (8:4921-4972), so this function also sees the Self,
Monster and Item types.  It is exported as well.

slot is the monster's attack slot that casts the spell: its accuracy
field holds the spell number, its minimum damage the chance to cast in
percent, its energy the combat energy the cast costs, and its maximum
damage the cast level.  slot is -1 for a spell cast outside the attack
table: then spellnum is the spell, the cast chance is 100% and the cast
costs no energy.  level is the cast level used to raise the spell's
value (monster_cast() passes the slot's maximum damage).

What happens, in order:
  1. monster_count_valid_targets() marks every player in the room who
     does not resist the spell (ST2_AREATARGET) and counts them.  With
     nobody to hit, nothing is cast.
  2. A random roll from 0 to 99 (genrdn(0,100)) against the cast chance
     decides whether the spell goes off.  A failed cast still costs half the
     energy (at least 1 point).
  3. The spell's value is rolled between its minimum and maximum (both
     raised with the cast level), and shared out between the targets
     for the "Divided" target types.  The rounds a lasting effect lasts
     are raised with the cast level in the same way.
  4. "Remove spell" and "Terminate Spell" abilities first take the
     spell they name off every marked player.
  5. Then each of the spell's ten ability slots is applied: damage,
     stolen hit points, energy, healing, mana, poison, cure poison,
     summoning, clearing an item from the room, or (any other ability)
     a lasting effect, on the monster itself or on the marked players.
The cast messages (monster_display_spell_success()) go to the first
player affected and to the room, once per step (the done flag).

Returns 0 when nothing was cast (records missing, no target, or a
lasting spell that could not be put on anybody), 2 when the spell
killed a player and 1 otherwise.  Unless it returned 0 early, it works
out the marked players' stats again at the end
(monster_update_room_users_stats()), also when the monster had too
little energy or the cast failed.
*/
int EXPORT
monster_cast_area(                 /* a monster casts a spell on the room  */
struct actmon *mon,                /*   monster casting it                 */
struct monster *kmon,              /*   its known-monster record           */
int slot,                          /*   attack slot that casts, -1 none    */
int spellnum,                      /*   spell number                       */
int level)                         /*   cast level                         */
{
     struct room *rm;              /* the monster's room (only checked)    */
     struct spell *spl;            /* the spell being cast                 */
     char hit;                     /* 1 = the cast roll succeeded          */
     int castpct;                  /* cast chance in percent               */
     int energy;                   /* energy the cast costs                */
     char immune;                  /* always 0 (see below)                 */
     int roll;                     /* cast roll, then the rolled value     */
     int value;                    /* spell value per target               */
     int i;                        /* ability slot, or a channel           */
     int amount;                   /* value after element resistance       */
     int minv;                     /* spell's minimum value at level       */
     char done;                    /* 1 = cast messages shown already      */
     int duration;                 /* rounds a lasting effect lasts        */
     int nhit;                     /* players the spell hits               */
     int nmiss;                    /* players who resisted (stays 0)       */
     int ntargets;                 /* players marked as targets            */
     struct player *plr;           /* a marked player                      */
     int unum;                     /* channel in the area loops            */
     int j;                        /* ability slot being removed           */
#ifdef GCWINNT
     int heal;                     /* points healed or drained             */
#endif
     int rmvnum;                   /* spell number to take off             */
     int castnum;                  /* this spell's number (cache)          */
     int baseroll;                 /* rolled value, for slots w/o one      */
#ifdef GCWINNT
     SHORT rmvval;                 /* value of the spell taken off         */
#else
     int rmvval;                   /* value of the spell taken off         */
#endif
     char killed;                  /* 1 = the spell killed a player        */
     int maxadd;                   /* maximum raised by the cast level     */
     int minadd;                   /* minimum raised by the cast level     */
     int maxv;                     /* spell's maximum value at level       */
#ifndef GCWINNT
     int heal;                     /* points healed or drained             */
#endif

     hit=0;
     /*
     (inferred) immune is never set in this function, so its branch
     below never runs.  monster_cast() has a flag in the same place that
     it sets from the target's Spell Immunity (8:49C2-49E0); here it was
     evidently left at 0.
     */
     immune=0;
     roll=genrdn(0,100);           /* cast roll, 0-99, tested below        */
     done=0;
     killed=0;

     /* the caster, its record and its room must all exist */
#ifdef GCWINNT
     if (mon == NULL || kmon == NULL) {
#else
     if (mon == NULL) {
          return(0);
     }
     if (kmon == NULL) {
#endif
          return(0);
     }
     rm=get_room_data(mon->room,mon->map);
     if (rm == NULL) {
          return(0);
     }

     /*
     The spell and what casting it takes: from the attack slot, or a 100%
     chance and no energy cost when there is no slot.
     */
     if (slot != -1) {
          spl=get_spell_data(kmon->atkaccs[slot]);
          castpct=kmon->atkmins[slot];
          energy=kmon->atkenergies[slot];
     }
     else {
          spl=get_spell_data(spellnum);
          castpct=100;
          energy=0;
     }
     if (spl == NULL) {
          return(0);
     }

     /*
     A monster without enough energy left this round casts nothing.  The
     comparison is unsigned in the original (8:3018 jae).
     */
#ifdef GCWINNT
     if (energy <= mon->energy) {
#else
     if ((unsigned)mon->energy >= energy) {
#endif
          /* mark and count the players the spell can reach */
          nhit=0;
          nmiss=0;
          ntargets=monster_count_valid_targets(spl,mon,&nhit,&nmiss);
          if (ntargets == 0) {
               return(0);
          }
          /*
          The counting may have reloaded the spell cache, so the record
          is fetched again: by spellnum, also when the spell came from
          the attack slot (monster_cast() passes the same number).
          */
          spl=get_spell_data(spellnum);

          /* does the spell go off?  the roll must be under the chance */
          if (roll < castpct) {
               hit=1;
          }
          if (immune) {
               /* a failed cast costs half the energy, at least 1 point */
               if (energy != 0) {
                    mon->energy-=(energy/2 > 1 ? energy/2 : 1);
               }
               mon->dirty=1;
          }
          else if (!hit) {
               /* a failed cast costs half the energy, at least 1 point */
               if (energy != 0) {
                    mon->energy-=(energy/2 > 1 ? energy/2 : 1);
               }
               mon->dirty=1;
          }
          else {
               /* the cast works: it costs the full energy */
               mon->dirty=1;
               mon->energy-=energy;

               /*
               Roll the spell's value.  The cast level raises the maximum
               by maxinc for every maxlvls levels (level*maxinc/maxlvls,
               whole numbers) and the minimum by mininc for every minlvls
               levels (a count of 0 means no raise); the minimum never
               exceeds the maximum.  The roll is minv plus
               genrdn(0,maxv-minv+1), which gives 0 to maxv-minv, so the
               value runs from minv to maxv.
               */
               if (spl->maxlvls > 0) {
                    maxadd=spl->maxinc*level/spl->maxlvls;
               }
               else {
                    maxadd=0;
               }
               if (spl->minlvls > 0) {
                    minadd=spl->mininc*level/spl->minlvls;
               }
               else {
                    minadd=0;
               }
               minv=spl->minval+minadd;
               maxv=spl->maxval+maxadd;
               if (minv > maxv) {
                    minv=maxv;
               }
               roll=genrdn(0,maxv-minv+1);
               roll+=minv;

               /*
               "Full" area spells give every target the whole value; all
               other target types share it out between the targets.
               */
               switch (spl->target) {
#ifdef GCWINNT
               case TGT_DIVATTACK:
                    value=roll/ntargets;
                    break;
               case TGT_DIVAREA:
                    value=roll/ntargets;
                    break;
               case TGT_DIVAREAINCL:
                    value=roll/ntargets;
                    break;
               case TGT_DIVPARTY:
                    value=roll/ntargets;
                    break;
#endif
               case TGT_FULLAREA:
#ifdef GCWINNT
                    value=roll;
                    break;
#endif
               case TGT_FULLATTACK:
#ifdef GCWINNT
                    value=roll;
                    break;
#endif
               case TGT_FULLPARTY:
                    value=roll;
                    break;
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
#ifndef GCWINNT
               case TGT_DIVAREA:
#endif
               case TGT_MONSTER:
#ifndef GCWINNT
               case TGT_DIVAREAINCL:
#endif
               case TGT_ANY:
               case TGT_ITEM:
               case TGT_MONORSINGLE:
#ifndef GCWINNT
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
#endif
               default:
                    value=roll/ntargets;
                    break;
               }

               /*
               Rounds a lasting effect lasts: durinc more for every
               durlvls levels of the slot's cast level (only for a cast
               from an attack slot).
               */
               duration=spl->duration;
               if (spl->durlvls && slot != -1) {
                    duration+=kmon->atkmaxs[slot]/spl->durlvls*spl->durinc;
               }

#ifdef GCWINNT
               /*
               First the "Remove spell" and "Terminate Spell" abilities:
               the spell whose number is the ability's value is taken off
               every marked player in the room.  The last argument of
               perform_spell_termination_player_upkeep() (chain) is 1 for Remove
               spell and 0 for Terminate Spell: 1 also casts the removed
               spell's follow-up "cast on ending" spell, 0 does not
               *(inferred, as in LJNMISC5.C)*.  Only the first player
               whose spell is removed is shown the cast messages; done is
               cleared again afterwards, so that the abilities below show
               their own messages.
               */
#else
               /*
               First the "Remove spell" and "Terminate Spell" abilities:
               the spell whose number is the ability's value is taken off
               every marked player in the room.  The last argument of
               perform_spell_termination_player() (chain) is 1 for Remove
               spell and 0 for Terminate Spell: 1 also casts the removed
               spell's follow-up "cast on ending" spell, 0 does not
               *(inferred, as in LJNMISC5.C)*.  Only the first player
               whose spell is removed is shown the cast messages; done is
               cleared again afterwards, so that the abilities below show
               their own messages.
               */
#endif
               for (j=0 ; j < NRECABILS ; j++) {
                    int k;
                    struct spell *rspl;

                    if (spl->abilities[j] != ABL_REMOVESPELL
                     && spl->abilities[j] != ABL_TERMSPELL) {
                         continue;
                    }
                    rmvnum=spl->abilvals[j];
                    if (rmvnum == 0) {
                         continue;
                    }
                    switch (spl->target) {
                    case TGT_DIVAREA:
                    case TGT_DIVAREAINCL:
                    case TGT_DIVATTACK:
                    case TGT_DIVPARTY:
                    case TGT_FULLAREA:
                    case TGT_FULLATTACK:
                    case TGT_FULLPARTY:
                         /* the spell cache may be reloaded below */
                         castnum=spl->number;
                         for (i=0 ; i < nterms ; i++) {
                              /* marked players in the monster's room */
                              if (!user_is_in_game(i)) {
                                   continue;
                              }
                              plr=get_player(i);
                              if (plr == NULL
                               || !(plr->status2&ST2_AREATARGET)
                               || plr->room != mon->room
                               || plr->map != mon->map) {
                                   continue;
                              }

                              /* every slot holding the spell to remove */
                              for (k=0 ; k < NSPELLCAST ; k++) {
                                   if (plr->spells[k] != rmvnum) {
                                        continue;
                                   }
                                   rspl=get_spell_data(plr->spells[k]);
                                   if (rspl != NULL) {
                                        /*
                                        Show the cast (to the first
                                        player only), empty the slot
                                        and let the removed spell end
                                        (its ending effects, inferred);
                                        then work out the player's
                                        stats again and take his mark
                                        off, so that the abilities
                                        below leave him alone.
                                        */
#ifdef GCWINNT
                                        FRESH_RECORD(spl,get_spell_data(castnum));
#else
                                        spl=get_spell_data(castnum);
#endif
                                        if (!done) {
                                             monster_display_spell_success(
                                                  i,spl,mon,plr->firstname,
                                                  roll);
                                        }
                                        done=1;
                                        rspl=get_spell_data(plr->spells[k]);
                                        rmvval=plr->spellvals[k];
                                        plr->spells[k]=0;
                                        plr->spellvals[k]=0;
                                        plr->spellrnds[k]=0;
#ifdef GCWINNT
                                        perform_spell_termination_player_upkeep(
                                             i,plr,rspl,rmvval,
                                             spl->abilities[j]
                                             == ABL_REMOVESPELL);
#else
                                        perform_spell_termination_player(
                                             i,plr,rspl,rmvval,
                                             spl->abilities[j]
                                             == ABL_REMOVESPELL);
#endif
                                        calculate_secondary_stats(i,
                                             CALC_KEEPCURRENT);
                                        plr->status2&=~ST2_AREATARGET;
                                   }
                                   else {
                                        /* no such spell: just clear it */
                                        plr->spells[k]=0;
                                        plr->spellvals[k]=0;
                                        plr->spellrnds[k]=0;
                                   }
                              }
                              spl=get_spell_data(castnum);
                         }
                         done=0;
                         break;
                    case TGT_SELF:            /* other targets: no removal */
                    case TGT_SELFORSINGLE:
#ifndef GCWINNT
                    case TGT_MONSTER:
#endif
                    case TGT_ANY:
#ifndef GCWINNT
                    case TGT_ITEM:
                    case TGT_MONORSINGLE:
#endif
                         break;
                    default:
                         break;
                    }
               }

               /*
               Now the abilities.  Each slot works with its own value when
               it has one, otherwise with the value rolled above (roll);
               value is the rolled value's share per target.
               */
               baseroll=roll;
               for (i=0 ; i < NRECABILS ; i++) {
#ifdef GCWINNT
                    if (spl->abilvals[i] == 0) {
                         roll=baseroll;
                    }
                    else {
                         roll=spl->abilvals[i];
                    }
#else
                    roll=spl->abilvals[i] == 0 ? baseroll : spl->abilvals[i];
#endif
                    switch (spl->abilities[i]) {
                    default:
                         /*
                         Any other ability is a lasting effect: on the
                         monster itself for the self and monster target
                         types (when the spell has a duration), or put on
                         the marked players for the area types.  Item and
                         "Monster or Single" spells do nothing here.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_MONSTER:
                         case TGT_ANY:
                              if (duration != 0) {
                                   add_spell_effect_to_monster(mon,spl,
                                                               duration,roll);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration != 0) {
                                   /*
                                   put on once per cast; a refusal
                                   ends the whole cast with 0
                                   */
#ifdef GCWINNT
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
#else
                                   if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
#endif
                                        return(0);
                                   }
                                   done=1;
                              }
                              break;
                         }
                         break;
                    case ABL_CLEARITEM:
                         /*
                         "Clear Item": the item numbered roll vanishes
                         from the monster's room
                         */
                         erase_item_from_room(mon->room,mon->map,(long)roll);
                         break;
                    case ABL_DAMAGENOARMOUR:
                         /*
                         "Inflict Damage Ignoring Armour".  Self and
                         monster types: a lasting effect on the monster
                         (the same code as for any other ability).  Area
                         types without a duration: every marked player
                         takes the damage at once, cut by his resistance
                         to the spell's element.  Lasting area spells are
                         put on the marked players instead.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_MONSTER:
                         case TGT_ANY:
                              if (duration != 0) {
                                   add_spell_effect_to_monster(mon,spl,
                                                               duration,roll);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   int tgt;    /* channel of a target      */
                                   int exp;    /* experience to share      */

                                   for (tgt=0 ; tgt < nterms ; tgt++) {
                                        /*
                                        Only the "Divided Area Incl.
                                        You", "Full Party Area" and
                                        "Divided Party Area" types do any
                                        damage here; the other area
                                        types hurt nobody (as in the
                                        original; the intent is unknown).
                                        */
                                        if (spl->target != TGT_DIVAREAINCL
                                         && spl->target != TGT_FULLPARTY
                                         && spl->target != TGT_DIVPARTY) {
                                             continue;
                                        }
                                        /* marked players in the room */
                                        if (!user_is_in_game(tgt)) {
                                             continue;
                                        }
                                        plr=get_player(tgt);
                                        if (plr == NULL
                                         || !(plr->status2&ST2_AREATARGET)
                                         || plr->room != mon->room
                                         || plr->map != mon->map) {
                                             continue;
                                        }
                                        /*
                                        (sic) never changed: a kill
                                        shares no experience
                                        */
                                        exp=0;
                                        RESISTED_VALUE(amount,spl,plr,value);
                                        plr->hp-=amount;
                                        if (!done) {
                                             monster_display_spell_success(
                                                  tgt,spl,mon,
                                                  plr->firstname,amount);
                                        }
                                        /*
                                        A death is shared out as a kill
                                        by nobody (-1) of no monster
                                        (0xFFFF); a player who has just
                                        dropped to 0 or below falls
                                        unconscious.
                                        */
                                        if (check_kill_user(plr,tgt)) {
                                             distribute_experience(-1,exp,
                                                  tgt,NOMONSTER,mon->room,
                                                  mon->map);
                                             killed=1;
                                        }
                                        else if (plr->hp <= 0
                                              && plr->hp+amount > 0) {
                                             knock_out_user(-1,plr);
                                        }
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
                                        return(0);
                                   }
                                   done=1;
#else
                              else if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
                                   return(0);
#endif
                              }
#ifndef GCWINNT
                              done=1;
#endif
                              break;
                         }
                         break;
                    case ABL_DAMAGEARMOUR:
                         /*
                         Ability 17 ("Inflict Damage on Armour"), which
                         the code treats as damage that magic resistance
                         reduces.  Self and monster types: a lasting
                         effect on the monster.  Area types (with or
                         without a duration): every marked player takes
                         damage cut by his element resistance and then by
                         his magic resistance (MR):
                           with Anti Magic: MR/2 percent, at most 75;
                           without: (MR-50)/2 percent, at most 50.
                         With no cut at all, a player without Anti Magic
                         takes (50-MR) percent more instead.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_MONSTER:
                         case TGT_ANY:
                              if (duration != 0) {
                                   add_spell_effect_to_monster(mon,spl,
                                                               duration,roll);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                         {
                              int tgt;         /* channel of a target      */
                              int dmg;         /* MR cut, then damage      */
                              int exp;         /* experience to share      */

                              for (tgt=0 ; tgt < nterms ; tgt++) {
                                   /* marked players in the room */
                                   if (!user_is_in_game(tgt)) {
                                        continue;
                                   }
                                   plr=get_player(tgt);
                                   if (plr == NULL
                                    || plr->room != mon->room
                                    || plr->map != mon->map
                                    || !(plr->status2&ST2_AREATARGET)) {
                                        continue;
                                   }
                                   /*
                                   (sic) never changed: a kill shares
                                   no experience
                                   */
                                   exp=0;
                                   RESISTED_VALUE(amount,spl,plr,value);

                                   /* the magic resistance cut, percent */
                                   dmg=0;
                                   if (user_has_ability(ABL_ANTIMAGIC,-1,
                                                        plr)) {
                                        dmg=plr->mr/2;
                                        if (dmg > 75) {
                                             dmg=75;
                                        }
                                        else if (dmg < 0) {
                                             dmg=0;
                                        }
                                   }
                                   else {
                                        /*
                                        (sic) plr->mr is unsigned, so for
                                        a player with less than 50 MR
                                        plr->mr-50 wraps round to a huge
                                        number: he gets the largest cut
                                        (50) instead of the extra damage
                                        below, which then only applies
                                        at exactly 50 or 51 MR.
                                        */
                                        if ((int)plr->mr - 50 > 0) {
                                             dmg=((int)plr->mr - 50)/2;
                                        }
                                        if (dmg > 50) {
                                             dmg=50;
                                        }
                                   }

                                   /* the damage itself */
                                   if (dmg == 0) {
                                        if (user_has_ability(ABL_ANTIMAGIC,
                                                             -1,plr)) {
                                             dmg=amount;
                                        }
                                        else {
                                             dmg=50-plr->mr;
                                             dmg=amount*dmg/100+amount;
                                        }
                                   }
                                   else {
                                        dmg=amount-amount*dmg/100;
                                   }
                                   plr->hp-=dmg;
                                   if (!done) {
                                        monster_display_spell_success(tgt,
                                             spl,mon,plr->firstname,dmg);
                                   }
                                   /*
                                   a death, or a player just knocked
                                   out (see Inflict Damage above)
                                   */
                                   if (check_kill_user(plr,tgt)) {
                                        distribute_experience(-1,exp,tgt,
                                             NOMONSTER,mon->room,mon->map);
                                        killed=1;
                                   }
                                   else if (plr->hp <= 0
                                         && plr->hp+dmg > 0) {
                                        knock_out_user(-1,plr);
                                   }
                              }
                              done=1;
#ifndef GCWINNT
                              break;
#endif
                         }
#ifdef GCWINNT
                         break;
#endif
                         }
                         break;
                    case ABL_STEALHP:
                         /*
                         "Steal Hit Points", area types without a
                         duration only: every marked player loses the
                         value (cut by his element resistance) and the
                         monster gains it, up to its maximum.  Lasting
                         spells and the other target types do nothing.
                         */
                         switch (spl->target) {
#ifdef GCWINNT
                         case TGT_SELF:          /* self types: no effect  */
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              break;
#endif
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   int tgt;    /* channel of a target      */
                                   int exp;    /* experience to share      */

                                   for (tgt=0 ; tgt < nterms ; tgt++) {
                                        /* marked players in the room */
                                        if (!user_is_in_game(tgt)) {
                                             continue;
                                        }
                                        plr=get_player(tgt);
                                        if (plr == NULL
                                         || plr->room != mon->room
                                         || plr->map != mon->map
                                         || !(plr->status2&ST2_AREATARGET)) {
                                             continue;
                                        }
                                        /*
                                        (sic) never changed: a kill
                                        shares no experience
                                        */
                                        exp=0;
                                        RESISTED_VALUE(amount,spl,plr,value);
                                        plr->hp-=amount;
                                        mon->hp+=amount;
                                        if (mon->hp > mon->maxhp) {
                                             mon->hp=mon->maxhp;
                                        }
                                        if (!done) {
                                             monster_display_spell_success(
                                                  tgt,spl,mon,
                                                  plr->firstname,amount);
                                        }
                                        /*
                                        a death, or a player just
                                        knocked out
                                        */
                                        if (check_kill_user(plr,tgt)) {
                                             distribute_experience(-1,exp,
                                                  tgt,NOMONSTER,mon->room,
                                                  mon->map);
                                             killed=1;
                                        }
                                        else if (plr->hp <= 0
                                              && plr->hp+amount > 0) {
                                             knock_out_user(-1,plr);
                                        }
                                   }
                                   done=1;
                              }
                              break;
#ifndef GCWINNT
                         case TGT_SELF:          /* self types: no effect  */
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              break;
#endif
                         }
                         break;
                    case ABL_ENERGY:
                         /*
                         "Alter Energy Level", area types: every marked
                         player's energy left this round changes by the
                         value (cut by his element resistance), or the
                         lasting spell is put on the marked players.
                         */
                         switch (spl->target) {
#ifdef GCWINNT
                         case TGT_SELF:          /* self types: no effect  */
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              break;
#endif
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   int tgt;    /* channel of a target      */

                                   for (tgt=0 ; tgt < nterms ; tgt++) {
                                        /* marked players in the room */
                                        if (!user_is_in_game(tgt)) {
                                             continue;
                                        }
                                        plr=get_player(tgt);
                                        if (plr == NULL
                                         || plr->room != mon->room
                                         || plr->map != mon->map
                                         || !(plr->status2&ST2_AREATARGET)) {
                                             continue;
                                        }
                                        RESISTED_VALUE(amount,spl,plr,value);
                                        plr->energy+=amount;
                                        if (!done) {
                                             monster_display_spell_success(
                                                  tgt,spl,mon,
                                                  plr->firstname,amount);
                                        }
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
                                        return(0);
                                   }
                                   done=1;
#else
                              else if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
                                   return(0);
#endif
                              }
#ifndef GCWINNT
                              done=1;
                              break;
                         case TGT_SELF:          /* self types: no effect  */
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
#endif
                              break;
                         }
                         break;
                    case ABL_SUMMON:
                         /*
                         "Summon Creature", self types without a duration:
                         the room is told that the monster casts the
                         spell on "everyone", and the known monster
                         numbered roll appears in the room
                         (generate_monster() with: any monster type (-1),
                         any generation index (0 to ANYGENIDX), no owner,
                         not an ally, forced).  done is not set here.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              if (spl->duration == 0) {
                                   if (!done) {
                                        monster_display_spell_success(-1,spl,
                                             mon,"everyone",roll);
                                   }
                                   generate_monster(mon->room,mon->map,-1,
                                                    (long)roll,0,ANYGENIDX,-1,
                                                    0,1);
                              }
                              break;
                         case TGT_DIVAREA:   /* area types: nothing here   */
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              break;
                         }
                         break;
                    case ABL_HEAL:
                         /*
                         "Heal".  Self and monster types: a lasting effect
                         on the monster, or (without a duration) the
                         monster heals by roll, up to its maximum.  Area
                         types: every marked player heals by the value, up
                         to his maximum, or the lasting spell is put on
                         the marked players.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_MONSTER:
                         case TGT_ANY:
                              if (duration != 0) {
                                   add_spell_effect_to_monster(mon,spl,
                                                               duration,roll);
                              }
                              else {
                                   if (mon->hp+roll > mon->maxhp) {
                                        roll=mon->maxhp-mon->hp;
                                   }
                                   mon->hp+=roll;
                                   if (!done) {
                                        monster_display_spell_success(-1,spl,
                                             mon,mon->name,roll);
                                   }
                                   done=1;
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   for (unum=0 ; unum < nterms ; unum++) {
                                        /* marked players in the room */
                                        if (!user_is_in_game(unum)) {
                                             continue;
                                        }
                                        plr=get_player(unum);
                                        if (plr != NULL
                                         && plr->room == mon->room
                                         && plr->map == mon->map
                                         && (plr->status2&ST2_AREATARGET)) {
                                             /* no more than is missing */
                                             if (plr->hp+value > plr->maxhp) {
                                                  heal=plr->maxhp-plr->hp;
                                             }
                                             else {
                                                  heal=value;
                                             }
                                             plr->hp+=heal;
                                             if (!done) {
                                                  monster_display_spell_success
                                                       (unum,spl,mon,
                                                        plr->firstname,heal);
                                             }
                                        }
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
                                        return(0);
                                   }
                                   done=1;
#else
                              else if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
                                   return(0);
#endif
                              }
#ifndef GCWINNT
                              done=1;
#endif
                              break;
                         }
                         break;
                    case ABL_HEALMANA:
                         /*
                         "Heal Mana", area types: every marked player's
                         mana changes by the value, up to his maximum and
                         never below 0 (a negative value drains it), or
                         the lasting spell is put on the marked players.
                         */
                         switch (spl->target) {
#ifdef GCWINNT
                         case TGT_SELF:          /* self types: no effect  */
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              break;
#endif
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   for (unum=0 ; unum < nterms ; unum++) {
                                        /* marked players in the room */
                                        if (!user_is_in_game(unum)) {
                                             continue;
                                        }
                                        plr=get_player(unum);
                                        if (plr != NULL
                                         && plr->room == mon->room
                                         && plr->map == mon->map
                                         && (plr->status2&ST2_AREATARGET)) {
                                             if (value > 0) {
                                                  /* up to his maximum */
                                                  if (plr->mana+value
                                                   > plr->maxmana) {
                                                       heal=plr->maxmana
                                                           -plr->mana;
                                                  }
                                                  else {
                                                       heal=value;
                                                  }
                                             }
                                             else if (plr->mana+value < 0) {
                                                  /* a drain stops at 0 */
                                                  heal=-plr->mana;
                                             }
                                             else {
                                                  heal=value;
                                             }
                                             plr->mana+=heal;
                                             if (!done) {
                                                  monster_display_spell_success
                                                       (unum,spl,mon,
                                                        plr->firstname,heal);
                                             }
                                        }
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
                                        return(0);
                                   }
                                   done=1;
#else
                              else if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
                                   return(0);
#endif
                              }
#ifndef GCWINNT
                              done=1;
                              break;
                         case TGT_SELF:          /* self types: no effect  */
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
#endif
                              break;
                         }
                         break;
                    case ABL_POISON:
                         /*
                         "Poison".  Self and monster types: a lasting
                         effect on the monster.  Area types: every marked
                         player without Poison Immunity is poisoned to at
                         least the value; a lasting spell does the same
                         (without messages) and is then put on the marked
                         players.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_MONSTER:
                         case TGT_ANY:
                              if (duration != 0) {
                                   add_spell_effect_to_monster(mon,spl,
                                                               duration,roll);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   for (unum=0 ; unum < nterms ; unum++) {
                                        /* marked, not immune, in room */
                                        if (!user_is_in_game(unum)) {
                                             continue;
                                        }
                                        plr=get_player(unum);
                                        if (plr != NULL
                                         && plr->room == mon->room
                                         && plr->map == mon->map
                                         && (plr->status2&ST2_AREATARGET)
                                         && !user_has_ability(
                                                ABL_POISONIMMUNE,-1,plr)) {
                                             if (plr->poison < value) {
                                                  plr->poison=value;
                                             }
                                             if (!done) {
                                                  monster_display_spell_success
                                                       (unum,spl,mon,
                                                        plr->firstname,value);
                                             }
                                        }
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
                              else {
                                   for (unum=0 ; unum < nterms ; unum++) {
                                        /* marked, not immune, in room */
                                        if (!user_is_in_game(unum)) {
                                             continue;
                                        }
                                        plr=get_player(unum);
                                        if (plr != NULL
                                         && plr->room == mon->room
                                         && plr->map == mon->map
                                         && (plr->status2&ST2_AREATARGET)
                                         && !user_has_ability(
                                                ABL_POISONIMMUNE,-1,plr)) {
                                             if (plr->poison < value) {
                                                  plr->poison=value;
                                             }
                                        }
                                   }
#ifdef GCWINNT
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
#else
                                   if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
#endif
                                        return(0);
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
#ifndef GCWINNT
                              done=1;
#endif
                              break;
                         }
                         break;
                    case ABL_CUREPOISON:
                         /*
                         "Cure Poison".  Self types: the monster's poison
                         drops by roll (not below 0).  Area types: the
                         poison of every marked player drops by the value,
                         or the lasting spell is put on the marked
                         players.
                         */
                         switch (spl->target) {
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              mon->poison-=roll;
                              if (mon->poison < 0) {
                                   mon->poison=0;
                              }
                              /*
                              (sic) the message reports value (the
                              share per target), the cure used roll
                              */
                              if (!done) {
                                   monster_display_spell_success(-1,spl,mon,
                                                                 mon->name,
                                                                 value);
                              }
                              done=1;
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              if (spl->duration == 0) {
                                   /* instant: works on each marked player */
                                   for (unum=0 ; unum < nterms ; unum++) {
                                        /*
                                        (sic) Players with Poison
                                        Immunity are skipped, evidently
                                        copied from the Poison case, and
                                        the others' poison may go below
                                        0.
                                        */
                                        if (!user_is_in_game(unum)) {
                                             continue;
                                        }
                                        plr=get_player(unum);
                                        if (plr != NULL
                                         && plr->room == mon->room
                                         && plr->map == mon->map
                                         && (plr->status2&ST2_AREATARGET)
                                         && !user_has_ability(
                                                ABL_POISONIMMUNE,-1,plr)) {
                                             plr->poison-=value;
                                             if (!done) {
                                                  monster_display_spell_success
                                                       (unum,spl,mon,
                                                        plr->firstname,value);
                                             }
                                        }
                                   }
#ifdef GCWINNT
                                   done=1;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   if (!done
                                    && !monster_add_duration_spell_to_room(
                                            spl,value,mon)) {
                                        return(0);
                                   }
                                   done=1;
#else
                              else if (!done
                                    && !monster_add_duration_spell_to_ro(
                                            spl,value,mon)) {
                                   return(0);
#endif
                              }
#ifndef GCWINNT
                              done=1;
#endif
                              break;
                         }
                         break;
                    case ABL_NONE:
                    case ABL_ENSLAVE:
                    case ABL_HUNGER:
                    case ABL_THIRST:
                    case ABL_KILLDEAD:
                    case ABL_DETECTMAGIC:
                    case ABL_INTELLECT:
                    case ABL_WISDOM:
                    case ABL_STRENGTH:
                    case ABL_HEALTH:
                    case ABL_AGILITY:
                    case ABL_CHARM:
                    case ABL_EVILINCOMBAT:
                    case ABL_DISPELMAGIC:
                    case ABL_AFFECTSANIMAL:
                    case ABL_FREEDOM:
                    case ABL_REMOVECURSE:
                    case ABL_QUALITY:
                    case ABL_GOOD:
                    case ABL_EVIL:
                    case ABL_CONFUSEMSG:
                    case ABL_AFFECTSLIVING:
                    case ABL_NONLIVING:
                    case ABL_NOTGOOD:
                    case ABL_NOTEVIL:
                    case ABL_NEUTRAL:
                    case ABL_NOTNEUTRAL:
                    case ABL_AUTOUSE:
                    case ABL_DESCMSG:
                    case ABL_STARTMSG:
                    case ABL_REMOVESPELL:
                    case ABL_TEXTBLOCK:
                    case ABL_TERMSPELL:
                         /*
                         Abilities with no effect when a monster casts
                         them on the room (Remove spell and Terminate
                         Spell were handled above).
                         */
                         break;
                    }
               }
          }
     }

     /* the marked players' stats change with what was cast on them */
     monster_update_room_users_stats();
     return(killed ? 2 : 1);
}

/*
A monster casts one of its spells at the player it is fighting.  This is
the single-target spell routine of the monster combat code.  The combat
round, attack_monster_user() (LJNCOMBT, 9:53A2 and 9:5C66), calls it when
the attack it rolled for the monster is a spell attack (attack type 2 in
monster.atktypes[]).  It passes the attack slot, whose fields then hold
the spell (atkaccs[]), the cast chance in percent (atkmins[]), the cast
level (atkmaxs[]) and the energy cost (atkenergies[]).  With slot -1 the
spell is spellnum instead, cast with a 100% chance at no energy cost.

The steps are:
  1. look up the room, the spell and the cast chance;
  2. hand area spells (every target type except Single, Self or Single,
     Any and Monster or Single) on to monster_cast_area();
  3. wake the player up (no more resting or meditating) and cancel any
     exit from the game he has typed (X waits a moment before it acts);
  4. roll for the cast, and check the player's resistance ("Spell
     Immunity" above the spell's level, an item that resists the spell,
     or the magic resistance roll);
  5. when the monster has too little energy left, nothing happens; when
     the player resisted or the cast failed, the player and the room are
     told and the monster loses half the attack's energy;
  6. otherwise the monster pays the full energy, the spell's value is
     rolled (its minimum to maximum, both raised by the cast level, then
     cut by the player's resistance to the spell's element) and so is
     its duration, and each of the spell's ten ability slots is applied
     to the player.  Instant effects (damage, healing, energy, hunger,
     thirst, poison, dispel, freedom, summoning, teleporting) happen at
     once.  Every other ability, and most abilities of a spell with a
     duration, make the spell a lasting one: it is put on the player
     with monster_add_cast_spell_to_user(), once per cast;
  7. a Teleport Room/Teleport Map spell then moves the player.

Returns 1 when the monster's turn was used (the spell was cast, resisted
or failed, or the monster had too little energy), 0 when there was
nothing to cast or the lasting spell could not be put on the player (the
energy is then given back), and 2 when the spell killed the player.
Whenever it returns 1, the player's derived stats are worked out again
(calculate_secondary_stats() mode 2).
*/
int EXPORT
monster_cast(                      /* a monster casts a spell at a player  */
struct actmon *mon,                /*   monster casting the spell          */
struct monster *kmon,              /*   its known-monster record           */
int slot,                          /*   attack slot (0-4), -1 = none       */
int unum,                          /*   channel of the player attacked     */
struct player *plr,                /*   the player attacked                */
int spellnum)                      /*   spell to cast when slot is -1      */
{
     struct room *rm;              /* monster's room (only checked)        */
     int i;                        /* ability slot of the spell            */
     int value;                    /* cast roll, then the spell's value    */
#ifdef GCWINNT
     int amount;                   /* points healed                        */
#endif
     char castok;                  /* 1 = the cast roll succeeded          */
     char resisted;                /* 1 = the player resisted the spell    */
     int minval;                   /* spell's minimum value at this level  */
     char added;                   /* 1 = lasting spell already put on him */
     int chance;                   /* cast chance in percent               */
     struct spell *spl;            /* the spell being cast                 */
     struct spell *tspl;           /* a spell on the player (dispel)       */
     int cost;                     /* energy the attack costs the monster  */
     int duration;                 /* rounds a lasting effect lasts        */
     int resist;                   /* player's elemental resistance, %     */
     int basevalue;                /* rolled value, for slots without one  */
     int level;                    /* spell's level, as a signed int       */
     int splnum;                   /* spell's number (see the cache note)  */
     int maxadd;                   /* maximum raised by the cast level     */
     int minadd;                   /* minimum raised by the cast level     */
     int maxval;                   /* spell's maximum value at this level  */
#ifdef GCWINNT
     SHORT val;                    /* value of a dispelled spell           */
#else
     int amount;                   /* points healed; value of a dispelled  */
                                   /*   spell                              */
#endif

     /*
     Roll for the cast first: genrdn(0,100) gives 0-99, and the cast
     succeeds when that is below the cast chance (tested further down).
     */
     value=genrdn(0,100);
     castok=0;
     resisted=0;
     added=0;
     resist=0;                       /* no elemental resistance by default */

     /* nothing to do without a caster, its record and a target */
#ifdef GCWINNT
     if (mon == NULL || kmon == NULL || plr == NULL) {
#else
     if (mon == NULL) {
          return(0);
     }
     if (kmon == NULL) {
          return(0);
     }
     if (plr == NULL) {
#endif
          return(0);
     }

     /* the monster's room must exist (the record is not used otherwise) */
     rm=get_room_data(mon->room,mon->map);
     if (rm == NULL) {
          return(0);
     }

     /* the attack slot names the spell; without a slot, spellnum does */
     if (slot != -1) {
          spl=get_spell_data(kmon->atkaccs[slot]);
     }
     else {
          spl=get_spell_data(spellnum);
     }
     if (spl == NULL) {
          return(0);
     }

     /*
     Keep the spell's number.  The spell record lives in a cache slot, and
     the calls below can load other spells into the cache, so the pointer is
     fetched again whenever its slot no longer holds this spell.
     */
     splnum=spl->number;

     /* no teleport target unless an ability slot below sets one */
     tproom=0L;
     tpmap=0L;

     /* the cast chance in percent: the slot's "min damage" field */
     if (slot != -1) {
          chance=kmon->atkmins[slot];
     }
     else {
          chance=100;
     }

     /*
     Area spells are cast by monster_cast_area(), with the slot's "max
     damage" field as the cast level.  (sic) With slot -1 the level is read
     from kmon->atkmaxs[-1], the word in front of the array (atkmins[4]).
     */
     if (spl->target != TGT_SINGLE && spl->target != TGT_SELFORSINGLE
      && spl->target != TGT_MONORSINGLE && spl->target != TGT_ANY) {
          return(monster_cast_area(mon,kmon,slot,spl->number,
                                   kmon->atkmaxs[slot]));
     }

     /* being attacked wakes the player: no more resting or meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     /* the energy this attack costs the monster */
     if (slot != -1) {
          cost=kmon->atkenergies[slot];
     }
     else {
          cost=0;
     }

     /* an attack cancels an exit from the game he has typed (X) */
     stop_users_exit(unum);

     /*
     "Spell Immunity": the player resists every spell whose level is below
     his immunity value.  The level is copied into an int first, so the
     compare is a signed one.
     */
     level=spl->level;
     if (get_user_ability_value(ABL_SPELLIMMUNE,-1,plr,0,NULL) > level) {
          resisted=1;
     }
     if (spl->number != splnum) {
          spl=get_spell_data(splnum);
     }

     /*
     Did the cast succeed?  The roll (0-99) must be below the cast chance.
     The test is the same for every spell type; the original writes it once
     for the attack types and once for the others.
     */
     switch (spl->type) {
     case SPT_GENERAL:
     default:
          if (value < chance) {
               castok=1;
          }
          break;
     case SPT_AUTOCOMBAT:
     case SPT_POISON:
     case SPT_CHANGEME:
          if (value < chance) {
               castok=1;
          }
          break;
     }

     /*
     A monster without enough energy left for the attack does nothing this
     time; the function still returns 1.
     */
#ifdef GCWINNT
     if (mon->energy >= cost) {
          /*
          The player resists when an item of his resists this spell, or, for a
          cast that succeeded, when genrdn(1,100) (1-99) comes up at or below
          half his magic resistance, capped at 97.  The magic resistance roll is
          made for "resist always" spells, and for "resist if Anti Magic" spells
          when the player has Anti Magic.
          */
          if (user_item_resists_spell(plr,spl->number)) {
               resisted=1;
          }
          else if ((spl->resmode == SRES_ALWAYS
                 || (user_has_ability(ABL_ANTIMAGIC,-1,plr)
                  && spl->resmode == SRES_ANTIMAG))
                && castok
                && genrdn(1,100) <= ((int)(plr->mr/2) > 97 ? 97
                                     : (int)(plr->mr/2))) {
               resisted=1;
          }
          if (spl->number != splnum) {
               spl=get_spell_data(splnum);
          }
          if (resisted) {
               /* resisted: tell the player, with his prompt, ... */
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("You resisted %s's cast of %s.\r",mon->name,spl->name);
               prf_prompt(unum);
               tell_user(unum);
#else
     if (mon->energy < cost) {
          calculate_secondary_stats(unum,CALC_KEEPCURRENT);
          return(1);
     }
#endif

#ifdef GCWINNT
               /* ... and everyone else in the room */
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("%s resisted %s's cast of %s.\r",plr->firstname,mon->name,
                   spl->name);
               tell_room(mon->map,mon->room,-1,unum,TRN_MEDIUM,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
#else
     /*
     The player resists when an item of his resists this spell, or, for a
     cast that succeeded, when genrdn(1,100) (1-99) comes up at or below
     half his magic resistance, capped at 97.  The magic resistance roll is
     made for "resist always" spells, and for "resist if Anti Magic" spells
     when the player has Anti Magic.
     */
     if (user_item_resists_spell(plr,spl->number)) {
          resisted=1;
     }
     else if ((spl->resmode == SRES_ALWAYS
            || (user_has_ability(ABL_ANTIMAGIC,-1,plr)
             && spl->resmode == SRES_ANTIMAG))
           && castok
           && genrdn(1,100) <= ((int)(plr->mr/2) > 97 ? 97
                                : (int)(plr->mr/2))) {
          resisted=1;
     }
     if (spl->number != splnum) {
          spl=get_spell_data(splnum);
     }
     if (resisted) {
          /* resisted: tell the player, with his prompt, ... */
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("You resisted %s's cast of %s.\r",mon->name,spl->name);
          prf_prompt(unum);
          tell_user(unum);
#endif

#ifdef GCWINNT
               /* the monster still loses half the energy (at least 1) */
               if (cost != 0) {
                    mon->energy-=(cost/2 > 1) ? cost/2 : 1;
               }
               mon->dirty=1;              /* write the monster back to WCCACMSR */
          }
          else if (!castok) {
               /* the cast failed: tell the player, with his prompt, ... */
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("The %s attempted to cast %s at you, but failed.\r",
                   mon->name,spl->name);
               prf_prompt(unum);
               tell_user(unum);
#else
          /* ... and everyone else in the room */
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("%s resisted %s's cast of %s.\r",plr->firstname,mon->name,
              spl->name);
          tell_room(mon->map,mon->room,-1,unum,TRN_MEDIUM,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
#endif

#ifdef GCWINNT
               /* ... and everyone else in the room */
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("The %s attempted to cast %s at %s, but failed.\r",
                   mon->name,spl->name,plr->firstname);
               tell_room(mon->map,mon->room,-1,unum,TRN_MEDIUM,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);

               /* again half the energy (at least 1) is used up */
               if (cost != 0) {
                    mon->energy-=(cost/2 > 1) ? cost/2 : 1;
               }
               mon->dirty=1;              /* write the monster back to WCCACMSR */
#else
          /* the monster still loses half the energy (at least 1) */
          if (cost != 0) {
               mon->energy-=(cost/2 > 1) ? cost/2 : 1;
#endif
          }
#ifdef GCWINNT
          else {
               /*
               The spell takes.  Attack spells (Auto-Combat, Poison and the "Change
               me" type) are weakened by the player's resistance to their element, in
               percent; "Normal" attacks and General spells keep their full strength.
               */
               switch (spl->type) {
               case SPT_GENERAL:
               default:
                    break;
               case SPT_AUTOCOMBAT:
               case SPT_POISON:
               case SPT_CHANGEME:
                    switch (spl->element) {
                    case ELEM_COLD:
                         resist=get_user_ability_value(ABL_COLDDEFENCE,-1,plr,0,NULL);
#else
          mon->dirty=1;              /* write the monster back to WCCACMSR */
          calculate_secondary_stats(unum,CALC_KEEPCURRENT);
          return(1);
     }
     if (!castok) {
          /* the cast failed: tell the player, with his prompt, ... */
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("The %s attempted to cast %s at you, but failed.\r",
              mon->name,spl->name);
          prf_prompt(unum);
          tell_user(unum);

          /* ... and everyone else in the room */
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("The %s attempted to cast %s at %s, but failed.\r",
              mon->name,spl->name,plr->firstname);
          tell_room(mon->map,mon->room,-1,unum,TRN_MEDIUM,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);

          /* again half the energy (at least 1) is used up */
          if (cost != 0) {
               mon->energy-=(cost/2 > 1) ? cost/2 : 1;
          }
          mon->dirty=1;              /* write the monster back to WCCACMSR */
          calculate_secondary_stats(unum,CALC_KEEPCURRENT);
          return(1);
     }

     /*
     The spell takes.  Attack spells (Auto-Combat, Poison and the "Change
     me" type) are weakened by the player's resistance to their element, in
     percent; "Normal" attacks and General spells keep their full strength.
     */
     switch (spl->type) {
     case SPT_GENERAL:
     default:
          break;
     case SPT_AUTOCOMBAT:
     case SPT_POISON:
     case SPT_CHANGEME:
          switch (spl->element) {
          case ELEM_COLD:
               resist=get_user_ability_value(ABL_COLDDEFENCE,-1,plr,0,NULL);
               break;
          case ELEM_HOT:
               resist=get_user_ability_value(ABL_HOTDEFENCE,-1,plr,0,NULL);
               break;
          case ELEM_STONE:
               resist=get_user_ability_value(ABL_RESISTSTONE,-1,plr,0,NULL);
               break;
          case ELEM_POISON:
               resist=get_user_ability_value(ABL_POISONIMMUNE,-1,plr,0,NULL);
               break;
          case ELEM_WATER:
               resist=get_user_ability_value(ABL_RESISTWATER,-1,plr,0,NULL);
               break;
          case ELEM_LIGHTNING:
               resist=get_user_ability_value(ABL_RESISTLIGHTNING,-1,plr,
                                             0,NULL);
               break;
          }
          break;
     }
     if (spl->number != splnum) {
          spl=get_spell_data(splnum);
     }

     /* the attack's full energy is used up */
     mon->dirty=1;
     mon->energy-=cost;

     /*
     Roll the spell's value.  The slot's "max damage" field is the level the
     monster casts at: the maximum rises by maxinc for every maxlvls levels
     (level*maxinc/maxlvls, whole numbers) and the minimum by mininc for
     every minlvls levels.  A minimum above the maximum is lowered to it.
     genrdn(0,n) gives 0 to n-1, so the value is minval to maxval.  A cast
     outside the attack table (slot -1) gets no level bonus.
     */
     if (spl->maxlvls > 0 && slot != -1) {
          maxadd=kmon->atkmaxs[slot]*spl->maxinc/spl->maxlvls;
     }
     else {
          maxadd=0;
     }
     if (spl->minlvls > 0 && slot != -1) {
          minadd=kmon->atkmaxs[slot]*spl->mininc/spl->minlvls;
     }
     else {
          minadd=0;
     }
     minval=spl->minval+minadd;
     maxval=spl->maxval+maxadd;
     if (minval > maxval) {
          minval=maxval;
     }
     value=genrdn(0,maxval-minval+1);
     value+=minval;

     /*
     The elemental resistance takes off its percentage (worked out in long
     arithmetic so that it cannot overflow).
     */
     value=(long)value*(100-(long)resist)/100;

     /*
     The spell's duration in rounds, raised by durinc for every durlvls
     levels of the cast.
     */
     duration=spl->duration;
     if (spl->durlvls != 0 && slot != -1) {
          duration+=kmon->atkmaxs[slot]/spl->durlvls*spl->durinc;
     }

     /*
     Apply the spell's ten ability slots in turn.  A slot with its own value
     uses it instead of the rolled value.  Each effect only reaches the
     player when the spell's target type allows a single player (Single,
     Self or Single, Any, Monster or Single; a few effects also Self); this
     is tested in every case below.  A lasting spell is put on the player
     once (added), however many slots ask for it.  When that fails before it
     has worked once, the energy is given back and the cast ends with 0.

     Nothing jumps to the label below.  It is kept because the original's
     code needs it: at a label the compiler forgets that i is 0, so it keeps
     the jump to the loop test that the original has (8:4E83).  Written as a
     plain "for (i=0 ; ...)" the jump is optimised away.
     */
     basevalue=value;
     i=0;
slots:
     for ( ; i < NRECABILS ; i++) {
          value=(spl->abilvals[i] == 0) ? basevalue : spl->abilvals[i];
          switch (spl->abilities[i]) {
          default:
               /*
               Every other ability is a lasting effect: put the spell on the
               player (once per cast) for the rolled duration.  A spell
               without a duration does nothing here.  The final 1 lets a
               stronger cast renew the spell when he has it already.  A
               negative result (no free slot, or he has the spell with an
               equal or larger value) is a refusal: the energy is given
               back and the cast ends with 0.  The other lasting-spell
               cases below do the same.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
#endif
                         break;
#ifdef GCWINNT
                    case ELEM_HOT:
                         resist=get_user_ability_value(ABL_HOTDEFENCE,-1,plr,0,NULL);
#else
                    }
                    if (!added
                     && monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,1) < 0) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    added=1;
                    break;
               }
               break;
          case ABL_TEXTBLOCK:
               /* "Trigger Text Block": run that WCCTEXT block */
               perform_text_block_as_special_co(unum,(long)value);
               break;
          case ABL_CLEARITEM:
               /* "Clear Item": that item vanishes from the room */
               erase_item_from_room(mon->room,mon->map,(long)value);
               break;
          case ABL_TELEPORTROOM:
               /* "Teleport Room": where the player is sent */
               tproom=value;
               break;
          case ABL_TELEPORTMAP:
               /* "Teleport Map": the map of that room */
               tpmap=value;
               break;
          case ABL_REMOVECURSE:
               /*
               "Remove Curse" (without a duration, cast on Self, Self or
               Single, or Any): every cursed item the player wears comes
               off.
               */
               switch (spl->target) {
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                    if (duration == 0) {
                         int j;
                         struct item *itm;

                         for (j=0 ; j < NWORN ; j++) {
                              if (plr->worn[j] != 0L) {
                                   itm=get_item_data(plr->worn[j]);
                                   /* force (1): it is cursed */
                                   if (itm != NULL
                                    && get_item_ability_value(ABL_CURSED,
                                                              0L,itm)) {
                                        remove_armour(unum,itm->name,1);
                                   }
                              }
                         }
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_FREEDOM:
               /*
               "Freedom" (without a duration): every spell on the player
               that holds or paralyses him ends.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         int j;
                         int k;
                         char found;

                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);

                         /* look at each spell in effect */
                         for (j=0 ; j < NSPELLCAST ; j++) {
                              if (plr->spells[j] == 0) {
                                   continue;
                              }
                              tspl=get_spell_data(plr->spells[j]);
                              if (tspl != NULL) {
                                   /* holds or paralyses him? */
                                   found=0;
                                   for (k=0 ; !found && k < NRECABILS ; k++) {
                                        switch (tspl->abilities[k]) {
                                        case ABL_HOLDPERSON:
                                        case ABL_PARALYZE:
                                             /* it does: end that spell */
                                             amount=plr->spellvals[j];
                                             plr->spells[j]=0;
                                             plr->spellvals[j]=0;
                                             plr->spellrnds[j]=0;
                                             perform_spell_termination_player(
                                                  unum,plr,tspl,amount,1);
                                             found=1;
                                             break;
                                        }
                                   }
                              }
                              else {
                                   /* unknown spell: clear it */
                                   plr->spells[j]=0;
                                   plr->spellvals[j]=0;
                                   plr->spellrnds[j]=0;
                              }
                         }
                    }
                    break;
               }
               break;
          case ABL_DISPELMAGIC:
               /*
               "Dispell magic" (without a duration): every spell on the
               player ends.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         int j;

                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);
                         for (j=0 ; j < NSPELLCAST ; j++) {
                              if (plr->spells[j] == 0) {
                                   continue;
                              }
                              tspl=get_spell_data(plr->spells[j]);
                              if (tspl != NULL) {
                                   /*
                                   Clear the slot first, then let the spell
                                   undo its effects (its value is passed on;
                                   the final 1 also runs what it casts on
                                   ending, inferred).
                                   */
                                   amount=plr->spellvals[j];
                                   plr->spells[j]=0;
                                   plr->spellvals[j]=0;
                                   plr->spellrnds[j]=0;
                                   perform_spell_termination_player(
                                        unum,plr,tspl,amount,1);
                              }
                              else {
                                   /* unknown spell: clear it */
                                   plr->spells[j]=0;
                                   plr->spellvals[j]=0;
                                   plr->spellrnds[j]=0;
                              }
                         }
                    }
                    break;
               }
               break;
          case ABL_DAMAGENOARMOUR:
               /*
               "Inflict Damage Ignoring Armour": without a duration the
               damage comes straight off the hit points; with one, it is a
               lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         int exp;

                         /*
                         (sic) exp is never changed, so the death below
                         shares no experience.
                         */
                         exp=0;
                         plr->hp-=value;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);

                         /*
                         Dead: the death is reported with no killer (-1)
                         and no monster victim (NOMONSTER), and the cast
                         ends with 2.
                         */
                         if (check_kill_user(plr,unum)) {
                              distribute_experience(-1,exp,unum,
                                   NOMONSTER,mon->room,mon->map);
                              return(2);
                         }

                         /*
                         He just fell to 0 HP or below: he is knocked out
                         (-1: the character is given by plr, not by a
                         channel number).
                         */
                         if (plr->hp <= 0 && plr->hp+value > 0) {
                              knock_out_user(-1,plr);
                         }
                    }
                    else {
                         /* lasting damage spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_SLAY:
               /*
               "Slay" (only for a spell whose base duration is 0): exactly
               enough damage to take the player one point below deathhp, so
               that he dies.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (spl->duration == 0) {
                         int exp;

                         /* (sic) never changed, as above */
                         exp=0;
                         if (plr->hp >= 0) {
                              value=plr->hp-deathhp+1;
                         }
                         else {
                              value=0-deathhp;
                         }
                         plr->hp-=value;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);

                         /* dead: report it and end with 2 */
                         if (check_kill_user(plr,unum)) {
                              distribute_experience(-1,exp,unum,
                                   NOMONSTER,mon->room,mon->map);
                              return(2);
                         }

                         /* he just fell to 0 HP or below: out cold */
                         if (plr->hp <= 0 && plr->hp+value > 0) {
                              knock_out_user(-1,plr);
                         }
                    }
                    break;
               }
               break;
          case ABL_DAMAGEARMOUR:
               /*
               "Inflict Damage on Armour", used here as damage that the
               player's magic resistance (MR) can soften, with or without a
               duration.  With Anti Magic, half his MR (up to 75) is taken
               off in percent; without it, half of what is above 50 (up to
               50).  When nothing is taken off, a player without Anti Magic
               takes (50-MR)% more instead.  The cast messages show the
               unsoftened value.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    {
                         int exp;
                         int pct;

                         /* (sic) never changed, as above */
                         exp=0;
                         pct=0;

                         /* the percentage taken off */
                         if (user_has_ability(ABL_ANTIMAGIC,-1,plr)) {
                              pct=plr->mr/2;
                              if (pct > 75) {
                                   pct=75;
                              }
                              else if (pct < 0) {
                                   pct=0;
                              }
                         }
                         else {
                              if ((int)plr->mr - 50 > 0) {
                                   pct=((int)plr->mr - 50)/2;
                              }
                              if (pct > 50) {
                                   pct=50;
                              }
                         }

                         /* pct now becomes the damage done */
                         if (pct == 0) {
                              if (user_has_ability(ABL_ANTIMAGIC,-1,plr)) {
                                   pct=value;
                              }
                              else {
                                   pct=50-plr->mr;
                                   pct=value*pct/100+value;
                              }
                         }
                         else {
                              pct=value-value*pct/100;
                         }
                         plr->hp-=pct;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);

                         /* dead: report it and end with 2 */
                         if (check_kill_user(plr,unum)) {
                              distribute_experience(-1,exp,unum,
                                   NOMONSTER,mon->room,mon->map);
                              return(2);
                         }

                         /* he just fell to 0 HP or below: out cold */
                         if (plr->hp <= 0 && plr->hp+pct > 0) {
                              knock_out_user(-1,plr);
                         }
                    }
                    break;
               }
               break;
          case ABL_STEALHP:
               /*
               "Steal Hit Points" (without a duration): the damage done
               heals the monster, up to its known monster's hit points.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         int exp;

                         /* (sic) never changed, as above */
                         exp=0;
                         plr->hp-=value;
                         mon->hp+=value;
                         if (mon->hp > kmon->maxhp) {
                              mon->hp=kmon->maxhp;
                         }
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);

                         /* dead: report it and end with 2 */
                         if (check_kill_user(plr,unum)) {
                              distribute_experience(-1,exp,unum,
                                   NOMONSTER,mon->room,mon->map);
                              return(2);
                         }

                         /* he just fell to 0 HP or below: out cold */
                         if (plr->hp <= 0 && plr->hp+value > 0) {
                              knock_out_user(-1,plr);
                         }
                    }
                    break;
               }
               break;
          case ABL_ENERGY:
               /*
               "Alter Energy Level": without a duration, the player's energy
               for this round changes now; with one, it is a lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         plr->energy+=value;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_SUMMON:
               /*
               "Summon Creature" (without a duration): the ability value is
               the known monster to create in the caster's room.  force (the
               final 1) sets the room's spawn rules aside.  The caster's own
               generation index is passed as the index range, which only
               matters when the value is 0 and generate_monster() picks a
               monster at random *(inferred)*.  The new monster is told to
               follow the player, not as a friend.  Everyone in the room
               sees the cast, but only for the first effect of the spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         unsigned long monnum;
                         struct actmon *newmon;

                         if (!added) {
                              monster_display_spell_success(-1,spl,
                                   mon,"everyone",value);
                         }
                         monnum=generate_monster(mon->room,mon->map,
                              -1,(long)value,kmon->genindex,
                              kmon->genindex,-1,0,1);

                         /* make the new monster go after him */
                         if (monnum > 0L) {
                              newmon=get_monster_data(monnum);
                              if (newmon != NULL) {
                                   strcpy(newmon->following,
                                          plr->firstname);
                                   newmon->friendly=0;
                                   newmon->dirty=1;
                              }
                         }
                    }
                    break;
               }
               break;
          case ABL_HUNGER:
               /*
               "Alter Hunger": without a duration, the player's food level
               changes now; with one, it is a lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         plr->hunger+=value;
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_THIRST:
               /*
               "Alter Thirst": without a duration, the player's drink level
               changes now; with one, it is a lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         plr->thirst+=value;
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_HEAL:
               /*
               "Heal": without a duration, hit points now, up to the
               player's maximum (the messages show what was really healed);
               with one, a lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         if (plr->hp+value > plr->maxhp) {
                              amount=plr->maxhp-plr->hp;
                         }
                         else {
                              amount=value;
                         }
                         plr->hp+=amount;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,amount);
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_HEALMANA:
               /*
               "Heal Mana": without a duration, mana now, up to the player's
               maximum (a negative value drains it, down to 0); with one, a
               lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         if (value > 0) {
                              if (plr->mana+value > plr->maxmana) {
                                   amount=plr->maxmana-plr->mana;
                              }
                              else {
                                   amount=value;
                              }
                         }
                         else if (plr->mana+value < 0) {
                              amount=-plr->mana;
                         }
                         else {
                              amount=value;
                         }
                         plr->mana+=amount;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,amount);
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_POISON:
               /*
               "Poison" (unless the player has Poison Immunity): his poison
               level (damage per slow tick) is raised to the value.  A spell
               with a duration is first put on him as a lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (user_has_ability(ABL_POISONIMMUNE,-1,plr)) {
#endif
                         break;
#ifdef GCWINNT
                    case ELEM_STONE:
                         resist=get_user_ability_value(ABL_RESISTSTONE,-1,plr,0,NULL);
                         break;
                    case ELEM_POISON:
                         resist=get_user_ability_value(ABL_POISONIMMUNE,-1,plr,0,NULL);
                         break;
                    case ELEM_WATER:
                         resist=get_user_ability_value(ABL_RESISTWATER,-1,plr,0,NULL);
                         break;
                    case ELEM_LIGHTNING:
                         resist=get_user_ability_value(ABL_RESISTLIGHTNING,-1,plr,
                                                       0,NULL);
#else
                    }
                    if (duration == 0) {
                         if (plr->poison < value) {
                              plr->poison=value;
                         }
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         if (plr->poison < value) {
                              plr->poison=value;
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_CUREPOISON:
               /*
               "Cure Poison": without a duration, the poison spell on the
               player ends and his poison level drops by the value (with no
               lower limit); with a duration, a lasting spell.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         terminate_user_poison_spell(unum,plr);
                         plr->poison-=value;
                         monster_display_spell_success(unum,spl,mon,
                              plr->firstname,value);
                    }
                    else {
                         /* lasting spell (once a cast) */
                         if (!added
                          && monster_add_cast_spell_to_user(unum,spl->number,
                                  duration,value,spl,mon,1) < 0) {
                              mon->energy+=cost;
                              return(0);
                         }
                         added=1;
                    }
                    break;
               }
               break;
          case ABL_KILLDEAD:
               /*
               "Kill Dead" does nothing to a player (the original tests
               the duration and breaks either way).
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
#endif
                         break;
                    }
                    break;
               }
#ifdef GCWINNT
               if (spl->number != splnum) {
                    spl=get_spell_data(splnum);
               }

               /* the attack's full energy is used up */
               mon->dirty=1;
               mon->energy-=cost;

               /*
               Roll the spell's value.  The slot's "max damage" field is the level the
               monster casts at: the maximum rises by maxinc for every maxlvls levels
               (level*maxinc/maxlvls, whole numbers) and the minimum by mininc for
               every minlvls levels.  A minimum above the maximum is lowered to it.
               genrdn(0,n) gives 0 to n-1, so the value is minval to maxval.  A cast
               outside the attack table (slot -1) gets no level bonus.
               */
               if (spl->maxlvls > 0 && slot != -1) {
                    maxadd=kmon->atkmaxs[slot]*spl->maxinc/spl->maxlvls;
               }
               else {
                    maxadd=0;
               }
               if (spl->minlvls > 0 && slot != -1) {
                    minadd=kmon->atkmaxs[slot]*spl->mininc/spl->minlvls;
               }
               else {
                    minadd=0;
               }
               minval=spl->minval+minadd;
               maxval=spl->maxval+maxadd;
               if (minval > maxval) {
                    minval=maxval;
               }
               value=genrdn(0,maxval-minval+1);
               value+=minval;

               /*
               The elemental resistance takes off its percentage (worked out in long
               arithmetic so that it cannot overflow).
               */
               value=(long)value*(100-(long)resist)/100;

               /*
               The spell's duration in rounds, raised by durinc for every durlvls
               levels of the cast.
               */
               duration=spl->duration;
               if (spl->durlvls != 0 && slot != -1) {
                    duration+=kmon->atkmaxs[slot]/spl->durlvls*spl->durinc;
               }

               /*
               Apply the spell's ten ability slots in turn.  A slot with its own value
               uses it instead of the rolled value.  Each effect only reaches the
               player when the spell's target type allows a single player (Single,
               Self or Single, Any, Monster or Single; a few effects also Self); this
               is tested in every case below.  A lasting spell is put on the player
               once (added), however many slots ask for it.  When that fails before it
               has worked once, the energy is given back and the cast ends with 0.

               Nothing jumps to the label below.  It is kept because the original's
               code needs it: at a label the compiler forgets that i is 0, so it keeps
               the jump to the loop test that the original has (8:4E83).  Written as a
               plain "for (i=0 ; ...)" the jump is optimised away.
               */
               basevalue=value;
               i=0;
slots:
               for ( ; i < NRECABILS ; i++) {
                    if (spl->abilvals[i] == 0) {
                         value=basevalue;
                    }
                    else {
                         value=spl->abilvals[i];
                    }
                    switch (spl->abilities[i]) {
                    default:
                         /*
                         Every other ability is a lasting effect: put the spell on the
                         player (once per cast) for the rolled duration.  A spell
                         without a duration does nothing here.  The final 1 lets a
                         stronger cast renew the spell when he has it already.  A
                         negative result (no free slot, or he has the spell with an
                         equal or larger value) is a refusal: the energy is given
                         back and the cast ends with 0.  The other lasting-spell
                         cases below do the same.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (!added
                               && monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,1) < 0) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              added=1;
                              break;
                         }
                         break;
                    case ABL_TEXTBLOCK:
                         /* "Trigger Text Block": run that WCCTEXT block */
                         perform_text_block_as_special_command(unum,(long)value);
                         break;
                    case ABL_CLEARITEM:
                         /* "Clear Item": that item vanishes from the room */
                         erase_item_from_room(mon->room,mon->map,(long)value);
                         break;
                    case ABL_TELEPORTROOM:
                         /* "Teleport Room": where the player is sent */
                         tproom=value;
                         break;
                    case ABL_TELEPORTMAP:
                         /* "Teleport Map": the map of that room */
                         tpmap=value;
                         break;
                    case ABL_REMOVECURSE:
                         /*
                         "Remove Curse" (without a duration, cast on Self, Self or
                         Single, or Any): every cursed item the player wears comes
                         off.
                         */
                         switch (spl->target) {
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                              if (duration == 0) {
                                   int j;
                                   struct item *itm;

                                   for (j=0 ; j < NWORN ; j++) {
                                        if (plr->worn[j] != 0L) {
                                             itm=get_item_data(plr->worn[j]);
                                             /* force (1): it is cursed */
                                             if (itm != NULL
                                              && get_item_ability_value(ABL_CURSED,
                                                                        0L,itm)) {
                                                  remove_armour(unum,itm->name,1);
                                             }
                                        }
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_FREEDOM:
                         /*
                         "Freedom" (without a duration): every spell on the player
                         that holds or paralyses him ends.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   int j;
                                   int k;
                                   char found;

                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);

                                   /* look at each spell in effect */
                                   for (j=0 ; j < NSPELLCAST ; j++) {
                                        if (plr->spells[j] == 0) {
                                             continue;
                                        }
                                        tspl=get_spell_data(plr->spells[j]);
                                        if (tspl != NULL) {
                                             /* holds or paralyses him? */
                                             found=0;
                                             for (k=0 ; !found && k < NRECABILS ; k++) {
                                                  switch (tspl->abilities[k]) {
                                                  case ABL_HOLDPERSON:
                                                  case ABL_PARALYZE:
                                                       /* it does: end that spell */
                                                       val=plr->spellvals[j];
                                                       plr->spells[j]=0;
                                                       plr->spellvals[j]=0;
                                                       plr->spellrnds[j]=0;
                                                       perform_spell_termination_player_upkeep(
                                                            unum,plr,tspl,val,1);
                                                       found=1;
                                                       break;
                                                  }
                                             }
                                        }
                                        else {
                                             /* unknown spell: clear it */
                                             plr->spells[j]=0;
                                             plr->spellvals[j]=0;
                                             plr->spellrnds[j]=0;
                                        }
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_DISPELMAGIC:
                         /*
                         "Dispell magic" (without a duration): every spell on the
                         player ends.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   int j;

                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);
                                   for (j=0 ; j < NSPELLCAST ; j++) {
                                        if (plr->spells[j] == 0) {
                                             continue;
                                        }
                                        tspl=get_spell_data(plr->spells[j]);
                                        if (tspl != NULL) {
                                             /*
                                             Clear the slot first, then let the spell
                                             undo its effects (its value is passed on;
                                             the final 1 also runs what it casts on
                                             ending, inferred).
                                             */
                                             val=plr->spellvals[j];
                                             plr->spells[j]=0;
                                             plr->spellvals[j]=0;
                                             plr->spellrnds[j]=0;
                                             perform_spell_termination_player_upkeep(
                                                  unum,plr,tspl,val,1);
                                        }
                                        else {
                                             /* unknown spell: clear it */
                                             plr->spells[j]=0;
                                             plr->spellvals[j]=0;
                                             plr->spellrnds[j]=0;
                                        }
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_DAMAGENOARMOUR:
                         /*
                         "Inflict Damage Ignoring Armour": without a duration the
                         damage comes straight off the hit points; with one, it is a
                         lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   int exp;

                                   /*
                                   (sic) exp is never changed, so the death below
                                   shares no experience.
                                   */
                                   exp=0;
                                   plr->hp-=value;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);

                                   /*
                                   Dead: the death is reported with no killer (-1)
                                   and no monster victim (NOMONSTER), and the cast
                                   ends with 2.
                                   */
                                   if (check_kill_user(plr,unum)) {
                                        distribute_experience(-1,exp,unum,
                                             NOMONSTER,mon->room,mon->map);
                                        return(2);
                                   }

                                   /*
                                   He just fell to 0 HP or below: he is knocked out
                                   (-1: the character is given by plr, not by a
                                   channel number).
                                   */
                                   if (plr->hp <= 0 && plr->hp+value > 0) {
                                        knock_out_user(-1,plr);
                                   }
                              }
                              else {
                                   /* lasting damage spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_SLAY:
                         /*
                         "Slay" (only for a spell whose base duration is 0): exactly
                         enough damage to take the player one point below deathhp, so
                         that he dies.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (spl->duration == 0) {
                                   int exp;

                                   /* (sic) never changed, as above */
                                   exp=0;
                                   if (plr->hp >= 0) {
                                        value=plr->hp-deathhp+1;
                                   }
                                   else {
                                        value=0-deathhp;
                                   }
                                   plr->hp-=value;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);

                                   /* dead: report it and end with 2 */
                                   if (check_kill_user(plr,unum)) {
                                        distribute_experience(-1,exp,unum,
                                             NOMONSTER,mon->room,mon->map);
                                        return(2);
                                   }

                                   /* he just fell to 0 HP or below: out cold */
                                   if (plr->hp <= 0 && plr->hp+value > 0) {
                                        knock_out_user(-1,plr);
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_DAMAGEARMOUR:
                         /*
                         "Inflict Damage on Armour", used here as damage that the
                         player's magic resistance (MR) can soften, with or without a
                         duration.  With Anti Magic, half his MR (up to 75) is taken
                         off in percent; without it, half of what is above 50 (up to
                         50).  When nothing is taken off, a player without Anti Magic
                         takes (50-MR)% more instead.  The cast messages show the
                         unsoftened value.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              {
                                   int exp;
                                   int pct;

                                   /* (sic) never changed, as above */
                                   exp=0;
                                   pct=0;

                                   /* the percentage taken off */
                                   if (user_has_ability(ABL_ANTIMAGIC,-1,plr)) {
                                        pct=plr->mr/2;
                                        if (pct > 75) {
                                             pct=75;
                                        }
                                        else if (pct < 0) {
                                             pct=0;
                                        }
                                   }
                                   else {
                                        if ((int)plr->mr - 50 > 0) {
                                             pct=((int)plr->mr - 50)/2;
                                        }
                                        if (pct > 50) {
                                             pct=50;
                                        }
                                   }

                                   /* pct now becomes the damage done */
                                   if (pct == 0) {
                                        if (user_has_ability(ABL_ANTIMAGIC,-1,plr)) {
                                             pct=value;
                                        }
                                        else {
                                             pct=50-plr->mr;
                                             pct=value*pct/100+value;
                                        }
                                   }
                                   else {
                                        pct=value-value*pct/100;
                                   }
                                   plr->hp-=pct;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);

                                   /* dead: report it and end with 2 */
                                   if (check_kill_user(plr,unum)) {
                                        distribute_experience(-1,exp,unum,
                                             NOMONSTER,mon->room,mon->map);
                                        return(2);
                                   }

                                   /* he just fell to 0 HP or below: out cold */
                                   if (plr->hp <= 0 && plr->hp+pct > 0) {
                                        knock_out_user(-1,plr);
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_STEALHP:
                         /*
                         "Steal Hit Points" (without a duration): the damage done
                         heals the monster, up to its known monster's hit points.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   int exp;

                                   /* (sic) never changed, as above */
                                   exp=0;
                                   plr->hp-=value;
                                   mon->hp+=value;
                                   if (mon->hp > kmon->maxhp) {
                                        mon->hp=kmon->maxhp;
                                   }
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);

                                   /* dead: report it and end with 2 */
                                   if (check_kill_user(plr,unum)) {
                                        distribute_experience(-1,exp,unum,
                                             NOMONSTER,mon->room,mon->map);
                                        return(2);
                                   }

                                   /* he just fell to 0 HP or below: out cold */
                                   if (plr->hp <= 0 && plr->hp+value > 0) {
                                        knock_out_user(-1,plr);
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_ENERGY:
                         /*
                         "Alter Energy Level": without a duration, the player's energy
                         for this round changes now; with one, it is a lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   plr->energy+=value;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_SUMMON:
                         /*
                         "Summon Creature" (without a duration): the ability value is
                         the known monster to create in the caster's room.  force (the
                         final 1) sets the room's spawn rules aside.  The caster's own
                         generation index is passed as the index range, which only
                         matters when the value is 0 and generate_monster() picks a
                         monster at random *(inferred)*.  The new monster is told to
                         follow the player, not as a friend.  Everyone in the room
                         sees the cast, but only for the first effect of the spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   unsigned long monnum;
                                   struct actmon *newmon;

                                   if (!added) {
                                        monster_display_spell_success(-1,spl,
                                             mon,"everyone",value);
                                   }
                                   monnum=generate_monster(mon->room,mon->map,
                                        -1,(long)value,kmon->genindex,
                                        kmon->genindex,-1,0,1);

                                   /* make the new monster go after him */
                                   if (monnum > 0L) {
                                        newmon=get_monster_data(monnum);
                                        if (newmon != NULL) {
                                             strcpy(newmon->following,
                                                    plr->firstname);
                                             newmon->friendly=0;
                                             newmon->dirty=1;
                                        }
                                   }
                              }
                              break;
                         }
                         break;
                    case ABL_HUNGER:
                         /*
                         "Alter Hunger": without a duration, the player's food level
                         changes now; with one, it is a lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   plr->hunger+=value;
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_THIRST:
                         /*
                         "Alter Thirst": without a duration, the player's drink level
                         changes now; with one, it is a lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   plr->thirst+=value;
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_HEAL:
                         /*
                         "Heal": without a duration, hit points now, up to the
                         player's maximum (the messages show what was really healed);
                         with one, a lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   if (plr->hp+value > plr->maxhp) {
                                        amount=plr->maxhp-plr->hp;
                                   }
                                   else {
                                        amount=value;
                                   }
                                   plr->hp+=amount;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,amount);
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_HEALMANA:
                         /*
                         "Heal Mana": without a duration, mana now, up to the player's
                         maximum (a negative value drains it, down to 0); with one, a
                         lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   if (value > 0) {
                                        if (plr->mana+value > plr->maxmana) {
                                             amount=plr->maxmana-plr->mana;
                                        }
                                        else {
                                             amount=value;
                                        }
                                   }
                                   else if (plr->mana+value < 0) {
                                        amount=-plr->mana;
                                   }
                                   else {
                                        amount=value;
                                   }
                                   plr->mana+=amount;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,amount);
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_POISON:
                         /*
                         "Poison" (unless the player has Poison Immunity): his poison
                         level (damage per slow tick) is raised to the value.  A spell
                         with a duration is first put on him as a lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (user_has_ability(ABL_POISONIMMUNE,-1,plr)) {
                                   break;
                              }
                              if (duration == 0) {
                                   if (plr->poison < value) {
                                        plr->poison=value;
                                   }
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   if (plr->poison < value) {
                                        plr->poison=value;
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_CUREPOISON:
                         /*
                         "Cure Poison": without a duration, the poison spell on the
                         player ends and his poison level drops by the value (with no
                         lower limit); with a duration, a lasting spell.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   terminate_user_poison_spell(unum,plr);
                                   plr->poison-=value;
                                   monster_display_spell_success(unum,spl,mon,
                                        plr->firstname,value);
                              }
                              else {
                                   /* lasting spell (once a cast) */
                                   if (!added
                                    && monster_add_cast_spell_to_user(unum,spl->number,
                                            duration,value,spl,mon,1) < 0) {
                                        mon->energy+=cost;
                                        return(0);
                                   }
                                   added=1;
                              }
                              break;
                         }
                         break;
                    case ABL_KILLDEAD:
                         /*
                         "Kill Dead" does nothing to a player (the original tests
                         the duration and breaks either way).
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              break;
                         }
                         break;
                    case ABL_DETECTMAGIC:
                         /* "Detect Magic" does nothing to a player, as above */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              break;
                         }
                         break;
                    case ABL_ALTERHP:
                         /*
                         "Alter HP" (with a duration only): put the spell on the
                         player (without renewing one he has already: the final 0),
                         then raise his maximum and current hit points.  Taking the
                         change back when the spell ends is left to the spell's
                         termination code *(inferred)*.  The stat change is made for
                         every such slot of the spell, also when the spell was added
                         by an earlier slot.
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->maxhp=plr->maxhp+value;
                                   plr->hp+=value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused (added is always 0 here) */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_INTELLECT:
                         /*
                         "Alter Intellect" (with a duration only),
                         exactly like "Alter HP" above
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->intel=plr->intel+value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_WISDOM:
                         /*
                         "Alter Wisdom" (with a duration only),
                         exactly like "Alter HP" above
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->wil=plr->wil+value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_STRENGTH:
                         /*
                         "Alter Strength" (with a duration only),
                         exactly like "Alter HP" above
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->str=plr->str+value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_HEALTH:
                         /*
                         "Alter Health" (with a duration only),
                         exactly like "Alter HP" above
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->hea=plr->hea+value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_AGILITY:
                         /*
                         "Alter Agility" (with a duration only),
                         exactly like "Alter HP" above
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->agi=plr->agi+value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_CHARM:
                         /*
                         "Alter Charm" (with a duration only),
                         exactly like "Alter HP" above
                         */
                         switch (spl->target) {
                         case TGT_SINGLE:
                         case TGT_SELF:
                         case TGT_SELFORSINGLE:
                         case TGT_ANY:
                         case TGT_MONORSINGLE:
                              if (duration == 0) {
                                   break;
                              }
                              if (added
                               || monster_add_cast_spell_to_user(unum,spl->number,
                                       duration,value,spl,mon,0) >= 0) {
                                   added=1;
                                   plr->cha=plr->cha+value;
                                   calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                              }
                              else if (!added) {
                                   /* refused: give the energy back */
                                   mon->energy+=cost;
                                   return(0);
                              }
                              break;
                         case TGT_DIVAREA:
                         case TGT_DIVAREAINCL:
                         case TGT_DIVATTACK:
                         case TGT_DIVPARTY:
                         case TGT_FULLAREA:
                         case TGT_FULLATTACK:
                         case TGT_FULLPARTY:
                              /* area targets: nothing here */
                              break;
                         }
                         break;
                    case ABL_ENSLAVE:
                         break;
                    case ABL_NONE:
                    case ABL_EVILINCOMBAT:
                         /* empty slots and these do nothing here */
#else
               break;
          case ABL_DETECTMAGIC:
               /* "Detect Magic" does nothing to a player, as above */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
#endif
                         break;
                    }
#ifndef GCWINNT
                    break;
#endif
               }
#ifdef GCWINNT

               /*
               A Teleport Room/Teleport Map spell sends the player to that room, when
               both were given and the map's add-on is activated (the map number is
               the add-on's number, inferred).  He lets go of anyone he drags, his
               party breaks up (stop_following() with -1: all his followers), and he
               is moved there (0: the move goes into his trail).
               */
               if (tproom != 0L && tpmap != 0L && is_addon_activated(tpmap)) {
                    plr->dragging=-1;
                    stop_following(unum,-1);
                    set_user_location(unum,tproom,tpmap,0);
#else
               break;
          case ABL_ALTERHP:
               /*
               "Alter HP" (with a duration only): put the spell on the
               player (without renewing one he has already: the final 0),
               then raise his maximum and current hit points.  Taking the
               change back when the spell ends is left to the spell's
               termination code *(inferred)*.  The stat change is made for
               every such slot of the spell, also when the spell was added
               by an earlier slot.
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->maxhp=plr->maxhp+value;
                         plr->hp+=value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused (added is always 0 here) */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
#endif
               }
#ifndef GCWINNT
               break;
          case ABL_INTELLECT:
               /*
               "Alter Intellect" (with a duration only),
               exactly like "Alter HP" above
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->intel=plr->intel+value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_WISDOM:
               /*
               "Alter Wisdom" (with a duration only),
               exactly like "Alter HP" above
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->wil=plr->wil+value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_STRENGTH:
               /*
               "Alter Strength" (with a duration only),
               exactly like "Alter HP" above
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->str=plr->str+value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_HEALTH:
               /*
               "Alter Health" (with a duration only),
               exactly like "Alter HP" above
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->hea=plr->hea+value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_AGILITY:
               /*
               "Alter Agility" (with a duration only),
               exactly like "Alter HP" above
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->agi=plr->agi+value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_CHARM:
               /*
               "Alter Charm" (with a duration only),
               exactly like "Alter HP" above
               */
               switch (spl->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (duration == 0) {
                         break;
                    }
                    if (added
                     || monster_add_cast_spell_to_user(unum,spl->number,
                             duration,value,spl,mon,0) >= 0) {
                         added=1;
                         plr->cha=plr->cha+value;
                         calculate_secondary_stats(unum,CALC_KEEPCURRENT);
                    }
                    else if (!added) {
                         /* refused: give the energy back */
                         mon->energy+=cost;
                         return(0);
                    }
                    break;
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                    /* area targets: nothing here */
                    break;
               }
               break;
          case ABL_NONE:
          case ABL_ENSLAVE:
          case ABL_EVILINCOMBAT:
               /* empty slots and these do nothing here */
               break;
#endif
          }
#ifndef GCWINNT
     }

     /*
     A Teleport Room/Teleport Map spell sends the player to that room, when
     both were given and the map's add-on is activated (the map number is
     the add-on's number, inferred).  He lets go of anyone he drags, his
     party breaks up (stop_following() with -1: all his followers), and he
     is moved there (0: the move goes into his trail).
     */
     if (tproom != 0L && tpmap != 0L && is_addon_activated(tpmap)) {
          plr->dragging=-1;
          stop_following(unum,-1);
          set_user_location(unum,tproom,tpmap,0);
#endif
     }

     /* the spell may have changed his stats: work them out again */
     calculate_secondary_stats(unum,CALC_KEEPCURRENT);
     return(1);
}

/*
The "rob" monster attack (monster.atktypes[] value 3).  The combat code
(LJNCOMBT's attack_monster_user() at 9:53F1) calls this when a monster
picks a robbing attack.  In this version robbing is not implemented: the
function ignores all of its arguments and always returns 0.  A non-zero
result would end the monster's turn (9:53FD); on 0 the caller goes on
and makes a normal attack instead when the monster's first attack is a
normal one (atktypes[0] == 1, 9:5408).
*/
char EXPORT
monster_rob_user(                  /* a monster tries to rob a player      */
struct actmon *mon,                /*   the robbing monster                */
struct monster *km,                /*   its known-monster record           */
int slot,                          /*   attack slot used (0..4)            */
int usrnum,                        /*   victim's channel                   */
struct player *plr)                /*   victim's character                 */
{
     /* robbing is a stub in 1.11p: never steals anything */
     return(0);
}

/*
Lets monsters that are following a player come along when that player
walks out of a room.  move_user() (LJNUTIL, 2:5B92) calls it after a
successful move, with the map and room the player left and the direction
he took.  move_user() calls it only for a player who was seen leaving,
not for one who slipped away unseen (its flag "unseen").

For each of the room's NROOMMONS monster slots it loads the active
monster; if the monster's "following" name is the player's first name,
it rolls 0-99 (genrdn(0,100)) against the monster's follow chance
(followpct) and, on success, moves the monster through the same exit
with move_monster() (usrnum -1: no player channel, and follow 0).

The room record is looked up again on every pass: move_monster() may
load other rooms into the cache and so move this one out of its slot,
which would leave rm pointing at another room.  The map/room numbers in
the slot are checked first to avoid a needless reload.
*/
void EXPORT
handle_following_monsters(         /* followers go with a moving player    */
int usrnum,                        /*   channel of the player who moved    */
long mapno,                        /*   map of the room left               */
long roomno,                       /*   room left                          */
int dir)                           /*   direction the player went          */
{
     struct room *rm;              /* the room the player left             */
     int i;                        /* monster slot of that room            */
     struct actmon *mon;           /* the monster in that slot             */
     struct player *plr;           /* the player who left                  */

     rm=get_room_data(roomno,mapno);
     plr=get_player(usrnum);
     /* nothing to do without the room or the player */
     if (rm == NULL || plr == NULL) {
          return;
     }
     i=0;
     do {
          /* make sure rm still holds the room left (see above) */
#ifdef GCWINNT
          if (rm->roomnum != roomno || mapno != rm->mapnum) {
#else
          if (rm->roomnum != roomno || rm->mapnum != mapno) {
#endif
               rm=get_room_data(roomno,mapno);
          }
          if (rm->monsters[i] != 0) {
               mon=get_monster_data(rm->monsters[i]);
               /*
               A monster that is following this player goes along with
               a chance of followpct percent.
               */
               if (mon != NULL && sameas(plr->firstname,mon->following)
                && genrdn(0,100) < mon->followpct) {
                    move_monster(mon->number,dir,-1,0);
               }
          }
          i++;
     } while (i < NROOMMONS);
}

/*
Gives the monsters in a player's room a free attack on him, when the
player tries to leave a room (move_user(), LJNUTIL, calls it at 2:5485
before the move, and only for a player who is seen leaving, as above).
One roll of 0-99 (genrdn(0,100)) is made for the whole room; a monster
takes its chance when its follow chance (followpct) is at least that
roll.

Which monsters attack depends on their alignment:
  - Good, Neutral and Lawful Good monsters, and Angels (montype
    MTYPE_ANGEL), only attack a player they are already following, and
    only when they are not his friend (actmon.friendly);
  - all others attack anyone they are not following as a friend, except
    that a Lawful Evil monster leaves a player alone once he has 80 or
    more evil points (one of its own kind, inferred).
The first monster that attacks raises the player's count of attackers
and fights one round through attack_monster_user() (LJNCOMBT); then the
loop stops.  It also stops as soon as the player has any attacker.

Returns 1 when the player lost a life during the attack (his "lives"
count changed); move_user() then skips the move (2:548F jumps past it,
inferred).  Returns 0 otherwise.
*/
char EXPORT
give_monsters_a_free_attack(       /* monsters strike a fleeing player     */
int usrnum)                        /*   channel of the player leaving      */
{
     struct player *plr;           /* the player who is leaving            */
     struct actmon *mon;           /* the monster in the slot              */
     struct room *rm;              /* the room he is leaving               */
     int i;                        /* monster slot of that room            */
     char died;                    /* result: 1 = he lost a life           */
     int roll;                     /* follow roll for the whole room       */
     int lives;                    /* his lives before the attacks         */

     plr=get_player(usrnum);
     died=0;
     /* one follow-chance roll for the whole room */
     roll=genrdn(0,100);
     if (plr != NULL) {
          /* remember the lives count to spot a death below */
          lives=plr->lives;
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL) {
               /* try each monster slot until someone attacks the player */
               for (i=0 ; i < NROOMMONS && plr->attackers < 1 ; i++) {
                    if (rm->monsters[i] == 0) {
                         continue;
                    }
                    mon=get_monster_data(rm->monsters[i]);
                    if (mon == NULL || mon->followpct < roll) {
                         continue;
                    }
                    if (mon->alignment != ALIGN_LAWFULGOOD
                     && mon->alignment != ALIGN_GOOD
                     && mon->alignment != ALIGN_NEUTRAL
                     && mon->montype != MTYPE_ANGEL) {
                         /*
                         The evil alignments attack anyone they are not
                         following as a friend; but a Lawful Evil
                         monster spares a player with 80 or more evil
                         points.
                         */
                         if (mon->alignment != ALIGN_LAWFULEVIL
                          || plr->evil < 80) {
#ifdef GCWINNT
                              if (sameas(mon->following,plr->firstname)) {
                                   if (!mon->friendly) {
                                        plr->attackers++;
                                        attack_monster_user(mon->number,usrnum);
                                        break;
                                   }
                              }
                              else {
#else
                              if (!sameas(mon->following,plr->firstname)
                               || !mon->friendly) {
                                   /* strike: one round of combat */
#endif
                                   plr->attackers++;
                                   attack_monster_user(mon->number,usrnum);
                                   break;
                              }
                         }
                    }
                    else {
                         /*
                         good monsters only attack the player they
                         follow, and not as his friend
                         */
                         if (sameas(mon->following,plr->firstname)
                          && !mon->friendly) {
                              /* strike: one round of combat */
                              plr->attackers++;
                              attack_monster_user(mon->number,usrnum);
                              break;
                         }
                    }
               }
          }
          /* a lost life means the player died: tell the caller */
          if (plr->lives != lives) {
               died=1;
          }
     }
     return(died);
}

/*
Checks whether a confused monster loses its turn.  The background
monster update (medium_update_monster() in LJNBKGND, six call sites)
calls it, before the monster acts (inferred).

A monster with the Confusion ability (ABL_CONFUSION, its value a percent
chance) is confused this time when a roll of 0-99 (genrdn(0,100)) comes
out below that value.
The room is then told about it: with the text of the WCCMSG record named
by the monster's Confuse Message ability (ABL_CONFUSEMSG; the message's
second line, msgs[1], with the monster's name for %s), or with the
built-in "%s looks around stupidly and foams at the mouth!" when there
is no such message.

Returns 1 when the monster is confused (it should do nothing this
round), 0 otherwise.
*/
char EXPORT
check_monster_confusion(           /* does confusion stop this monster?    */
struct actmon *mon)                /*   the active monster                 */
{
     int val;                      /* ability value, then message number   */
     struct mudmsg *msg;           /* its Confuse Message record           */
#ifdef GCWINNT
     if (mon == NULL) {
          return(0);
     }
     /* the Confusion ability's value is the chance in percent */
     val=get_monster_ability_value(ABL_CONFUSION,0L,mon,NULL);
     if (val > 0) {
          if (genrdn(0,100) < val) {
               /* confused: build the room message with prf() */
               val=get_monster_ability_value(ABL_CONFUSEMSG,0L,mon,
                                             NULL);
               if (val != 0) {
                                   msg=get_message_data((long)val);
                                   if (msg != NULL) {
                                        prf(msg->msgs[1],mon->name);
                                        prf("\r");
                                        tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                        return(1);
                                   }
                              }
                              prf("%s looks around stupidly and foams at the "
                              "mouth!\r",mon->name);
                              tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,TRB_ALL,
                                        TELL_PROMPT,TELL_NOCOLOR);
                              return(1);
#else

     if (mon != NULL) {
          /* the Confusion ability's value is the chance in percent */
          val=get_monster_ability_value(ABL_CONFUSION,0L,mon,NULL);
          if (val > 0) {
               if (genrdn(0,100) < val) {
                    /* confused: build the room message with prf() */
                    val=get_monster_ability_value(ABL_CONFUSEMSG,0L,mon,
                                                  NULL);
                    if (val != 0) {
                         msg=get_message_data((long)val);
                         if (msg != NULL) {
                              /* the monster's own text (room's line) */
                              prf(msg->msgs[1],mon->name);
                              prf("\r");
                         }
                         else {
                              prf("%s looks around stupidly and foams at "
                                  "the mouth!\r",mon->name);
                         }
                    }
                    else {
                         prf("%s looks around stupidly and foams at the "
                             "mouth!\r",mon->name);
                    }
                    /* tell everyone in the room, blinded players too */
                    tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
                    return(1);
               }
#endif
          }
     }
     return(0);
}

/*
Takes an active monster out of the game without a kill, for example when
a player's summoned angels are dismissed (dismiss_users_angels() in
LJNUTIL) or when the background update retires a monster
(fast_update_monster() in LJNBKGND).  Unlike check_kill_monster() it
drops no coins or items and casts no death spell.

In order it:
  - lowers the spawn counters of the room that generated the monster
    (nummonsters) and of its controlling room (areacount), so that new
    monsters can be generated there;
  - takes the monster out of the monster list of the room it is in;
  - lowers the known monster's alive count, and when settime is set
    also notes today's date and time as its "last killed" time (which
    starts the wait for monsters with a regeneration time, inferred);
  - deletes its WCCACMSR record and puts its active number on the free
    list for get_unique_active_monster_number().
*/
void
remove_active_monster(             /* remove a monster from the game       */
struct actmon *mon,                /*   the active monster                 */
int settime)                       /*   1 = record the kill date and time  */
{
     struct room *rm;              /* room being updated                   */
     struct monster *kmon;         /* known monster of this one            */
     struct amonfree *node;        /* new free-list node                   */
     long num;                     /* its active number                    */
     int i;                        /* loop counter                         */
#ifndef GCWINNT

#endif
     /* the room where the monster was generated */
     rm=get_room_data(mon->genroom,mon->map);
     if (rm != NULL) {
          /* one fewer monster generated by this room */
          if (rm->nummonsters > 0) {
               rm->changed=1;
               rm->nummonsters--;
          }
          /*
          Rooms grouped under a controlling room share an area monster
          count, which is kept in the controlling room.
          */
          if (rm->ctlroom != 0) {
               if (rm->roomnum == rm->ctlroom) {
                    /* this room is the controlling room itself */
                    if (rm->areacount > 0) {
                         rm->changed=1;
                         rm->areacount--;
                    }
               }
               else {
                    rm=get_room_data(rm->ctlroom,mon->map);
                    if (rm != NULL && rm->areacount > 0) {
                         rm->changed=1;
                         rm->areacount--;
                    }
               }
          }
     }
     /* take the monster out of the monster list of its current room */
     rm=get_room_data(mon->room,mon->map);
     if (rm != NULL) {
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] == mon->number) {
                    rm->changed=1;
                    rm->monsters[i]=0;
               }
          }
     }
     /* one fewer of this kind alive */
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon != NULL && kmon->curalive > 0) {
          kmon->dirty=1;
          kmon->curalive--;
          if (settime) {
               /* note when it was last "killed" */
               kmon->killdate=today();
               kmon->killtime=now();
          }
     }
     /*
     Active number 65535 (NOACTNUM) marks a monster without a WCCACMSR
     record: there is nothing to delete or free (inferred).
     */
     num=mon->number;
     if (mon->number == NOACTNUM) {
          return;
     }
     /* delete the record; if that fails the number cannot be reused */
     if (delete_monster(mon->number) != 0) {
          return;
     }
     /*
     Put the freed number at the head of the free list.  If no node can
     be allocated the sysop is warned on the console; the code then goes
     on to use the NULL node anyway (sic: original has no return here).
     */
     node=(struct amonfree *)alczer(sizeof(struct amonfree));
     if (node == NULL) {
#ifdef GCWINNT
          shocst("MajorMud - Warning unable to create node",
                 spr("Please reset your %s","WCCACMS2.DAT"));
#else
          shocst("MajorMud - Warning unable to create node",
                 spr("Please reset your %s","WCCACMSR.DAT"));
#endif
     }
     node->next=NULL;
     node->prev=NULL;
     node->number=num;
     if (freehead == NULL) {
          /* the list was empty: the node is both head and tail */
          freehead=node;
#ifdef GCWINNT
                    freetail=freehead;
               }
               else {
                    freehead->prev=node;
                    node->next=freehead;
#else
          freetail=node;
     }
     else {
          /* link it in front of the old head */
          freehead->prev=node;
          node->next=freehead;
#endif
          freehead=node;
     }
}

/*
A monster casts a spell on itself (spell target "self"), for example a
healing or protection spell, or a summoning.  It is called from
the spell dispatcher monster_cast_spell_by_number() below.

The spell's value is rolled between the spell's minimum and maximum
value, each raised with the cast level: the minimum by
level*mininc/minlvls and the maximum by level*maxinc/maxlvls (integer
division; no bonus when minlvls or maxlvls is 0).  A minimum above the
maximum is lowered to it.  Then the room is told that the monster cast
it on "itself", through monster_display_spell_success().

Then:
  - a spell with a duration is recorded on the monster
    (add_spell_effect_to_monster()), and each Poison ability (ABL_POISON)
    of the spell adds its value to the monster's poison;
  - a spell without a duration is applied at once: each Summon Creature
    ability (ABL_SUMMON) generates the known monster numbered by its
    value in the monster's room.
An ability whose own value is 0 uses the rolled spell value instead.
*/
STATIC void
monster_cast_self_spell(           /* a monster casts a spell on itself    */
struct actmon *mon,                /*   the casting monster                */
struct monster *km,                /*   its known-monster record (unused)  */
struct spell *spell,               /*   the spell cast                     */
char level)                        /*   cast level                         */
{
     int maxadd;                   /* maximum raised by the cast level     */
     int minval;                   /* spell's minimum value at level       */
     int value;                    /* the rolled spell value               */
     int i;                        /* ability slot                         */
     int minadd;                   /* minimum raised by the cast level     */
     int maxval;                   /* spell's maximum value at level       */
     int abval;                    /* this slot's value, or the roll       */

     /* level bonus to the maximum value */
     if (spell->maxlvls > 0) {
          maxadd=level*spell->maxinc/spell->maxlvls;
     }
     else {
          maxadd=0;
     }
     /* the minimum value with its level bonus */
     if (spell->minlvls > 0) {
          minadd=level*spell->mininc/spell->minlvls;
     }
     else {
          minadd=0;
     }
     minval=spell->minval+minadd;
     maxval=spell->maxval+maxadd;
     if (minval > maxval) {
          minval=maxval;
     }
     /*
     Roll the value: genrdn(0,maxval-minval+1) plus minval.  genrdn()
     gives 0 up to one less than its second argument, so the value runs
     from minval to maxval.
     */
     value=genrdn(0,maxval-minval+1);
     value+=minval;
     /* tell the room (no player is the target, hence -1) */
     monster_display_spell_success(-1,spell,mon,"itself",value);
     if (spell->duration != 0) {
          /* a lasting spell: record it on the monster */
          add_spell_effect_to_monster(mon,spell,spell->duration,value);
          for (i=0 ; i < NRECABILS ; i++) {
               /* an ability value of 0 means "use the rolled value" */
               if (spell->abilvals[i] == 0) {
                    abval=value;
               }
               else {
                    abval=spell->abilvals[i];
               }
               switch (spell->abilities[i]) {
#ifdef GCWINNT
               default:
                    break;
#endif
               case ABL_POISON:
                    /* Poison: add the value to the monster's poison */
                    mon->dirty=1;
                    mon->poison+=abval;
                    break;
               }
          }
     }
     else {
          /* an instant spell: apply its abilities now */
          for (i=0 ; i < NRECABILS ; i++) {
               /* an ability value of 0 means "use the rolled value" */
               if (spell->abilvals[i] == 0) {
                    abval=value;
               }
               else {
                    abval=spell->abilvals[i];
               }
               switch (spell->abilities[i]) {
               case ABL_SUMMON:
                    /*
                    Summon the known monster numbered by the value into
                    the caster's room: any montype (-1), level range
                    0..65000 (any), no owner (-1), not an ally, and
                    forced (1: generated even if the room's limits
                    would not allow it, inferred).
                    */
                    generate_monster(mon->room,mon->map,-1,(long)abval,0,
                                     ANYGENIDX,-1,0,1);
                    break;
               }
          }
     }
}

/*
A monster casts one of its spells by number.  It is called from the
function monster_cast_random_spell() below, when the monster picks one
of its "spells after combat rounds".  The spell's target type decides
how it is cast:
  - Self, Self or Single, Monster: on the monster itself
    (monster_cast_self_spell());
  - Single, Monster or Single: on the player it is fighting, through
    monster_cast(), when there is such a player;
  - every area type (Divided/Full Area, Attack Area, Party Area, Any,
    Item): on the whole room through monster_cast_area().
In both monster_cast() and monster_cast_area() the attack slot is -1,
meaning "not one of the monster's melee attacks" (inferred).  Unknown
spell numbers and target types above TGT_FULLPARTY do nothing.
*/
STATIC void
#ifdef GCWINNT
monster_cast_spell_by_number(      /* a monster casts a spell by number    */
USHORT spellnum,                     /*   spell number (WCCSPELS)            */
char level,                        /*   cast level                         */
struct monster *km,                /*   the caster's known-monster record  */
struct actmon *mon,                /*   the casting monster                */
int usrnum,                        /*   channel of the player it fights    */
struct player *plr)                /*   that player, NULL none             */
#else
monster_cast_spell_by_number(      /* a monster casts a spell by number    */
int spellnum,                      /*   spell number (WCCSPELS)            */
char level,                        /*   cast level                         */
struct monster *km,                /*   the caster's known-monster record  */
struct actmon *mon,                /*   the casting monster                */
int usrnum,                        /*   channel of the player it fights    */
struct player *plr)                /*   that player, NULL none             */
#endif
{
     struct spell *spl;            /* the spell record                     */
#ifndef GCWINNT

#endif
     spl=get_spell_data(spellnum);
     if (spl == NULL) {
          return;
     }
     switch (spl->target) {
     case TGT_SELF:
     case TGT_SELFORSINGLE:
     case TGT_MONSTER:
          /* spells a monster can only use on itself */
          monster_cast_self_spell(mon,km,spl,level);
          break;
     case TGT_SINGLE:
     case TGT_MONORSINGLE:
          /* a single target: the player the monster is fighting */
          if (plr != NULL) {
               monster_cast(mon,km,-1,usrnum,plr,spellnum);
          }
          break;
     case TGT_DIVAREA:
     case TGT_DIVAREAINCL:
     case TGT_ANY:
     case TGT_ITEM:
     case TGT_DIVATTACK:
     case TGT_DIVPARTY:
     case TGT_FULLAREA:
     case TGT_FULLATTACK:
     case TGT_FULLPARTY:
          /* everything else is cast on the whole room */
          monster_cast_area(mon,km,-1,spellnum,level);
          break;
     }
}

/*
Gives a monster the chance to cast one of its "spells after combat
rounds" (monster.spells[], up to NMONSPELLS of them).  attack_monster_user()
(LJNCOMBT, 9:6360) calls it during a monster's combat round.

One roll of 0-99 (genrdn(0,100)) picks the spell: spellpcts[] holds
cumulative chances,
so the first slot whose chance is above the roll is cast, at that slot's
level (spelllvls[]).  When the roll is above every slot's chance, or the
monster has no spells (spells[0] is 0), nothing is cast.
*/
void
monster_cast_random_spell(         /* maybe cast a spell after a round     */
struct monster *km,                /*   the monster's known-monster record */
struct actmon *mon,                /*   the active monster                 */
int usrnum,                        /*   channel of the player it fights    */
struct player *plr)                /*   that player                        */
{
     int roll;                     /* the roll that picks a spell          */
     int slot;                     /* chosen spell slot, NMONSPELLS none   */
     int i;                        /* spell slot being tested              */

     slot=NMONSPELLS;              /* NMONSPELLS = no spell picked         */
     if (km != NULL && mon != NULL && plr != NULL && km->spells[0] != 0) {
          roll=genrdn(0,100);
          /* the first slot whose cumulative chance beats the roll */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (km->spellpcts[i] > roll) {
                    slot=i;
                    break;
               }
          }
          if (slot != NMONSPELLS) {
               monster_cast_spell_by_number(km->spells[slot],
                                            km->spelllvls[slot],km,mon,
                                            usrnum,plr);
          }
     }
}

/*
Checks whether a player's weapon can hurt a monster that has the
"Required to hit" ability (ABL_REQTOHIT): a monster that only weapons
with a matching value can harm (inferred from the ability name).  The
combat code calls it before a player's blow (attack_user_monster() in
LJNCOMBT, 9:3AE9).

A monster without the ability can always be hit.  Otherwise the player
must wield a weapon, and the weapon's own Required to hit value must be
exactly the monster's.  Returns 1 when the blow can land, 0 when not.
*/
char
user_can_hit_monster(              /* can this player's weapon hurt it?    */
struct player *plr,                /*   the attacking player               */
struct actmon *mon,                /*   the monster attacked               */
struct monster *km)                /*   its known-monster record           */
{
     int req;                      /* monster's Required to hit value      */

     req=get_monster_ability_value(ABL_REQTOHIT,0L,mon,km);
     if (req != 0) {
          /* bare hands never meet a requirement */
          if (plr->weapon == 0L) {
               return(0);
          }
          /* the weapon must carry exactly the same value */
          return(get_item_ability_value(ABL_REQTOHIT,plr->weapon,NULL) == req);
     }
     return(1);
}

/*
The spell version of user_can_hit_monster(): checks whether a spell can
affect a monster that has the "Required to hit" ability
(ABL_REQTOHIT).  LJNSPELL calls it when it checks a monster as a spell
target (13:117A) and when it casts at one (13:9697).  A monster without
the ability can always be affected; otherwise the spell's own Required
to hit value must be exactly the monster's.  Returns 1 when the spell
can affect the monster, 0 when not.
*/
char
spell_can_hit_monster(             /* can this spell affect the monster?   */
struct actmon *mon,                /*   the target monster                 */
struct monster *km,                /*   its known-monster record           */
struct spell *spell)               /*   the spell cast                     */
{
     int req;                      /* monster's Required to hit value      */

     req=get_monster_ability_value(ABL_REQTOHIT,0L,mon,km);
     if (req != 0) {
          return(get_spell_ability_value(ABL_REQTOHIT,0,spell) == req);
     }
     return(1);
}

/*
Rebuilds the free list of active-monster numbers from the WCCACMSR file.
LJNBUFF's preload_and_generate_buffers() (10:0376) calls it while the
module starts, with lastnum the highest active number in use (inferred
from the caller).

Every number from 1 up to (not including) lastnum that has no WCCACMSR
record is put on the free list, so that get_unique_active_monster_number()
hands those gaps out again before it issues new numbers.  Number 65535
is skipped: it marks a monster without a record, as it does in the
function remove_active_monster().  The newest node goes in at the head,
so the lowest numbers end up at the tail and are reused first.

When it is done the console shows "Built active list (n)".  Returns 0;
returns 1 at once if a list node cannot be allocated (the list built so
far is kept).
*/
int
#ifdef GCWINNT
build_free_monster_list(           /* collect unused active numbers        */
unsigned lastnum)                      /*   highest active number in use       */
#else
build_free_monster_list(           /* collect unused active numbers        */
long lastnum)                      /*   highest active number in use       */
#endif
{
     unsigned long num;            /* active number being tested           */
     long cnt;                     /* numbers put on the list              */
     struct amonfree *node;        /* new free-list node                   */
     struct actmon mon;            /* record read to test a number         */
#ifndef GCWINNT

#endif
     cnt=0L;
#ifdef GCWINNT
     dfaSetBlk(acmonbb);
     for (num=1L ; lastnum > num ; num++) {
#else
     setbtv(acmonbb);
     for (num=1L ; num < lastnum ; num++) {
#endif
          /* a number with a record is in use */
#ifdef GCWINNT
          if (dfaAcqEQ(&mon,&num,0)) {
#else
          if (acqbtv(&mon,&num,0)) {
#endif
               continue;
          }
          /* NOACTNUM (65535) is never a real active number */
          if (num == NOACTNUM) {
               continue;
          }
          cnt++;
          node=(struct amonfree *)alczer(sizeof(struct amonfree));
          if (node == NULL) {
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               return(1);
          }
          node->number=num;
          node->next=NULL;
          node->prev=NULL;
          if (freehead == NULL) {
               /* the list was empty: the node is both head and tail */
               freehead=node;
               freetail=node;
          }
          else {
               /* link it in front of the old head */
               freehead->prev=node;
               node->next=freehead;
               freehead=node;
          }
     }
     /* (sic) cnt is a long printed with %d: right only below 32768 */
     shocst("MajorMUD",spr("Built active list (%d)",cnt));
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(0);
}

/*
The sysop's report on active-monster numbers, from the sysop command
menu (cmd_sysop() in LJNCMDB, 23:290E).  It appends the figures to the
file listdmp.txt with the date and time, and shows them to the sysop:
  - Max Active: the highest number in WCCACMSR
    (get_last_active_monster_number());
  - Last Unique: the last number issued (lastactnum);
  - Db Usage: brand-new numbers issued since start-up (newnums) and
    their share of all numbers handed out;
  - Node Usage: numbers reused from the free list (reusednums) and
    their share;
  - Node Count: numbers waiting on the free list now, and (on screen
    only) what share of Max Active they are;
  - Head / Current: the newest and the oldest number on the free list
    (the oldest is the one handed out next).
The file also gets the whole free list from head to tail ("n->n->n").

(sic) All of these numbers are longs, but the format strings print them
with %d, which takes one 16-bit word.  So each %d shows only the low
word of a count, and in "%d ... %d" pairs the second %d shows the high
word of the first value instead of the second value: "Last Unique" and
the percentages come out wrong (0 while the counts stay below 65536).
*/
void
dump_active_monster_stats(void)    /* sysop report on active numbers       */
{
     struct amonfree *node;        /* free-list node being counted         */
     unsigned long lastnum;        /* highest number in WCCACMSR           */
     unsigned long dbpct;          /* share of new numbers, percent        */
     unsigned long nodepct;        /* share of reused numbers, percent     */
     unsigned long total;          /* all numbers handed out               */
     unsigned long cnt;            /* nodes on the free list               */
     unsigned long cntpct;         /* nodes as share of lastnum            */
     FILE *fp;                     /* listdmp.txt                          */

     lastnum=get_last_active_monster_number();
     /* every number handed out since start-up, new or reused */
     total=newnums+reusednums;
     cnt=0L;
     fp=fopen("listdmp.txt","a");
     /* the shares of new and reused numbers, in percent */
     if (total != 0L) {
          if (newnums != 0L) {
               dbpct=newnums*100L/total;
          }
          else {
               dbpct=0L;
          }
          if (reusednums != 0L) {
               nodepct=reusednums*100L/total;
          }
          else {
               nodepct=0L;
          }
     }
     else {
          nodepct=0L;
          dbpct=0L;
     }
     /* count the nodes on the free list */
     if (freehead != NULL) {
          for (node=freehead ; node->next != NULL ; node=node->next) {
               cnt++;
          }
          cnt++;                   /* the tail node itself                 */
     }
     /* the free list's size as a share of the highest number in use */
     if (cnt != 0L) {
          cntpct=cnt*100L/lastnum;
     }
     else {
          cntpct=0L;
     }
     /* the report in the file (see (sic) above about the %d's) */
     fprintf(fp,"Ran at %s %s:\n",ncdate(today()),nctime(now()));
     fprintf(fp,"STATS:");
     fprintf(fp,"\tMax Active: %d Last Unique: %d\n",lastnum,lastactnum);
     fprintf(fp,"\tDb Usage: %d (%d%%)\n",newnums,dbpct);
     fprintf(fp,"\tNode Usage: %d (%d%%)\n",reusednums,nodepct);
     fprintf(fp,"Node Count: %d\n",cnt);
     if (freehead != NULL && freetail != NULL) {
          fprintf(fp,"Head: %lu Current: %lu\n",freehead->number,
                  freetail->number);
     }
     fprintf(fp,"List:");
     /* the same report on the sysop's screen */
     prf("Active Monster Usage Stats:\r");
     prf("Max Active: %d Last Unique: %d\r",lastnum,lastactnum);
     prf("Db Usage: %d (%d%%)\r",newnums,dbpct);
     prf("Node Usage: %d (%d%%)\r",reusednums,nodepct);
     prf("Node Count: %d (%d%%)\r",cnt,cntpct);
     if (freehead != NULL && freetail != NULL) {
          prf("Head: %s Current: %s\r",spr("%lu",freehead->number),
              spr("%lu",freetail->number));
     }
     tell_user(usrnum);
     /* finally the whole free list, head to tail, in the file */
     if (freehead != NULL) {
          for (node=freehead ; node->next != NULL ; node=node->next) {
               fprintf(fp,"%d->",node->number);
          }
          fprintf(fp,"%d",node->number);
     }
     fprintf(fp,"\n");
     fclose(fp);
}
