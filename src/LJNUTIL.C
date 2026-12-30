/***************************************************************************
 *                                                                         *
 *   LJNUTIL.C                                                             *
 *                                                                         *
 *   Player and game-world core of MajorMUD: loading and creating          *
 *   characters, experience and levels, moving players between rooms       *
 *   (walking, sneaking, being dragged), the monster and item lists of     *
 *   rooms, death handling, rolled and secondary stats, the inventory,     *
 *   spell book and worn armour, shops (buy, sell, appraise), the bank     *
 *   (deposit, withdraw, borrow, repay), groups and following, tracking,   *
 *   ranks, training, currency conversion, light levels, encumbrance,      *
 *   robbing, and the checks whether a character may use an item or a      *
 *   spell.  It also holds the add-on checks: is_addon_activated() tests a *
 *   sysop's add-on activation codes against the BBS registration number,  *
 *   and get_addon_name() names each add-on.  Almost every other part of   *
 *   the module calls into this file, the command handlers (LJNCMDA,       *
 *   LJNCMDB) most of all.                                                 *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

#define NEXPLEVELS  26             /* levels with their own exptable[] row */
#define NKAICACHE   60             /* size of the kai power cache          */
#define PLAYER_VERSION 22          /* version of the player record (1.11p) */
#define TOURN_ON    2              /* tournament play is on (as in LJNLOG) */
#define EVIL_OUTLAW 40             /* evil points from which a player is   */
                                   /*   an Outlaw (LEGAL_OUTLAW)           */
#define LAWFUL_FORCED (-10)        /* player.lawful of a forced lawful one */
#define MAXLIVES    9              /* lives at the start, and the most     */
#define STARTSTAT   5              /* every stat of a new character        */

/* rank in a party (player.rank), set by the FRONTRANK, BACKRANK, MIDRANK */
#define RANK_MIDDLE 0              /* middle of the party; also no party   */
#define RANK_FRONT  1              /* front rank                           */
#define RANK_BACK   2              /* back rank                            */

/* legal levels: the values of get_legal_level() (defined in LJNEVIL) */
#define LEGAL_NEUTRAL  0           /* -50 to 29 evil points                */
#define LEGAL_SEEDY    1           /* 30 to 39                             */
#define LEGAL_OUTLAW   2           /* 40 to 79                             */
#define LEGAL_CRIMINAL 3           /* 80 to 119                            */
#define LEGAL_VILLAIN  4           /* 120 to 209                           */
#define LEGAL_FIEND    5           /* 210 and more                         */
#define LEGAL_GOOD     6           /* -200 to -51                          */
#define LEGAL_SAINT    7           /* below -200                           */

/* flags of find_item_in_inventory() (as in LJNFIND) */
#define SRCH_INVENTORY 0x0004      /* anything the player carries          */
#define SRCH_UNWORN    0x0008      /*   only carried items not in use      */
#define SRCH_WORN      0x0040      /*   only items in use (worn, lit, ...) */

/* kind argument of add_evil_points() for the two kinds of robbery */
#define KIND_ROBBERY  1            /* a robbery the victim noticed (inf.)  */
#define KIND_NOSTAR   2            /* a robbery without the evil star      */

/* functions only this file uses (no other object calls them) */
STATIC void reduce_level_to_exp(struct player *p);
#ifdef GCWINNT
STATIC int toggle_user_spare_flag(int usrnum);
#else
STATIC int toggle_user_flag_d4(int usrnum);
#endif
STATIC int rename_user(int usrnum,char *name);
STATIC char get_user_statline(int usrnum);
STATIC char get_user_display_mode(int usrnum);

/*
The file's variables, in the order they lie in its data segment (seg35).
The initialised ones come first (0000-0237), then the uninitialised kai
power cache (0238-02AF); the string literals start at seg35:02B0 ("Your %s
has been removed.\r").  The compiler puts every variable that is not a
char on an even offset, so the unused bytes at seg35:0003, 0085 and 020F
are alignment padding, not variables.

Two stretches of the initialised data are not declared up here.  The seven
light descriptions of get_light_level() (0212-022D) are a static array
inside that function.  And seg35:022E-0237 is the compiler's own hidden
copy of the initialiser of a local array in user_can_use(); it is written
by the compiler where that function stands in the file, so it needs no
declaration.
*/

/*
Credits charged per coin borrowed from the bank, and given back per coin
repaid (the amount is counted in copper, the purse it is added to):
borrow_gold() takes amount*10 credits as collateral with odedcrd(),
repay_gold() returns them (seg35:0000, word read and sign-
extended at 2:B0B9, 2:B0D9, 2:B224, 2:B24C).
*/
static int loancrdrate=10;         /* credits held per coin borrowed       */

/*
Set by user_can_use_spell() (2:EC2E) when a spell's level is above the
character's, cleared by user_can_use() (2:E4CF).  The shop list
(display_shop_items, LJNDISP 11:6A1A) reads it to write " (Too powerful)"
instead of " (You can't use)" (seg35:0002).
*/
char toopowerful=0;                /* last refusal: level too low          */

/*
Experience growth per level, used by calc_exp_needed() (2:24E5, 2:24F6).
The experience a level needs starts from a base set by the class and race
experience percentage, and for each step i below the level (i = 0, 1, ...)
it is multiplied by exptable[i][0] and divided by exptable[i][1] (both
read sign-extended, so int).  Only rows 0-25 are read (the table is used
while i < NEXPLEVELS, 2:24D9); from step 26 on the factor is fixed at
115/100, from step 53 on 110/100 and from step 61 on 105/100.  Rows 26-31
are present in the data but never read (seg35:0004-0083).
*/
static int exptable[32][2]={
     {1,1},                        /*   step  0: x1.00                     */
     {40,20},                      /*   step  1: x2.00                     */
     {44,24},                      /*   step  2: x1.83                     */
     {44,24},                      /*   step  3: x1.83                     */
     {48,28},                      /*   step  4: x1.71                     */
     {48,28},                      /*   step  5: x1.71                     */
     {52,32},                      /*   step  6: x1.62                     */
     {52,32},                      /*   step  7: x1.62                     */
     {56,36},                      /*   step  8: x1.56                     */
     {56,36},                      /*   step  9: x1.56                     */
     {60,40},                      /*   step 10: x1.50                     */
     {60,40},                      /*   step 11: x1.50                     */
     {65,45},                      /*   step 12: x1.44                     */
     {65,45},                      /*   step 13: x1.44                     */
     {70,50},                      /*   step 14: x1.40                     */
     {70,50},                      /*   step 15: x1.40                     */
     {75,55},                      /*   step 16: x1.36                     */
     {50,40},                      /*   step 17: x1.25                     */
     {50,40},                      /*   step 18: x1.25                     */
     {50,40},                      /*   step 19: x1.25                     */
     {50,40},                      /*   step 20: x1.25                     */
     {50,40},                      /*   step 21: x1.25                     */
     {50,40},                      /*   step 22: x1.25                     */
     {50,40},                      /*   step 23: x1.25                     */
     {50,40},                      /*   step 24: x1.25                     */
     {23,20},                      /*   step 25: x1.15                     */
     {23,20},                      /*   step 26: x1.15, never read         */
     {23,20},                      /*   step 27: x1.15, never read         */
     {23,20},                      /*   step 28: x1.15, never read         */
     {23,20},                      /*   step 29: x1.15, never read         */
     {23,20},                      /*   step 30: x1.15, never read         */
     {23,20}                       /*   step 31: x1.15, never read         */
};

/*
Movement state that drag_user() and sneak() set around their call of
move_user(), which then words the messages and the checks for a dragged or
sneaking player (2:35C9-35EC, 2:3606-361E, read in move_user from 2:3BC0
on).
*/
static char movedrag=0;            /* move_user() call is a drag           */
static int dragvictim=-1;          /* user number dragged, -1 if none      */
static char movesneak=0;           /* move_user() call is a sneak          */

/*
Add-on names returned by get_addon_name() (2:3A0E-3A64; addon numbers in
the comments).  They are char arrays, not string literals: they lie here
among the initialised variables, not in the string section.  The original
probably declared them as static locals of get_addon_name() (inferred from
their place); file-scope statics give the same bytes.  Arrays are not
aligned, so the byte after the last one (seg35:020F) is padding before
the int that follows.
*/
/* add-on 2: Dragon's Teeth */
static char addon_dragonsteeth[]="Dragon's Teeth add-on";
/* add-on any other number */
static char addon_unknown[]=
     "appropriate addon (and upgrade to the latest MajorMUD "
     "Version - most likely not available yet)";
/* add-on 8: Strangers in the Night */
static char addon_strangers[]="Strangers in the Night add-on";
/* add-on 3: The Cursed Ruins */
static char addon_cursedruins[]="The Cursed Ruins add-on";
/* add-on 6: Terror from Below */
static char addon_terror[]="Terror from Below add-on";
/* add-on 9: The Rising Dawn */
static char addon_risingdawn[]="The Rising Dawn add-on";
/* add-on 12: The Sands of Time */
static char addon_sandsoftime[]="The Sands of Time";
/* add-on 16: Savage Lands */
static char addon_savagelands[]="Savage Lands add-on";
/* add-on 15: A Call to Arms */
static char addon_calltoarms[]="A call to Arms ";
/* add-on 17: Prophecy of Plague */
static char addon_prophecy[]="Prophecy of Plague ";
/* add-on 14: not released */
static char addon_unnamed[]="Unnamed (not yet released)";
/* add-on 13: not released */
static char addon_quests[]="MajorMud Quests (not yet released)";
/* add-on 4: not released */
static char addon_guilds[]="MajorMud Guilds (not yet released)";

/*
Nesting depth of dispose_of_item_in_room() (2:5FB0-60E1): it can end up
calling itself while it finds a place for an item, and gives up once five
calls are active.  Explicitly initialised (it lies among the initialised
variables).  Probably a static local of that function in the original
(inferred from its place).
*/
static int disposedepth=0;         /* dispose_of_item_in_room() calls      */

/*
Kai power cache: the numbers of every spell whose magery is Kai (spell
+0xD1 == MAGERY_KAI), built by build_kai_power_cache() at start-up (zeroed
with rep stosw at 2:C5AA, filled at 2:C5E4; a Kai spell that fills the
last slot is reported as "kai power cache too small"), then read by
update_kai_powers()
(2:C648), which goes through all 60 slots and puts every Kai spell of the
player's level or below into his spell book.  Unused slots stay 0.
Uninitialised data.
*/
static unsigned kaicache[NKAICACHE];                   /* kai spell numbers */

/*
Checks everything a character is wearing or wielding and takes off any
item the character is no longer allowed to use.  The evil-point code
(add_evil_points and attempt_to_forgive, LJNEVIL) calls it whenever a
character's legal standing changes, and load_player() runs it when a
character enters the realm.  user_can_use() looks at the legal level (it
calls get_legal_level() at 2:E56B), so an item whose abilities restrict
it by alignment (Good, Evil, Neutral and so on) can stop being usable.

Each of the NWORN worn slots and then the weapon slot is checked with
user_can_use().  An item that fails is taken off: its abilities are taken
back from the character (unequip_apply_item_abilities), the player is
told "Your <item> has been removed.", and the slot is emptied.  A slot
whose item number no longer exists in the item file is simply emptied,
without a message.  Only the worn or wielded slot is cleared; this
function does not touch the character's item list.
*/
void EXPORT
update_allowed_worn_items(         /* take off items no longer allowed     */
struct player *plr,                /*   the character to check             */
int unum)                          /*   his user number (for messages)     */
{
     int i;                        /* worn-item slot                       */
     struct item *itm;             /* the item in that slot                */

     /* go through every worn-item slot (armour, rings, cloaks and so on) */
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] != 0L) {
               itm=get_item_data(plr->worn[i]);
               if (itm != NULL) {
#ifdef GCWINNT
                    if (!user_can_use(plr,itm)) {
                         itm=get_item_data(plr->worn[i]);
                         unequip_apply_item_abilities(unum,plr,itm);
                         prf("Your %s has been removed.\r",itm->name);
                         tell_user(unum);
                         plr->worn[i]=0L;
#else
                    /* still allowed: leave this item where it is */
                    if (user_can_use(plr,itm)) {
                         continue;
#endif
                    }
#ifndef GCWINNT
                    /*
                    Not allowed any more: take back the item's abilities
                    and tell the player.  The item record is looked up a
                    second time first, as the original does.
                    */
                    itm=get_item_data(plr->worn[i]);
                    unequip_apply_item_abilities(unum,plr,itm);
                    prf("Your %s has been removed.\r",itm->name);
                    tell_user(unum);
#endif
               }
#ifdef GCWINNT
               else {
                    plr->worn[i]=0L;
               }
#else
               /* empty the slot (also when the item no longer exists) */
               plr->worn[i]=0L;
#endif
          }
     }
     /* the same check for the wielded weapon */
     if (plr->weapon != 0L) {
          itm=get_item_data(plr->weapon);
          if (itm != NULL) {
#ifdef GCWINNT
               if (!user_can_use(plr,itm)) {
                    itm=get_item_data(plr->weapon);
                    prf("Your %s has been removed.\r",itm->name);
                    tell_user(unum);
                    unequip_apply_item_abilities(unum,plr,itm);
                    plr->weapon=0L;
#else
               /* still allowed: keep wielding it */
               if (user_can_use(plr,itm)) {
                    return;
#endif
               }
#ifndef GCWINNT
               /*
               Not allowed: tell the player, then take back the weapon's
               abilities (for the weapon the message comes first, the
               reverse of the worn slots above).
               */
               itm=get_item_data(plr->weapon);
               prf("Your %s has been removed.\r",itm->name);
               tell_user(unum);
               unequip_apply_item_abilities(unum,plr,itm);
#endif
          }
#ifdef GCWINNT
          else {
               plr->weapon=0L;
          }
#else
          /* nothing wielded any more */
          plr->weapon=0L;
#endif
     }
}

/*
Takes away levels a character has not earned: as long as his experience
is below what his current level needs, his level is lowered by one.  It
stops at level 1.  The experience a level needs comes from
new_calc_exp_needed(), which takes the level and the sum of the class's
and the race's experience percentages; experience is kept as two numbers
(billions, and the rest below a billion), so the comparison is done on
both parts.

Each level taken away also sets the character's unspent character points
to -1 and clears his random hit points (player.randomhp, the hit points
rolled when training), which makes the game retrain the character the
next time he enters the realm (inferred from the message that
convert_old_abilities() shows before it calls this function).

Two callers, both in this file: convert_old_abilities() below, after it
has taken experience away from a character (2:0609), and load_player()
right after restructure_experience() (2:0AB1).
*/
STATIC void
reduce_level_to_exp(               /* lower level to match the experience  */
struct player *plr)                /*   the character                      */
{
     struct class *cls;            /* his class                            */
     struct race *rac;             /* his race                             */
#ifdef GCWINNT
     struct bigexp *needed;   /* huge, see the note in the loop       */
#else
     struct bigexp huge *needed;   /* huge, see the note in the loop       */
#endif
     char lowered;                 /* 1 = a level was taken away           */

     /* level 1 is as low as a character can go */
     if (plr->level == 1) {
          return;
     }
     /* the class and race set the experience percentage */
     cls=get_class_data(plr->class);
     rac=get_race_data(plr->race);
     if (cls != NULL && rac != NULL) {
          do {
               /*
               Experience the current level needs.  new_calc_exp_needed()
               takes level-1: the number of level steps above level 1.
               It allocates the result, which is freed below.
               */
               needed=new_calc_exp_needed(plr->level-1,cls->exp+rac->exp);
               /*
               Needs more than the character has?  Compare the billions
               first, and the rest only when the billions are equal.  If
               so, take one level away and mark him for retraining.

               needed is declared huge because only then does the
               compiler keep needed->expbil in a stack temporary for the
               second test, as the original code does (2:0226, reloaded
               at 2:0242); a plain far pointer reads it again.  The two
               identical blocks are merged into one by the compiler
               (2:0277).
               */
               if (needed->expbil > plr->expbil) {
                    plr->level=plr->level-1;
                    plr->cp=-1;            /* retrain: no character points */
                    plr->randomhp=0;       /* retrain: hit points rerolled */
                    lowered=1;
               }
#ifdef GCWINNT
               else if (needed->expbil == plr->expbil) {
                    if (needed->exprem > plr->exprem) {
                         plr->level=plr->level-1;
                         plr->cp=-1;
                         plr->randomhp=0;
                         lowered=1;
                    }
                    else {
                         lowered=0;
                    }
#else
               else if (needed->expbil == plr->expbil
                     && needed->exprem > plr->exprem) {
                    plr->level=plr->level-1;
                    plr->cp=-1;            /* retrain: no character points */
                    plr->randomhp=0;       /* retrain: hit points rerolled */
                    lowered=1;
#endif
               }
               else {
                    /* he has enough for this level: stop here */
                    lowered=0;
               }
               /* (sic) the result is not freed here; see below */
          } while (lowered && plr->level > 1);
     }
     /*
     (sic) Free the experience result.  Only the last one is freed: every
     pass of the loop above allocates a new one and drops the previous,
     so each level taken away leaks one small allocation.  When the class
     or race does not exist, needed has never been set and an
     uninitialised pointer is passed to galfree().
     */
     galfree(needed);
}

/*
Brings a character made under an older version of MajorMUD up to date
with the current ability numbers.  load_player() runs it on every record
it reads, and the sysop can run it by hand with the sysop command
VERIFY ABILITIES <user> (cmd_sysop, LJNCMDB 23:4BB4).

First every ability slot of the character holding one of ten abilities
(Alter Defence Value, Alter Damage, Alter AV (Bless), Stealth, Dodge,
Alter Critical Hit Chance, Mana, Spellcasting, Alter Backstab Min. and
Max. Damage) is emptied.  Then those abilities are given back according
to the values of the eight "Quest type" abilities, with
add_user_ability() (which adds to an ability the character already has).
So the abilities a character carries himself are rebuilt from his quest
record at the current amounts (inferred: they are quest rewards):

     Quest type one = 2            Alter Defence Value +1
     Quest type two >= 8, three >= 8 or four >= 4
                                   a reward that depends on the class
     Quest type five = 2           Spellcasting +1
     Quest type six = 2            Alter AV (Bless) +3
     Quest type seven = 3          Alter Critical Hit Chance +1,
                                   Spellcasting +2
     Quest type seven = 2          35,000,000 experience is taken away,
                                   the levels no longer earned are lost
                                   and Quest type seven is removed, so
                                   the red dragon ruby quest has to be
                                   done again
     Quest type eight = 2          Dodge +1

The meaning of the quest values is inferred from the code and from the
message text; which quest each value stands for is not known.
*/
void
convert_old_abilities(             /* convert old abilities to new ones    */
struct player *plr)                /*   the character to convert           */
{
     int quest1,quest2,quest3,quest4,quest5,quest6,quest7,quest8;
     int i;                        /* ability slot                         */

     /* values of the "Quest type" abilities, 0 when not carried */
     quest1=0;
     quest2=0;
     quest3=0;
     quest4=0;
     quest5=0;
     quest6=0;
     quest7=0;
     quest8=0;
     if (plr == NULL) {
          return;
     }
     /*
     Go through the character's ability slots: remove the abilities that
     characters no longer carry themselves, and note the quest values.
     */
     for (i=0 ; i < NABILITY ; i++) {
          switch (plr->abils[i]) {
          case ABL_DEFENCE:
          case ABL_DAMAGE:
          case ABL_AVBLESS:
          case ABL_STEALTH:
          case ABL_DODGE:
          case ABL_CRITICAL:
          case ABL_MANA:
          case ABL_SPELLCASTING:
          case ABL_BACKSTABMIN:
          case ABL_BACKSTABMAX:
               /* obsolete on a character: empty the slot */
               plr->abils[i]=0;
               plr->abilvals[i]=0;
               break;
          /* the quest abilities stay; only their values are noted */
          case ABL_QUEST1:
               quest1=plr->abilvals[i];
               break;
          case ABL_QUEST2:
               quest2=plr->abilvals[i];
               break;
          case ABL_QUEST3:
               quest3=plr->abilvals[i];
               break;
          case ABL_QUEST4:
               quest4=plr->abilvals[i];
               break;
          case ABL_QUEST5:
               quest5=plr->abilvals[i];
               break;
          case ABL_QUEST6:
               quest6=plr->abilvals[i];
               break;
          case ABL_QUEST7:
               quest7=plr->abilvals[i];
               break;
          case ABL_QUEST8:
               quest8=plr->abilvals[i];
               break;
          }
     }
     /* quest one completed: defence bonus */
     if (quest1 == 2) {
          add_user_ability(plr,ABL_DEFENCE,1);
     }
     /*
     Quests two, three or four far enough along: a reward that depends on
     the class.  The class numbers are WCCCLASS record numbers 1 to 15;
     other numbers get nothing.  The names in the comments are those of
     the game data that ships with the module (WCCUPDAT.DAT); a sysop can
     rename classes, so the code goes by number only.
     */
     if (quest2 >= 8 || quest3 >= 8 || quest4 >= 4) {
          switch (plr->class) {
          case 1:                  /* Warrior                              */
          case 2:                  /* Witchunter                           */
          case 3:                  /* Paladin                              */
          case 15:                 /* Mystic                               */
               /* fighters: more damage */
               add_user_ability(plr,ABL_DAMAGE,1);
               break;
          case 4:                  /* Cleric                               */
          case 11:                 /* Warlock                              */
               /* fighting casters: defence and mana */
               add_user_ability(plr,ABL_DEFENCE,1);
               add_user_ability(plr,ABL_MANA,6);
               break;
          case 5:                  /* Priest                               */
          case 12:                 /* Mage                                 */
          case 13:                 /* Druid                                */
               /* pure casters: spellcasting and more mana */
               add_user_ability(plr,ABL_SPELLCASTING,1);
               add_user_ability(plr,ABL_MANA,10);
               break;
          case 6:                  /* Missionary                           */
          case 9:                  /* Bard                                 */
          case 10:                 /* Gypsy                                */
               /* sneaking casters: backstab, stealth and some mana */
               add_user_ability(plr,ABL_BACKSTABMIN,6);
               add_user_ability(plr,ABL_BACKSTABMAX,6);
               add_user_ability(plr,ABL_STEALTH,1);
               add_user_ability(plr,ABL_MANA,4);
               break;
          case 7:                  /* Ninja                                */
          case 8:                  /* Thief                                */
          case 14:                 /* Ranger                               */
               /* sneaks: more backstab damage and stealth */
               add_user_ability(plr,ABL_BACKSTABMIN,10);
               add_user_ability(plr,ABL_BACKSTABMAX,10);
               add_user_ability(plr,ABL_STEALTH,2);
               break;
          }
     }
     /* quest five completed: spellcasting bonus */
     if (quest5 == 2) {
          add_user_ability(plr,ABL_SPELLCASTING,1);
     }
     /* quest six completed: attack bonus */
     if (quest6 == 2) {
          add_user_ability(plr,ABL_AVBLESS,3);
     }
     /* quest seven at stage 3: critical hit and spellcasting bonus */
     if (quest7 == 3) {
          add_user_ability(plr,ABL_CRITICAL,1);
          add_user_ability(plr,ABL_SPELLCASTING,2);
     }
     /*
     Quest seven at stage 2 (the red dragon ruby quest): the reward is
     taken back.  The character loses 35,000,000 experience points, and
     the quest has to be done again.  The messages go to the user who
     typed the command (usrnum), which is the sysop, not the converted
     character.
     */
     if (quest7 == 2) {
          /* send whatever output is already waiting */
          tell_user(usrnum);
          if (plr->exprem > 35000000L) {
               /* enough experience below a billion: take it from there */
               prf("You have been stripped of 35,000,000 exp, and need to "
                   "recomplete the red dragon ruby quest.\r");
               prf("You will need to exit and re-enter the realm to be "
                   "retrained so your stats can be verified..");
               tell_user(usrnum);
               plr->exprem-=35000000L;
               reduce_level_to_exp(plr);
          }
          else if (plr->expbil >= 1L) {
               /*
               Borrow a billion: one billion less, and the remainder raised
               by the rest.  (sic) The amount added is 1,060,065,408, not
               1,000,000,000-35,000,000 = 965,000,000, so the character
               ends up with 60,065,408 more experience than before instead
               of 35,000,000 less, and the remainder can go past a billion.
               The constant is the original's (2:05F4, add 5080h, adc
               3F2Fh).
               */
               prf("You have been stripped of 35,000,000 exp, and need to "
                   "recomplete the red dragon ruby quest.\r");
               prf("You will need to exit and re-enter the realm to be "
                   "retrained so your stats can be verified..");
               tell_user(usrnum);
               plr->expbil-=1L;
               plr->exprem+=1060065408L;
               reduce_level_to_exp(plr);
          }
          /*
          Remove the quest seven ability, so the quest can be redone.  This
          also happens when the character had too little experience to
          lose (less than 35,000,001 and no billions): then no message is
          shown and no experience is taken.
          */
          for (i=0 ; i < NABILITY ; i++) {
               if (plr->abils[i] == ABL_QUEST7) {
                    plr->abils[i]=0;
                    plr->abilvals[i]=0;
               }
          }
     }
     /* quest eight completed: dodge bonus */
     if (quest8 == 2) {
          add_user_ability(plr,ABL_DODGE,1);
     }
}

/*
Reads a player's character record from the WCCUSERS file into the
per-channel copy (get_player()) and brings it up to date before he enters
the realm.  It is called when a user enters MajorMUD (ljngame_sttrou),
when an agent enters the realm (agent_enter_realm) and by the add-on
interface (LJNADDON) when it needs a user's record.

Besides the plain read it does a long list of repairs and conversions:
* resets the per-channel state (list paging, queued commands);
* replaces an unknown race or class with a default one;
* takes away three abilities that only some classes may keep at high
  levels, and See Hidden from every race but the Gaunt One;
* converts the experience of old records (restructure_experience()) and
  lowers the level to what the experience pays for;
* clears group, movement and status state from the last session, and
  tells the player about anything that happened while he was away (the
  hang-up punishment, gang promotions and demotions, gang house losses, a
  disbanded or deleted gang);
* checks the stats against the race's limits and, when they are out of
  range or the record is older than version 22, resets the stats and
  sends the player to the reincarnation room to train again;
* converts records of older versions step by step (record versions 0 to
  21; the current version is 22): evil points, currency limits, paging
  rates, quest flags and so on;
* moves the player out of an add-on map the BBS has not activated;
* sets the title from the class, and packs the spell book.

Returns the result of the Btrieve read: non-zero when the record was read
and prepared, 0 when the player has no record (or the channel has no
player buffer or no account), in which case nothing else is done.

A few of the later steps (the wealth check, the evil-point notice, the
worn-item check) use the kernel's current user usrnum instead of unum.
That is the same user when the player himself enters the realm; it would
differ only if the add-on interface (LJNADDON) loaded someone else's
record during another user's command (inferred, not checked).
*/
int EXPORT
load_player(                       /* read and update a player's record    */
int unum)                          /*   channel of the player              */
{
     struct player *plr;           /* the character record                 */
     struct gang *gng;             /* his gang                             */
     struct usracc *acc;           /* his BBS account                      */
     struct item *itm;             /* his readied item                     */
     struct class *cls;            /* his class                            */
     struct race *rac;             /* his race                             */
     struct spell *spl;            /* a spell being ended                  */
     int rc;                       /* result of the record read            */
     int i;                        /* loop counter                         */
     char evilchg;                 /* 1 = evil points were forgiven        */
#ifdef GCWINNT
     SHORT power;
     int freeslot;
     SHORT lastcp;
     SHORT lasttotcp;
     unsigned char lastrhp;            /* randomhp after the latest roll       */
#else
     int power;                    /* strength of a spell being ended      */
     int freeslot;                 /* first empty spell book slot, or -1   */
     int lastcp;                   /* highest cp reached while retraining  */
     int lasttotcp;                /* highest totalcp reached, likewise    */
     unsigned char lastrhp;        /* highest randomhp reached so far      */
     unsigned char rhp;            /* randomhp after the latest roll       */
#endif
     int cpgain;                   /* character points for one level       */

     plr=get_player(unum);
     acc=uacoff(unum);
     evilchg=0;
     freeslot=-1;
     lastcp=0;
     lasttotcp=0;
     lastrhp=0;
     /* no character buffer or no BBS account on this channel: nothing to do */
     if (plr == NULL || acc == NULL) {
          return(0);
     }
     /* forget the per-channel state of whoever used this channel before */
     ustate[unum].flags=0L;
     ustate[unum].listmax=0;
     ustate[unum].listidx=0;
     ustate[unum].pending=NULL;
     /* read the character record, keyed by the BBS user-id */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     rc=dfaAcqEQ(plr,acc->userid,0);
     dfaRstBlk();
#else
     setbtv(userbb);
     rc=acqbtv(plr,acc->userid,0);
     rstbtv();
#endif
     if (rc == 0) {
          /* no record: a new player, the caller creates one (inferred) */
          return(rc);
     }
     /*
     A race or class that no longer exists in the race and class files is
     replaced with race 10 and class 14 (Half-Ogre and Ranger in the stock
     data).
     */
     if (!is_valid_race(plr->race)) {
          plr->race=10;
     }
     if (!is_valid_class(plr->class)) {
          plr->class=14;
     }
     /*
     Three abilities may only be kept by certain classes from a certain
     level on: Smash, Perfect Stealth and Meditate.  Anyone else who has
     one of them loses it.  (Classes are named as in the stock WCCCLASS
     data.)
     */
     for (i=0 ; i < NABILITY ; i++) {
          /* Smash: Warrior 22+, Witchunter 20+, Paladin 25+, Cleric 27+, */
          /* Warlock 27+, Ranger 22+                                      */
          if (plr->abils[i] == ABL_SMASH
           && !(plr->class == 1 && plr->level >= 22)
           && !(plr->class == 2 && plr->level >= 20)
           && !(plr->class == 3 && plr->level >= 25)
           && !(plr->class == 4 && plr->level >= 27)
           && !(plr->class == 11 && plr->level >= 27)
           && !(plr->class == 14 && plr->level >= 22)) {
               plr->abils[i]=0;
          }
          /* Perfect Stealth: Missionary 25+, Ninja 20+, Thief 20+,       */
          /* Bard 25+, Gypsy 25+, Ranger 20+, Mystic 27+                  */
          if (plr->abils[i] == ABL_PERFECTSTEALTH
           && !(plr->class == 6 && plr->level >= 25)
           && !(plr->class == 7 && plr->level >= 20)
           && !(plr->class == 8 && plr->level >= 20)
           && !(plr->class == 9 && plr->level >= 25)
           && !(plr->class == 10 && plr->level >= 25)
           && !(plr->class == 14 && plr->level >= 20)
           && !(plr->class == 15 && plr->level >= 27)) {
               plr->abils[i]=0;
          }
          /* Meditate: Paladin 27+, Cleric 23+, Priest 20+, Missionary    */
          /* 23+, Bard 27+, Gypsy 23+, Warlock 23+, Mage 20+, Druid 20+,  */
          /* Ranger 27+                                                   */
          if (plr->abils[i] == ABL_MEDITATE
           && !(plr->class == 3 && plr->level >= 27)
           && !(plr->class == 4 && plr->level >= 23)
           && !(plr->class == 5 && plr->level >= 20)
           && !(plr->class == 6 && plr->level >= 23)
           && !(plr->class == 9 && plr->level >= 27)
           && !(plr->class == 10 && plr->level >= 23)
           && !(plr->class == 11 && plr->level >= 23)
           && !(plr->class == 12 && plr->level >= 20)
           && !(plr->class == 13 && plr->level >= 20)
           && !(plr->class == 14 && plr->level >= 27)) {
               plr->abils[i]=0;
          }
     }
     /* experience still on the pre-1.11 system: convert it first */
     if (!(plr->flags&PF_NEWEXP)) {
          restructure_experience(plr);
     }
     /* a level the experience does not pay for is taken back */
     reduce_level_to_exp(plr);
     /* nobody is in a group or on the move when he enters */
     plr->leader=-1;
     for (i=0 ; i < NGROUP ; i++) {
          plr->group[i]=-1;
     }
     plr->rank=RANK_MIDDLE;
     plr->movedir=-1;
     /*
     The player hung up while playing last time.  The hang-up handler in
     LJNGAME set ST_HUNGUP (3:8316) and dealt out the punishment then
     (inferred from the code just before it); here he is only told.
     */
     if (plr->status&ST_HUNGUP) {
          prf(ANSI_WHITE);
          prf("\rLast time you were on, you disconnected while playing.\r");
          prf("The gods have punished you appropriately.\r");
          tell_user(unum);
     }
     /* every status condition of the last session ends here */
     plr->status=0;
     plr->status2=0;
     /* gang notices set while the player was offline */
     if (plr->flags&PF_PROMOTED) {
          plr->flags|=PF_LIEUTENANT;
          plr->flags&=~PF_PROMOTED;
          prf(ANSI_WHITE);
          prf("You have been promoted to the rank of lieutenant.\n");
          tell_user(unum);
     }
     if (plr->flags&PF_DEMOTED) {
          plr->flags&=~PF_LIEUTENANT;
          plr->flags&=~PF_DEMOTED;
          prf(ANSI_WHITE);
          prf("You have been demoted from the rank of lieutenant.\n");
          tell_user(unum);
     }
     if (plr->flags&PF_HOUSECLOSED) {
          plr->flags&=~PF_HOUSECLOSED;
          prf(ANSI_WHITE);
          prf("Your ganghouse has been closed down!!\n");
          tell_user(unum);
     }
     if (plr->flags&PF_HOUSEITEMS) {
          plr->flags&=~PF_HOUSEITEMS;
          prf(ANSI_WHITE);
          prf("Gang house items have dissappeared from your inventory!\n");
          tell_user(unum);
     }
     /* chat rate limits not set yet: use the sysop's default */
     if (plr->pagemax == 0) {
          plr->pagemax=defchatrate;
     }
     if (plr->gossmax == 0) {
          plr->gossmax=defchatrate;
     }
     if (plr->auctmax == 0) {
          plr->auctmax=defchatrate;
     }
     /*
     A readied item that no longer exists, or is no longer a light source,
     is put away and the player's light goes out.
     */
     if (plr->readied != -1) {
          itm=get_item_data(plr->items[plr->readied]);
          if (itm == NULL || itm->type != ITEM_LIGHT) {
               plr->readied=-1;
               plr->lighttime=0;
               plr->light=0;
          }
     }
     /* is the player's gang still there? */
     if (plr->gang[0] != '\0') {
          gng=get_gang_data(plr->gang);
          if (gng != NULL) {
               /*
               The gang was disbanded: the player leaves it (and loses his
               rank of lieutenant), and the gang has one member fewer.
               */
               if (gng->flags&GF_DISBANDED) {
                    if (plr->flags&PF_LIEUTENANT) {
                         plr->flags&=~PF_LIEUTENANT;
                    }
                    gng->members--;
                    gng->modified=1;   /* the gang cache slot must be saved */
                    prf(ANSI_WHITE);
                    prf("\rYour gang, %s, has been disbanded!\r",gng->name);
                    tell_user(unum);
                    plr->gang[0]='\0';
               }
          }
          else {
               /* the gang record is gone altogether */
               if (plr->flags&PF_LIEUTENANT) {
                    plr->flags&=~PF_LIEUTENANT;
                    prf(ANSI_WHITE);
                    prf("\rYou have been stripped of your rank as "
                        "lieutenant!");
                    tell_user(unum);
               }
               prf(ANSI_WHITE);
               prf("\rYou are no longer in the gang %s.\r",plr->gang);
               tell_user(unum);
               plr->gang[0]='\0';
          }
     }
     /*
     Records of version 0 could hold stats above 105; those are put back
     to 80 (current and base value).
     */
     if (plr->version == 0) {
          if (plr->hea > 105) {
               plr->hea=80;
               plr->bashea=80;
          }
          if (plr->agi > 105) {
               plr->agi=80;
               plr->basagi=80;
          }
          if (plr->cha > 105) {
               plr->cha=80;
               plr->bascha=80;
          }
          if (plr->intel > 105) {
               plr->intel=80;
               plr->basint=80;
          }
          if (plr->wil > 105) {
               plr->wil=80;
               plr->baswil=80;
          }
          if (plr->str > 105) {
               plr->str=80;
               plr->basstr=80;
          }
     }
     /*
     Check the stats against the race: no stat may be more than 50 above
     the race's maximum, nor below its minimum less 30 (but never below
     5).  When the race is unknown, fixed bounds are used instead (5 to
     120, strength up to 150).  A stat out of range marks the character
     for retraining (cp = -1).
     */
     rac=get_race_data(plr->race);
     if (rac != NULL) {
          if (plr->hea > rac->maxhea+50
           || plr->agi > rac->maxagi+50
           || plr->cha > rac->maxcha+50
           || plr->intel > rac->maxint+50
           || plr->wil > rac->maxwil+50
           || plr->str > rac->maxstr+50
           || plr->hea < max(rac->minhea-30,5)
           || plr->agi < max(rac->minagi-30,5)
           || plr->cha < max(rac->mincha-30,5)
           || plr->intel < max(rac->minint-30,5)
           || plr->wil < max(rac->minwil-30,5)
           || plr->str < max(rac->minstr-30,5)) {
               plr->cp=-1;
          }
     }
     else {
          if (plr->hea > 120
           || plr->agi > 120
           || plr->cha > 120
           || plr->intel > 120
           || plr->wil > 120
           || plr->str > 150
           || plr->hea < 5
           || plr->agi < 5
           || plr->cha < 5
           || plr->intel < 5
           || plr->wil < 5
           || plr->str < 5) {
               plr->cp=-1;
          }
     }
     /* every record from before version 22 is retrained */
     if (plr->version < 22) {
          plr->status2|=ST2_STATRESET;
          plr->cp=-1;
     }
     /* records before version 20 roll their random hit points again */
     if (plr->version < 20) {
          plr->randomhp=0;
     }
     /*
     Retraining: the player is told, sent to the reincarnation room (the
     evil one with 40 or more evil points) on map 1, every spell on him
     ends, the stats are rolled again, and the character points he earned
     with his levels are given back to spend on training.
     */
     if (plr->cp < 0) {
          prf(ANSI_WHITE);
          prf("\rYour stats have been reset due to an earlier bug.\r");
          prf("Please TRAIN STATS as soon as possible to re-apply your CPs\r");
          prf("(Unfortunately, if any spells were cast on you they will be "
              "terminated.\r");
          tell_user(unum);
          plr->status2|=ST2_STATRESET;
          if (plr->evil >= EVIL_OUTLAW) {
               plr->room=evilreincroom;
          }
          else {
               plr->room=reincroom;
          }
          plr->map=1L;
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    power=plr->spellvals[i];
                    spl=get_spell_data(plr->spells[i]);
                    plr->spells[i]=0;
                    plr->spellvals[i]=0;
                    plr->spellrnds[i]=0;
                    if (spl != NULL) {
#ifdef GCWINNT
                         perform_spell_termination_player_upkeep(unum,plr,spl,
                                                          power,1);
#else
                         perform_spell_termination_player(unum,plr,spl,
                                                          power,1);
#endif
                    }
               }
          }
          roll_stats(unum);
          /*
          Character points per level: 10 for levels 2-10, 15 for levels
          11-20, then 20 for 21-30, 25 for 31-40 and so on.  The running
          maxima keep both totals from going down (a guard against
          wrapping round, inferred).

          totalcp is unsigned in the header, but the original compares it
          signed here (jge, 2:12CE), so it is read as an int.
          */
          for (i=2 ; i <= plr->level ; i++) {
               if (i <= 10) {
                    cpgain=10;
               }
               else if (i <= 20) {
                    cpgain=15;
               }
               else {
                    cpgain=((i-1)/10-2)*5+20;
               }
               plr->cp+=cpgain;
               plr->totalcp+=cpgain;
               if (plr->cp < lastcp) {
                    plr->cp=lastcp;
               }
               else {
                    lastcp=plr->cp;
               }
#ifdef GCWINNT
               if (plr->totalcp < lasttotcp) {
#else
               if ((int)plr->totalcp < lasttotcp) {
#endif
                    plr->totalcp=lasttotcp;
               }
               else {
                    lasttotcp=plr->totalcp;
               }
          }
     }
     /*
     Random hit points (the class's random hit points per level, summed
     over the levels): a total above the class's per-level value times
     the level is impossible and is rolled again, as is a total of 0.
     The new roll gives the per-level value for level 1 and
     genrdn(0,per level + 1) for each level after it.  The total is a
     byte; the running maximum keeps it from going down, which would
     only happen if the byte wrapped round (inferred purpose).
     */
     cls=get_class_data(plr->class);
     if (cls != NULL) {
          if (cls->hplevel*plr->level < plr->randomhp) {
               plr->randomhp=0;
          }
          if (plr->randomhp == 0) {
               plr->randomhp=cls->hplevel;
               for (i=1 ; i < plr->level ; i++) {
                    /* max() keeps hplevel+1 in a temporary (bp-0x2E) */
                    plr->randomhp=genrdn(0,max(0,cls->hplevel+1))
                                  +plr->randomhp;
#ifdef GCWINNT
                    if (plr->randomhp < lastrhp) {
#else
                    if ((rhp=plr->randomhp) < lastrhp) {
#endif
                         plr->randomhp=lastrhp;
                    }
                    else {
#ifdef GCWINNT
                         lastrhp=plr->randomhp;
#else
                         lastrhp=rhp;
#endif
                    }
               }
          }
     }
     /* records before version 2 start without money */
     if (plr->version < 2) {
          plr->runic=0L;
          plr->gold=0L;
          plr->platinum=0L;
          plr->silver=0L;
          plr->copper=0L;
     }
     /*
     The total of character points ever earned is worked out again from
     the race's starting points and the points per level (as above).
     */
     rac=get_race_data(plr->race);
     if (rac != NULL) {
          plr->totalcp=rac->basecp;
          for (i=2 ; i <= plr->level ; i++) {
               if (i <= 10) {
                    plr->totalcp+=10;
               }
               else if (i <= 20) {
                    plr->totalcp+=15;
               }
               else {
                    plr->totalcp+=((i-1)/10-2)*5+20;
               }
          }
     }
     /* mana and hit points no higher than their maxima */
     if (plr->mana > plr->maxmana) {
          plr->mana=plr->maxmana;
     }
     if (plr->hp > plr->maxhp) {
          plr->hp=plr->maxhp;
     }
     calculate_secondary_stats(unum,2);
     update_weight_carried(plr,unum);
     /*
     Version 6 changed what evil points mean: high values are lowered
     into the matching band of the new system.
     */
     if (plr->version < 6) {
          if (plr->evil >= 400) {
               plr->evil=299;
               evilchg=1;
          }
          else if (plr->evil >= 300) {
               plr->evil=209;
               evilchg=1;
          }
          else if (plr->evil >= 200) {
               plr->evil=119;
               evilchg=1;
          }
          else if (plr->evil >= 100) {
               plr->evil=79;
               evilchg=1;
          }
          else if (plr->evil >= 60) {
               plr->evil=39;
               evilchg=1;
          }
          else if (plr->evil >= 30) {
               plr->evil=29;
               evilchg=1;
          }
          if (evilchg) {
               prf("Some of your evil points have been forgiven to help you "
                   "avoid the\r");
               prf("new punishment associated with being evil.\r");
               tell_user(usrnum);
          }
     }
     /* records before version 4 could hold wild evil values */
     if (plr->version < 4 && (plr->evil > 30000 || plr->evil < -10000)) {
          plr->evil=300;
     }
     /* version 5: keep some experience on death is on by default */
     if (plr->version < 5) {
          plr->settings|=PS_KEEPEXP;
     }
     /* version 8 added the character's sex, taken from the BBS account */
     if (plr->version < 8) {
          plr->sex=uacoff(unum)->sex;
     }
     /*
     Version 10 limited a player's wealth to 10,000,000 copper farthings
     (bank balance plus the coins carried; 1 runic = 1,000,000, 1
     platinum = 10,000, 1 gold = 100, 1 silver = 10).  More than that in
     the bank costs him all his money and bank accounts (he keeps 10 runic
     coins), as do more than 10 runic coins carried.  Otherwise the coins
     above the limit are taken away, the largest first.
     */
     if (plr->version < 10) {
          /*
          Declared in this block, as in the original: the compiler gives
          them their stack slots only here, after the temporary of the
          max() above (wealth at bp-0x32, taxed at bp-0x33).
          */
          unsigned long wealth;     /* bank balance plus coins, farthings  */
          char taxed;               /* 1 = money was taken away            */

          wealth=get_users_bankbook_balance(usrnum);
          taxed=0;
          if (wealth > 10000000L) {
               taxed=1;
               plr->copper=0L;
               plr->silver=0L;
               plr->gold=0L;
               plr->platinum=0L;
               plr->runic=10L;
               remove_users_bankbooks(usrnum);
          }
          else {
               if (plr->runic > 10) {
                    taxed=1;
                    plr->copper=0L;
                    plr->silver=0L;
                    plr->gold=0L;
                    plr->platinum=0L;
                    plr->runic=10L;
                    remove_users_bankbooks(usrnum);
               }
               /* add up the coins (each step guarded against overflow) */
               if (wealth+plr->copper > wealth) {
                    wealth+=plr->copper;
               }
               if (wealth+plr->silver*10 > wealth) {
                    wealth+=plr->silver*10;
               }
               if (wealth+plr->gold*100 > wealth) {
                    wealth+=plr->gold*100;
               }
               if (wealth+plr->platinum*10000 > wealth) {
                    wealth+=plr->platinum*10000;
               }
               if (wealth+plr->runic*1000000L > wealth) {
                    wealth+=plr->runic*1000000L;
               }
               /* take coins away, largest first, down to the limit */
               if (wealth > 10000000L) {
                    taxed=1;
                    while (plr->runic > 0 && wealth-1000000L >= 10000000L) {
                         plr->runic--;
                         wealth-=1000000L;
                    }
                    while (plr->platinum > 0 && wealth-10000 >= 10000000L) {
                         plr->platinum--;
                         wealth-=10000;
                    }
                    while (plr->gold > 0 && wealth-100 >= 10000000L) {
                         plr->gold--;
                         wealth-=100;
                    }
                    while (plr->silver > 0 && wealth-10 >= 10000000L) {
                         plr->silver--;
                         wealth-=10;
                    }
                    while (plr->copper > 0 && wealth-1 >= 10000000L) {
                         plr->copper--;
                         wealth-=1;
                    }
               }
          }
          if (taxed) {
               prf("The taxes in the realm seem to have hit you "
                   "extraordinarily hard this time!\r");
               tell_user(usrnum);
          }
          /* 30-39 evil points are no longer a band of their own */
          evilchg=0;
          if (plr->evil >= 30 && plr->evil < 40) {
               plr->evil=29;
               evilchg=1;
          }
          if (evilchg) {
               prf("Your evil points have been adjusted to fit within the "
                   "new system.\r");
               tell_user(usrnum);
          }
     }
     /* version 11: no more than -200 evil points (a Saint) */
     if (plr->version < 11 && plr->evil < -200) {
          plr->evil=-200;
          prf("Your evil points have been adjusted to fit within the "
              "new system.\r");
          prf("You will have to complete a quest to regain your Saint "
              "status.\r");
          tell_user(usrnum);
     }
     /* abilities stored under old numbers are converted */
     convert_old_abilities(plr);
     /* later record versions: new fields start from their defaults */
     if (plr->version < 15) {
          plr->gossmax=100;
          plr->auctmax=100;
     }
     if (plr->version < 16) {
          plr->qflags=0L;
     }
     if (plr->version < 21) {
          plr->racechg=0L;
          plr->flags&=~PF_RACECHANGED;
     }
     if (plr->version < 22) {
#ifdef GCWINNT
          plr->sparestat1=0;
          plr->sparestat2=0;
#else
          plr->unk_0x7c2=0;
          plr->unk_0x7c4=0;
#endif
          plr->qflags2=0L;
#ifdef GCWINNT
          plr->spareqflags=0L;
#else
          plr->unk_0x45f=0L;
#endif
     }
     /* the record is now on the current version */
     plr->version=PLAYER_VERSION;
     plr->moves=0;
     ustate[unum].flags&=~USF_INACTWARN;
     plr->lastdate=today();
     plr->settings|=PS_VALIDATED;
     /* repair values out of range */
     if (plr->palette >= 4) {
          plr->palette=0;
     }
     if (plr->evil > 312) {
          plr->evil=312;
     }
     if (plr->nkeyslots < NKEYS) {
          plr->nkeyslots=NKEYS;
     }
     update_allowed_worn_items(plr,usrnum);
     /*
     A player in an add-on's map that this BBS has not activated is moved
     to the reincarnation room of map 1.  (Map numbers above 1 are the
     add-on numbers that is_addon_activated() checks.)
     */
     if (!is_addon_activated(plr->map)) {
          plr->room=reincroom;
          plr->map=1L;
     }
     /* the title that goes with the class, level and sex */
     strcpy(plr->title,get_class_title(plr->class,plr->level,plr->sex));
     /* the block-entrance option moved from settings to flags */
     if (plr->settings&PS_OLDBLOCKENT) {
          plr->flags|=PF_NOENTRYMSG;
          plr->settings&=~PS_OLDBLOCKENT;
     }
     /* a custom status line is kept in its own record */
     if (plr->statline > SL_FULL) {
          load_permanent_statline(plr);
     }
     /* See Hidden belongs to race 13 (the Gaunt One) only */
     if (plr->race != 13) {
          for (i=0 ; i < NABILITY ; i++) {
               if (plr->abils[i] == ABL_SEEHIDDEN) {
                    plr->abils[i]=0;
                    plr->abilvals[i]=0;
               }
          }
     }
     /*
     Pack the spell book: each spell is moved down into the first empty
     slot before it, and the search starts again from that slot.
     */
     for (i=0 ; i < NSPELLBOOK ; i++) {
          if (plr->spellbook[i] == 0) {
               if (freeslot == -1) {
                    freeslot=i;
               }
          }
          else if (freeslot != -1) {
               plr->spellbook[freeslot]=plr->spellbook[i];
               plr->spellbook[i]=0;
               i=freeslot;
               freeslot=-1;
          }
     }
     /* a warning when the player has only one life left */
     if (plr->lives == 1) {
          prf("You feel your life-force ebbing.\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
Fills in the record of a brand-new character with the starting values of
the game.  ljngame_sttrou() (LJNGAME 3:60D9) calls it when a user enters
the realm for the first time and has no character yet; the user then picks
a name, race and class in the creation menus that follow.

The record is cleared and given the BBS user-id, every base stat at 5,
hit points and energy from the new-player values in LJNGLOBL (newplrhp,
newplrenergy; init sets them to 20 and 1000), a starting weight limit of
500, level 1, the start room (startroom) on map 1, the title
"Apprentice", empty inventory, key, spell book, worn-item and group lists,
and default settings.  The first name is a placeholder (the user-id cut to
10 characters) until the player chooses one.  The channel's game state
(ustate[]) is reset as well, evil points the user may still carry from a
deleted character are restored (get_saved_evil_points()), and the values
kept across characters are put back (update_user_with_permanent_info()).
Finally the character is marked as being on the new (1.11) experience
system (PF_NEWEXP) and as having no one-time race change left
(PF_RACECHANGED, "change used"; meaning inferred from the flag name).
*/
void EXPORT
create_player(                     /* set up a new character's record      */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the channel's character record       */
     struct usracc *acc;           /* the user's BBS account               */
     int i;                        /* loop counter                         */

     plr=get_player(usrnum);
     acc=uacoff(usrnum);
     /* nothing to do without a record or an account */
     if (plr == NULL || acc == NULL) {
          return;
     }
     /* start from an all-zero record */
     setmem(plr,sizeof(struct player),0);
     /*
     The key is the BBS user-id.  The first name gets the user-id too,
     cut to 10 characters, as a placeholder until the player picks a name.
     */
     strcpy(plr->userid,acc->userid);
     strcpy(plr->firstname,acc->userid);
     plr->firstname[10]='\0';
     /* no race or class chosen yet, level 1, no experience */
     plr->race=0;
     plr->class=0;
     plr->level=1;
     plr->exp=0L;
     /* every base and current stat starts at 5 */
     plr->basint=STARTSTAT;
     plr->baswil=STARTSTAT;
     plr->basstr=STARTSTAT;
     plr->bashea=STARTSTAT;
     plr->basagi=STARTSTAT;
     plr->bascha=STARTSTAT;
     plr->intel=STARTSTAT;
     plr->wil=STARTSTAT;
     plr->str=STARTSTAT;
     plr->hea=STARTSTAT;
     plr->agi=STARTSTAT;
     plr->cha=STARTSTAT;
     /* starting hit points (newplrhp, 20 after init) */
     plr->maxhp=newplrhp;
     plr->hp=newplrhp;
     /* no weapon, and a 500 weight limit carrying nothing */
     plr->weapon=0L;
     plr->maxwgt=500;
     plr->wgt=0;
     /* no money of any kind */
     plr->runic=0L;
     plr->gold=0L;
     plr->platinum=0L;
     plr->silver=0L;
     plr->copper=0L;
     /* starting energy (newplrenergy, 1000 after init) */
#ifdef GCWINNT
     plr->baseenergy=newplrenergy;
#else
     plr->unk_0x0b6=newplrenergy;
#endif
     plr->maxenergy=newplrenergy;
     plr->energy=newplrenergy;
#ifdef GCWINNT
     plr->startval2=newplrval2;
#else
     plr->unk_0x0bc=newplrval2;
#endif
     /* not poisoned, no magic resistance yet */
     plr->poison=0;
     plr->maxmr=0;
     plr->mr=0;
     /* the start room, on map 1 */
     plr->map=1L;
     plr->room=startroom;
     /* no light of his own, well fed and watered (1000 = full) */
     plr->light=0;
     plr->roomlight=0;
     plr->hunger=1000;
     plr->thirst=1000;
#ifdef GCWINNT
     plr->sparetimer=0;
     plr->spareflag=0;
#else
     plr->unk_0x0d2=0;
     plr->unk_0x0d4=0;
#endif
     plr->palette=0;
     /* no hit point or mana bonuses */
     plr->hpbonus=0L;
     plr->manabonus=0L;
     /* 100 inventory slots (inferred) and the experience counters */
     plr->ninvslots=NINVITEMS;
     plr->exprem=0L;
     plr->expbil=0L;
     /* empty inventory: no item numbers, no uses (-1) */
     for (i=0 ; i < NINVITEMS ; i++) {
          plr->items[i]=0L;
     }
     for (i=0 ; i < NINVITEMS ; i++) {
          plr->itemuses[i]=-1;
     }
     /* 50 key slots, all empty (key uses -2) */
     plr->nkeyslots=NKEYS;
     for (i=0 ; i < NKEYS ; i++) {
          plr->keys[i]=0L;
          plr->keyuses[i]=-2;
     }
     /* 100 spell book slots, all empty */
     plr->nspellslots=NSPELLBOOK;
     for (i=0 ; i < NSPELLBOOK ; i++) {
          plr->spellbook[i]=0;
     }
     /* neutral alignment, unknown fields cleared */
     plr->lawful=0;
     for (i=0 ; i < 6 ; i++) {
#ifdef GCWINNT
          plr->sparechars[i]=0;
#else
          plr->unk_0x53f[i]=0;
#endif
     }
#ifdef GCWINNT
     plr->sparenum=0;
#else
     plr->unk_0x545=0;
#endif
     /* no trail of rooms walked yet (used for tracking) */
     for (i=0 ; i < NTRAIL ; i++) {
          plr->trailmaps[i]=0L;
          plr->trailrooms[i]=0L;
     }
     /*
     Default settings: broadcast channel 0, verbose room descriptions,
     fast talking, the full status line (2), not hidden.
     */
     plr->bchannel=0;
     plr->verbose=1;
     plr->fasttalk=1;
     plr->statline=SL_FULL;
     plr->hidden=0;
     /* no skills until the race and class are chosen */
     plr->perception=0;
     plr->stealth=0;
     plr->martial=0;
     plr->thievery=0;
     plr->maxmana=0;
     plr->mana=0;
     plr->spellcast=0;
     plr->traps=0;
     plr->disarm=0;
     plr->picklocks=0;
     plr->tracking=0;
     /* nothing worn: no item numbers, no uses (-1) */
     for (i=0 ; i < NWORN ; i++) {
          plr->worn[i]=0L;
          plr->wornuses[i]=-1;
     }
     /* auto-combat on attack, MAXLIVES (9) lives, nobody in the group (-1) */
     plr->autoengage=1;
     plr->lives=MAXLIVES;
     plr->aided=0;
     plr->leader=-1;
     plr->rank=RANK_MIDDLE;
     for (i=0 ; i < NGROUP ; i++) {
          plr->group[i]=-1;
     }
     /* no spells cast on him */
     for (i=0 ; i < NSPELLCAST ; i++) {
          plr->spells[i]=0;
          plr->spellvals[i]=0;
          plr->spellrnds[i]=0;
     }
     /* no light burning, nothing readied (-1), no state flags */
     plr->lighttime=0;
     plr->readied=-1;
     plr->status=0;
     plr->status2=0;
     plr->movedir=-1;
     /* may be paged, not immortal, flood counters cleared */
     plr->paging=1;
     plr->immortal=0;
     plr->pagecnt=0;
     plr->gosscnt=0;
     plr->auctcnt=0;
     /* at most 3 pages, gossips and auctions per 3 seconds */
     plr->pagemax=3;
     plr->gossmax=3;
     plr->auctmax=3;
     /* default options: warn before evil acts, keep some exp on death */
     plr->settings=PS_EVILWARN;
     plr->settings|=PS_KEEPEXP;
     /* the starting title */
     strcpy(plr->title,"Apprentice");
     /* reset the channel's game state: flags, paged list, queued commands */
     ustate[usrnum].flags=0L;
     ustate[usrnum].listmax=0;
     ustate[usrnum].listidx=0;
     ustate[usrnum].pending=NULL;
     /* evil points follow the user from a deleted character */
     plr->evil=get_saved_evil_points(acc->userid);
     /* the current record version (22, MajorMUD 1.11p) */
     plr->version=PLAYER_VERSION;
     /* no abilities yet */
     for (i=0 ; i < NABILITY ; i++) {
          plr->abils[i]=0;
          plr->abilvals[i]=0;
     }
     /* no random hit points, no play time, no race change, no moves */
     plr->randomhp=0;
     plr->lifemins=0L;
     plr->racechg=0L;
     plr->moves=0;
     /* today is the day he was last on */
     plr->lastdate=today();
     /* put back what the user keeps across characters */
     update_user_with_permanent_info(plr);
     /*
     A new character has no race change to use (PF_RACECHANGED, inferred)
     and is on the new experience system from the start.
     */
     plr->flags|=PF_RACECHANGED;
     plr->flags|=PF_NEWEXP;
}

/*
Works out the experience a character needs to reach a level, in the old
single-number form.  exp_mod is the sum of the class's and the race's
experience percentages (the callers pass cls->exp+rac->exp).  The amount
starts at 1000 scaled by (100+exp_mod) percent, and for each of the level
steps below 'level' it is multiplied by exptable[step][0] and divided by
exptable[step][1]; past the table (step 26 on) the factor is 115/100,
from step 53 on 110/100 and from step 61 on 105/100.

The arithmetic is unsigned 32-bit.  When a multiplication would overflow
(the product is smaller than the amount, or dividing it back does not give
the amount), the amount is first divided by 100, multiplied and divided,
and the 100 is multiplied back afterwards; if even that overflows, it is
divided by 100 twice.  The precision lost that way is part of the
original numbers.

The function opens and closes the MMLOG activity log around its loop but
writes nothing to it (apparently left over from debugging).  The 1.11
experience system uses new_calc_exp_needed() instead; this one is still
called by help_text() (LJNHELP), save_permanent_info() (LJNPERM) and
substitute_string() (LJNPRMPT).
*/
long EXPORT
calc_exp_needed(                   /* experience needed for a level (old)  */
int level,                         /*   level to reach                     */
int exp_mod)                       /*   class + race experience percent    */
{
     unsigned long total;          /* experience needed so far             */
     unsigned long mult;           /* this step's multiplier               */
     unsigned long divisor;        /*   and divisor                        */
     unsigned long prod;           /* total*mult, checked for overflow     */
     int i;                        /* level step                           */
#ifndef GCWINNT

#endif
     /* level 1 needs 1000, scaled by the class and race percentage */
     total=1000L*(exp_mod+100L)/100L;
     open_mmlog();
     for (i=0 ; i < level ; i++) {
          /* this step's growth factor */
          if (i < NEXPLEVELS) {
               mult=exptable[i][0];
               divisor=exptable[i][1];
          }
          else {
               if (i > 60) {
                    mult=105;
#ifdef GCWINNT
                    divisor=100;
#endif
               }
               else if (i > 52) {
                    mult=110;
#ifdef GCWINNT
                    divisor=100;
#endif
               }
               else {
                    mult=115;
#ifdef GCWINNT
                    divisor=100;
#endif
               }
#ifndef GCWINNT
               divisor=100;
#endif
          }
          /* grow the total, unless the multiplication overflows */
          prod=total*mult;
          if (prod >= total && prod/mult == total) {
               total=prod/divisor;
          }
          else {
               /* overflow: drop two digits, grow, put them back */
#ifdef GCWINNT
               total=total/100;
#else
               total/=100;
#endif
               prod=total*mult;
               if (prod >= total && prod/mult == total) {
                    total=prod/divisor;
               }
               else {
                    /* still too big: drop two more digits */
#ifdef GCWINNT
                    total=total/100;
#else
                    total/=100;
#endif
                    total=total*mult/divisor;
                    total=total*100;
               }
               total=total*100;
          }
     }
     close_mmlog();
     return(total);
}

/*
Gives a character experience: from killing a monster
(distribute_experience(), LJNACMB, which shares it among a group) or from
the sysop (cmd_sysop(), LJNCMDB).  For an amount of 0 or less, or when
the class or race record is missing, the level checks below are skipped
and the amount is just added.

Before adding a positive amount it checks whether the character may still
earn experience:
  * a character whose experience has not yet been converted to the 1.11
    system (PF_NEWEXP not set) gets nothing and is told to re-enter;
  * a character who already has more experience than new_calc_exp_needed()
    gives for his level plus the sysop's XTRALVL option ("Extra Levels of
    Experience before Training", xtralvl) gets nothing ("progressed too
    far without training").  In the demo version the limit is the
    experience for level 4 when that is lower.  (sic) When his billions
    alone are above the limit, he is refused only when 'verbose' is set;
    a silent call (verbose 0) then adds the amount anyway.
If the character belongs to a gang, the gang's experience grows too
(saturating at 0xFFFFFFFF; the rest goes to the gang's overflow counter).
The amount is then added to the old 32-bit total and to the 1.11 counter
kept as billions plus remainder.  With 'verbose' the player is told how
much he gained.

Original quirks the bytes keep (marked (sic) in the code): the result of
new_calc_exp_needed() is freed at the end even on the paths that never
called it (an uninitialised pointer is passed to galfree()), the
demo-version limit is never freed, and a negative amount is compared with
a billion as an unsigned number, so it adds billions to the 1.11 counter
instead of taking experience away.
*/
void EXPORT
add_experience(                    /* give a character experience          */
int usrnum,                        /*   user (channel) number              */
long exp,                          /*   experience to add (may be <= 0)    */
char verbose)                      /*   1 = tell the player                */
{
     struct player *plr;           /* the character                        */
     struct gang *gng;             /* his gang, if any                     */
     struct class *cls;            /* his class                            */
     struct race *rac;             /* his race                             */
     unsigned long newtot;         /* gang experience after adding         */
     unsigned long billion;        /* 1,000,000,000: unit of expbil        */
     char stop;                    /* 1 = he may not earn experience       */
     struct bigexp *demo;          /* demo version: exp for level 4        */
     struct bigexp *need;          /* exp for the level he may reach       */
#ifndef GCWINNT

#endif
     plr=get_player(usrnum);
     billion=1000000000L;
     stop=0;
     if (plr == NULL) {
          return;
     }
     cls=get_class_data(plr->class);
     rac=get_race_data(plr->race);
     /*
     A positive amount: check that the character may still earn
     experience before he gets it.
     */
     if (cls != NULL && rac != NULL && exp > 0L) {
          /*
          The limit: the experience for his level plus the sysop's
          XTRALVL option (levels he may gain before he must train).
          */
          need=new_calc_exp_needed(plr->level+xtralvl,cls->exp+rac->exp);
          if (plr->flags&PF_NEWEXP) {
               /*
               The demo version caps characters at the experience for
               level 4, when that is lower.  (sic) 'demo' is never freed.
               */
               if (demomode) {
                    demo=new_calc_exp_needed(4,cls->exp+rac->exp);
                    if (demo->expbil < need->expbil) {
                         need->expbil=demo->expbil;
                         need->exprem=demo->exprem;
                    }
#ifdef GCWINNT
                    else if (demo->expbil == need->expbil
                     && demo->exprem < need->exprem) {
#else
                    else if (demo->expbil == need->expbil
                          && demo->exprem < need->exprem) {
#endif
                         need->exprem=demo->exprem;
                    }
               }
               /*
               Already past the limit: no more experience until he
               trains.  (sic) When his billions alone are past it, the
               refusal happens only with 'verbose'; a silent call leaves
               'stop' at 0, so the amount is added after all.
               */
#ifdef GCWINNT
               if (need->expbil < plr->expbil && verbose) {
                    prf(ANSI_CLRLINE);
                    prf("You have progressed too far without training to "
                        "acquire anymore experience!\r");
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    stop=1;
               }
               else if (need->expbil == plr->expbil
                               && need->exprem < plr->exprem) {
#else
               if (need->expbil < plr->expbil && verbose
                || need->expbil == plr->expbil
                && need->exprem < plr->exprem) {
#endif
                    prf(ANSI_CLRLINE);
                    prf("You have progressed too far without training to "
                        "acquire anymore experience!\r");
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    stop=1;
               }
          }
          else {
               /* old experience: must re-enter to have it converted */
               prf(ANSI_CLRLINE);
               prf("Your experience has not been restructured for the new "
                   "system.\r");
               prf("Please exit and re-enter The Realm. This should "
                   "restructure your experience points.\r");
               tell_user(usrnum);
               stop=1;
          }
     }
#ifdef GCWINNT
     if (stop) {
          galfree(need);
          return;
     }
     /*
     A gang member's gain counts for his gang too (amounts above 1
     only).  The gang total stops at 0xFFFFFFFF; what does not fit
     goes to the overflow counter, which in turn counts its own
     wraps in 'overflows'.
     */
     if (exp > 1L && plr->gang[0] != '\0') {
          gng=get_gang_data(plr->gang);
          if (gng != NULL) {
               if (gng->flags&GF_OVERFLOW) {
                    /* the gang total is full: add to the overflow */
                    newtot=gng->overexp+exp;
                    if (gng->overexp > newtot) {
                         /* the overflow wrapped: count the wrap */
                         newtot=0xFFFFFFFFUL-gng->overexp;
                         gng->overexp=exp-newtot;
                         gng->overflows++;
#else
     if (!stop) {
          /*
          A gang member's gain counts for his gang too (amounts above 1
          only).  The gang total stops at 0xFFFFFFFF; what does not fit
          goes to the overflow counter, which in turn counts its own
          wraps in 'overflows'.
          */
          if (exp > 1L && plr->gang[0] != '\0') {
               gng=get_gang_data(plr->gang);
               if (gng != NULL) {
                    if (gng->flags&GF_OVERFLOW) {
                         /* the gang total is full: add to the overflow */
                         newtot=gng->overexp+exp;
                         if (gng->overexp > newtot) {
                              /* the overflow wrapped: count the wrap */
                              newtot=0xFFFFFFFFUL-gng->overexp;
                              gng->overexp=exp-newtot;
                              gng->overflows++;
                         }
                         else {
                              gng->overexp=newtot;
                         }
#endif
                    }
                    else {
#ifdef GCWINNT
                         gng->overexp=newtot;
#else
                         /* the gang total still has room */
                         gng->overexp=0L;
                         gng->overflows=0;
                         newtot=gng->exp+exp;
                         if (gng->exp > newtot) {
                              /* it wrapped: fill it up, the rest overflows */
                              newtot=0xFFFFFFFFUL-gng->exp;
                              gng->exp=0xFFFFFFFFUL;
                              gng->overexp=exp-newtot;
                              gng->flags|=GF_OVERFLOW;
                         }
                         else {
                              gng->exp=newtot;
                         }
#endif
                    }
#ifndef GCWINNT
                    /* the cached gang record must be written back */
                    gng->modified=1;
#endif
               }
#ifdef GCWINNT
               else {
                    /* the gang total still has room */
                    gng->overexp=0L;
                    gng->overflows=0;
                    newtot=gng->exp+exp;
                    if (gng->exp > newtot) {
                         /* it wrapped: fill it up, the rest overflows */
                         newtot=0xFFFFFFFFUL-gng->exp;
                         gng->exp=0xFFFFFFFFUL;
                         gng->overexp=exp-newtot;
                         gng->flags|=GF_OVERFLOW;
                    }
                    else {
                         gng->exp=newtot;
                    }
               }
               /* the cached gang record must be written back */
               gng->modified=1;
#endif
          }
#ifdef GCWINNT
     }
     /* the old 32-bit total */
     plr->exp+=exp;
     /* the 1.11 counter: billions plus the remainder below a billion */
     if (plr->flags&PF_NEWEXP) {
          /*
          (sic) The comparison is unsigned (2:2A62), so a negative
          amount counts as more than four billion: -5, for example,
          adds 4 to expbil and 294967291 to exprem.
          */
          while (exp >= billion) {
               exp-=billion;
               plr->expbil++;
#else
          /* the old 32-bit total */
          plr->exp+=exp;
          /* the 1.11 counter: billions plus the remainder below a billion */
          if (plr->flags&PF_NEWEXP) {
               /*
               (sic) The comparison is unsigned (2:2A62), so a negative
               amount counts as more than four billion: -5, for example,
               adds 4 to expbil and 294967291 to exprem.
               */
               while (exp >= billion) {
                    exp-=billion;
                    plr->expbil++;
               }
               plr->exprem+=exp;
               if (plr->exprem >= billion) {
                    plr->exprem-=billion;
                    plr->expbil++;
               }
#endif
          }
#ifdef GCWINNT
          plr->exprem+=exp;
          if (plr->exprem >= billion) {
               plr->exprem-=billion;
               plr->expbil++;
#else
          /* tell him what he gained */
          if (verbose) {
               prf(ANSI_CLRLINE);
               prf("You gain %s experience.\r",spr("%ld",exp));
               prf_prompt(usrnum);
               tell_user(usrnum);
#endif
          }
#ifdef GCWINNT
     }
     /* tell him what he gained */
     if (verbose) {
          prf(ANSI_CLRLINE);
          prf("You gain %s experience.\r",spr("%ld",exp));
          prf_prompt(usrnum);
          tell_user(usrnum);
#endif
     }
     /*
     (sic) 'need' is freed even when new_calc_exp_needed() was never
     called (no class or race record, or an amount of 0 or less): galfree()
     then gets an uninitialised pointer.
     */
     galfree(need);
}

/*
Returns the number of the room a character is in, or room 1 when the
channel has no character record.  Used by move_user() and by the LOOK
command (cmd_look, LJNCMDA) and the autocombat and auto-play code
(LJNACMB, LJNBKGND).
*/
long
get_user_room(                     /* room number a character is in        */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(plr->room);
     }
     return(1L);
}

/*
Moves a character's position to another room without any of the walking
checks or messages: used by teleporting spells and actions, the sysop's
TELEPORT, the LOOK command's remote views and room spells.  Nothing
happens when the character or the target room cannot be loaded.

Unless 'no_history' is set, the move is also recorded:
  * the target goes to the front of the trail of rooms walked (used by
    tracking), the oldest entry dropping off the end;
  * a room with an entry spell (RF_ENTRYSPELL) casts it on the character,
    unless the room he comes from has the same room spell;
  * entering an arena (room type 5, ROOM_COLLISEUM) from outside one,
    when the sysop's ARENASAFE option is on, remembers his hit points so
    that they can be given back when he leaves (arenahp, inferred).
*/
void
set_user_location(                 /* put a character in another room      */
int usrnum,                        /*   user (channel) number              */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
char no_history)                   /*   1 = do not record the move         */
{
     struct player *plr;           /* the character                        */
     struct room *rm;              /* the room he moves to                 */
     struct room *oldrm;           /* the room he comes from               */

     plr=get_player(usrnum);
     if (plr == NULL) {
          return;
     }
     rm=get_room_data(room,map);
     if (rm == NULL) {
          return;
     }
     if (!no_history) {
          /* push the new room onto the front of the trail */
          movmem(plr->trailmaps,&plr->trailmaps[1],
                 (NTRAIL-1)*sizeof(long));
          plr->trailmaps[0]=map;
          movmem(plr->trailrooms,&plr->trailrooms[1],
                 (NTRAIL-1)*sizeof(long));
          plr->trailrooms[0]=room;
          /* a room spell cast on everyone who enters */
          if (rm->flags&RF_ENTRYSPELL) {
               oldrm=get_room_data(plr->room,plr->map);
               /* not when the old room has the same spell */
               if (oldrm != NULL && rm->roomspell != oldrm->roomspell) {
                    room_cast_on_user(usrnum,(int)rm->roomspell);
               }
          }
          /* entering an arena: keep his hit points (ARENASAFE option) */
          if (rm->type == ROOM_COLLISEUM && arenasafe) {
               oldrm=get_room_data(plr->room,plr->map);
               /* only when he comes from outside the arena */
               if (oldrm != NULL && oldrm->type != ROOM_COLLISEUM) {
                    plr->arenahp=plr->hp;
               }
          }
     }
     /* the move itself */
     plr->room=room;
     plr->map=map;
}

/*
Returns 1 when the character talks "fast" (SET TALK FAST), 0 when slow or
when the channel has no character.  The input handler (execute_input,
LJNPEND) asks it for every typed line.
*/
char
get_user_talk_fast(                /* fast-talking setting                 */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(plr->fasttalk);
     }
     return(0);
}

/*
Sets the fast-talking option of a character (1 fast, 0 slow).  Called by
the SET command (cmd_set, LJNCMDA) and the command dispatcher
(handle_commands, LJNCMDS).
*/
void
set_user_talk_fast(                /* set the fast-talking option          */
int usrnum,                        /*   user (channel) number              */
char fast)                         /*   1 fast, 0 slow                     */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          plr->fasttalk=fast;
     }
}

/*
Returns the number of the map a character is on, or map 1 when the
channel has no character record.  Used by the autocombat and auto-play
code (LJNACMB, LJNBKGND).
*/
long
get_user_map(                      /* map number a character is on         */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(plr->map);
     }
     return(1L);
}

#ifdef GCWINNT
/*
Flips the 0/1 flag spareflag and returns its new value (0 when the
channel has no character).  Nothing in the module calls this function,
and the flag's meaning is unknown.
*/
#else
/*
Flips the 0/1 flag at player+0xD4 and returns its new value (0 when the
channel has no character).  Nothing in the module calls this function,
and the flag's meaning is unknown.
*/
#endif
STATIC int
#ifdef GCWINNT
toggle_user_spare_flag(            /* flip the flag nothing else reads     */
int usrnum)                        /*   user (channel) number              */
#else
toggle_user_flag_d4(               /* flip the unknown flag at +0xD4       */
int usrnum)                        /*   user (channel) number              */
#endif
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr == NULL) {
          return(0);
     }
#ifdef GCWINNT
     if (plr->spareflag) {
          plr->spareflag=0;
#else
     if (plr->unk_0x0d4) {
          plr->unk_0x0d4=0;
#endif
     }
     else {
#ifdef GCWINNT
          plr->spareflag=1;
#else
          plr->unk_0x0d4=1;
#endif
     }
#ifdef GCWINNT
     return(plr->spareflag);
#else
     return(plr->unk_0x0d4);
#endif
}

/*
Returns a character's first name (the name other players see), or NULL
when the channel has no character.  Used all over the module wherever a
message names a player (the command handlers, the input handler, the
login code in LJNGAME and LJNMISC4).
*/
char *
get_user_name(                     /* a character's first name             */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(plr->firstname);
     }
     return(NULL);
}

/*
Gives a character a new first name.  The name is cut to 10 characters
and its first letter capitalised, in the caller's buffer.  Returns 1 when
the name was set, 0 when the channel has no character or another
character already has that name (find_player()).  Nothing in the module
calls this function.
*/
STATIC int
rename_user(                       /* give a character a new first name    */
int usrnum,                        /*   user (channel) number              */
char *name)                        /*   new name; cut and capitalised      */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     /* first names are at most 10 characters, starting with a capital */
     if (strlen(name) > 10) {
          name[10]='\0';
     }
     *name=toupper(*name);
     if (plr == NULL || find_player(name)) {
          return(0);
     }
     strcpy(plr->firstname,name);
     return(1);
}

/*
Changes a character's race, after checking that the race exists in the
race file WCCRACE.  Called from the creation menus of ljngame_sttrou()
(LJNGAME 3:6F6D).  Returns 1 when the race was set, 0 when the channel has
no character or there is no such race.
*/
int
set_user_race(                     /* set a character's race               */
int usrnum,                        /*   user (channel) number              */
int race)                          /*   race number (WCCRACE key)          */
{
     struct player *plr;           /* the character                        */
     int ok;                       /* 1 = race set                         */
     struct race rac;              /* the race record, read to check it    */

     plr=get_player(usrnum);
     ok=1;
     /* look the race up in WCCRACE (key 0, the race number) */
#ifdef GCWINNT
     dfaSetBlk(racebb);
     if (plr == NULL || !dfaAcqEQ(&rac,&race,0)) {
#else
     setbtv(racebb);
     if (plr == NULL || !acqbtv(&rac,&race,0)) {
#endif
          ok=0;
     }
     else {
          plr->race=race;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(ok);
}

/*
Changes a character's class, after checking that the class exists in the
class file WCCCLASS.  Called from the creation menus of ljngame_sttrou()
(LJNGAME 3:7153).  Returns 1 when the class was set, 0 when the channel
has no character or there is no such class.
*/
int
set_user_class(                    /* set a character's class              */
int usrnum,                        /*   user (channel) number              */
int class)                         /*   class number (WCCCLASS key)        */
{
     struct player *plr;           /* the character                        */
     int ok;                       /* 1 = class set                        */
     struct class cls;             /* the class record, read to check it   */

     plr=get_player(usrnum);
     ok=1;
     /* look the class up in WCCCLASS (key 0, the class number) */
#ifdef GCWINNT
     dfaSetBlk(classbb);
     if (plr == NULL || !dfaAcqEQ(&cls,&class,0)) {
#else
     setbtv(classbb);
     if (plr == NULL || !acqbtv(&cls,&class,0)) {
#endif
          ok=0;
     }
     else {
          plr->class=class;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(ok);
}

/*
Sets the broadcast channel a character listens to.  Called by the JOIN
and LEAVE commands (cmd_join, cmd_leave, LJNCMDA).
*/
void
set_user_channel(                  /* set a character's broadcast channel  */
int usrnum,                        /*   user (channel) number              */
char channel)                      /*   broadcast channel                  */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          plr->bchannel=channel;
     }
}

/*
Returns the broadcast channel a character listens to (its low byte), or 0
when the channel has no character.  Used by the broadcast commands
(cmd_broadcast, cmd_join, cmd_leave, LJNCMDA) and by tell_group()
(LJNTELL) to choose who hears a broadcast.
*/
char
get_user_channel(                  /* a character's broadcast channel      */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(plr->bchannel);
     }
     return(0);
}

/*
Sets a character's status line mode (SET STATLINE): SL_OFF, SL_ON,
SL_FULL, or another value for a custom line.  Called by the SET command
(cmd_set, LJNCMDA) and handle_commands (LJNCMDS).
*/
void
set_user_statline(                 /* set the status line mode             */
int usrnum,                        /*   user (channel) number              */
char mode)                         /*   status line mode                   */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          plr->statline=mode;
     }
}

/*
Returns a character's status line mode (an SL_ value).  Unlike the other
getters it does not check for a missing record.  Nothing in the module
calls it.
*/
STATIC char
get_user_statline(                 /* the status line mode                 */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     return(plr->statline);
}

/*
Sets a character's room description mode (the VERBOSE and BRIEF commands
of handle_commands(), LJNCMDS): 1 verbose, 0 brief.  It does not check for
a missing record.
*/
void
set_user_display_mode(             /* set verbose or brief descriptions    */
char verbose,                      /*   1 verbose, 0 brief                 */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     plr->verbose=verbose;
}

/*
Returns a character's room description mode (1 verbose, 0 brief).
move_user() calls it nine times (2:408E, 2:4528 ... 2:5B6A) to decide how
much of a room to show (inferred).  It does not check for a missing
record.
*/
STATIC char
get_user_display_mode(             /* verbose or brief descriptions        */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     return(plr->verbose);
}

/*
Tells whether one of MajorMUD's add-on packs may be used on this BBS.
This is part of the module's registration code (seg2:30C1).  Callers:
cmd_sysop (LJNCMDB) asks about add-ons 2, 6 and 16 (23:3129-31D6) and,
when the answer is no, tells the player "You must purchase the <add-on
name> before you may move through this exit."; the start-up code
(load_mud_ini, LJNLOG) allows tournament play only when add-on 15 is
active; the spell code (LJNSPELL, LJNMONST, LJNROOMC) asks before a
spell may be cast; and in this file move_user() asks before a Map Change
exit leads into an add-on's map, and load_player() before it leaves a
player standing in one.

How an add-on is checked: every add-on that is sold separately has its
own secret 10-letter key, written into the code below one letter at a
time (so the keys never appear as readable text in the DLL; inferred
purpose).  make_addon_code() (LJNMISC2) mixes the BBS registration number
(bturno), the add-on number and that key into the activation code this
BBS needs for the add-on.  match_addon_sys_text() (LJNMISC1) then looks
in WCCADDON.SYS, the file holding the codes the sysop bought, for the
line with the add-on's number in that file, and compares the code there
with the one just computed (ignoring case, sameas()).  Only a match
activates the add-on.

The add-on numbers (the names come from get_addon_name() below):

  1, 5, 7, 10, 11   always active, no code needed (inferred: parts of
                    the base game)
  2   Dragon's Teeth           WCCADDON.SYS number 1
  3   The Cursed Ruins         WCCADDON.SYS number 2
  6   Terror from Below        WCCADDON.SYS number 4
  8   Strangers in the Night   WCCADDON.SYS number 3
  9   The Rising Dawn          WCCADDON.SYS number 5
  12  The Sands of Time        WCCADDON.SYS number 6
  14, 15  A Call to Arms       WCCADDON.SYS number 8 (14, named
                               "Unnamed", checks add-on 15's code)
  16  Savage Lands             WCCADDON.SYS number 7
  17  Prophecy of Plague       WCCADDON.SYS number 9
  18  (no name in the DLL)     WCCADDON.SYS number 10
  4, 13   Guilds and Quests, "not yet released": never active

Any other number is never active either.  Returns 1 when the add-on is
active, 0 when it is not.
*/
char
is_addon_activated(                /* may this add-on be used here?        */
long addon)                        /*   add-on number (see the list above) */
{
     char *code;                   /* the activation code this BBS needs   */
     char key[11];                 /* the add-on's secret key + '\0'       */

     switch (addon) {
     /* add-ons that need no activation code */
     case 1:
     case 5:
     case 7:
     case 10:
     case 11:
          return(1);
     /* Dragon's Teeth */
     case 2:
          /* key "rojklyqpza" */
          key[0]='r';
          key[1]='o';
          key[2]='j';
          key[3]='k';
          key[4]='l';
          key[5]='y';
          key[6]='q';
          key[7]='p';
          key[8]='z';
          key[9]='a';
          key[10]='\0';
          /* the code this BBS needs (NULL if bturno or the key is bad) */
          code=make_addon_code(bturno,2L,key);
          /* the sysop's code is number 1 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,1L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* The Cursed Ruins */
     case 3:
          /* key "jigglewepr" */
          key[0]='j';
          key[1]='i';
          key[2]='g';
          key[3]='g';
          key[4]='l';
          key[5]='e';
          key[6]='w';
          key[7]='e';
          key[8]='p';
          key[9]='r';
          key[10]='\0';
          code=make_addon_code(bturno,3L,key);
          /* the sysop's code is number 2 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,2L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
     /* Guilds was never released */
     case 4:
#endif
          return(0);
     /* Terror from Below */
     case 6:
          /* key "sintelbell" */
          key[0]='s';
          key[1]='i';
          key[2]='n';
          key[3]='t';
          key[4]='e';
          key[5]='l';
          key[6]='b';
          key[7]='e';
          key[8]='l';
          key[9]='l';
          key[10]='\0';
          code=make_addon_code(bturno,6L,key);
          /* the sysop's code is number 4 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,4L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* Strangers in the Night */
     case 8:
          /* key "frittatavc" */
          key[0]='f';
          key[1]='r';
          key[2]='i';
          key[3]='t';
          key[4]='t';
          key[5]='a';
          key[6]='t';
          key[7]='a';
          key[8]='v';
          key[9]='c';
          key[10]='\0';
          code=make_addon_code(bturno,8L,key);
          /* the sysop's code is number 3 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,3L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* The Rising Dawn */
     case 9:
          /* key "peoriwritz" */
          key[0]='p';
          key[1]='e';
          key[2]='o';
          key[3]='r';
          key[4]='i';
          key[5]='w';
          key[6]='r';
          key[7]='i';
          key[8]='t';
          key[9]='z';
          key[10]='\0';
          code=make_addon_code(bturno,9L,key);
          /* the sysop's code is number 5 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,5L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* The Sands of Time */
     case 12:
          /* key "liquidozen" */
          key[0]='l';
          key[1]='i';
          key[2]='q';
          key[3]='u';
          key[4]='i';
          key[5]='d';
          key[6]='o';
          key[7]='z';
          key[8]='e';
          key[9]='n';
          key[10]='\0';
          code=make_addon_code(bturno,12L,key);
          /* the sysop's code is number 6 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,6L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
     /* Quests was never released */
     case 13:
#endif
          return(0);
     /* "Unnamed" (14) and A Call to Arms (15) share one code */
     case 14:
     case 15:
          /* key "trivshocsp" */
          key[0]='t';
          key[1]='r';
          key[2]='i';
          key[3]='v';
          key[4]='s';
          key[5]='h';
          key[6]='o';
          key[7]='c';
          key[8]='s';
          key[9]='p';
          key[10]='\0';
          code=make_addon_code(bturno,15L,key);
          /* the sysop's code is number 8 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,8L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* Savage Lands */
     case 16:
          /* key "wwcrossbil" */
          key[0]='w';
          key[1]='w';
          key[2]='c';
          key[3]='r';
          key[4]='o';
          key[5]='s';
          key[6]='s';
          key[7]='b';
          key[8]='i';
          key[9]='l';
          key[10]='\0';
          code=make_addon_code(bturno,16L,key);
          /* the sysop's code is number 7 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,7L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* Prophecy of Plague */
     case 17:
          /* key "temugingod" */
          key[0]='t';
          key[1]='e';
          key[2]='m';
          key[3]='u';
          key[4]='g';
          key[5]='i';
          key[6]='n';
          key[7]='g';
          key[8]='o';
          key[9]='d';
          key[10]='\0';
          code=make_addon_code(bturno,17L,key);
          /* the sysop's code is number 9 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,9L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     /* add-on 18 (get_addon_name() has no name for it) */
     case 18:
          /* key "metrodkrlm" */
          key[0]='m';
          key[1]='e';
          key[2]='t';
          key[3]='r';
          key[4]='o';
          key[5]='d';
          key[6]='k';
          key[7]='r';
          key[8]='l';
          key[9]='m';
          key[10]='\0';
          code=make_addon_code(bturno,18L,key);
          /* the sysop's code is number 10 in WCCADDON.SYS */
          if (code != NULL && match_addon_sys_text(code,10L)) {
               return(1);
          }
#ifdef GCWINNT
          break;
#else
          return(0);
     /* Guilds and Quests were never released */
     case 4:
     case 13:
#endif
     default:
#ifdef GCWINNT
          break;
#else
          return(0);
#endif
     }
#ifdef GCWINNT
     return(0);
#endif
}

/*
Moves a player through an exit while he drags another player along.
Called from the background update (fast_update_character, LJNBKGND) when
a player who is dragging someone walks out of the room.  It marks the move
as a drag (movedrag, and dragvictim = the dragged player's user number)
so that move_user() words its messages and checks for a drag, makes the
move, and clears the marks again.  Returns move_user()'s result: 1 when
the move happened, 0 when something stopped it.
*/
char EXPORT
drag_user(                         /* move a player who drags another      */
int usrnum,                        /*   the player who drags               */
int draggee,                       /*   the player being dragged           */
int exit)                          /*   exit (direction) taken             */
{
     char rc;                      /* move_user()'s result                 */

     /* tell move_user() that this move is a drag, and who is dragged */
     movedrag=1;
     dragvictim=draggee;
     rc=move_user(usrnum,exit,2);                       /* 2: being dragged */
     /* back to normal moves */
     movedrag=0;
     dragvictim=-1;
     return(rc);
}

/*
Moves a sneaking player through an exit.  Called from the background
update (fast_update_character, LJNBKGND) for a player who is sneaking.
It marks the move as a sneak (movesneak) for move_user(), makes the move
and clears the mark.  Returns move_user()'s result: 1 when the move
happened, 0 when something stopped it.
*/
char EXPORT
sneak(                             /* move a sneaking player               */
int usrnum,                        /*   the player who sneaks              */
int exit)                          /*   exit (direction) taken             */
{
     char rc;                      /* move_user()'s result                 */

     /* tell move_user() that this move is a sneak */
     movesneak=1;
     rc=move_user(usrnum,exit,1);                           /* 1: sneaking */
     movesneak=0;
     return(rc);
}

/*
Decides whether a player may enter a room, and prepares the room for him.
move_user() calls it for every move, passing the type of the room the
player is leaving; the LOOK command (cmd_look, LJNCMDA) calls it with
look_only set when a player looks into a neighbouring room.

On the way it makes sure the room's monsters are there: a room with a
specific (unique) monster that is not alive creates it, and a lair with
no player in it is filled with monsters.  Both can make room records
leave the cache, so the room record is looked up again afterwards when
the cached pointer no longer holds this room.

The checks, each of which tells the player why he cannot enter:
  - an arena does not let in players above its maximum level;
  - unless look_only is set: outside a tournament, a protected room
    cannot be entered during combat or in a retaliation period;
  - with the arena-safe option on, a player leaving a colliseum for
    another room has his combat stopped, and a player entering a
    colliseum from outside must have at least half of his hit points
    and must not be in a retaliation period.

Returns 1 when the player may enter, 0 when not (the reason has been
told to him) or when the room does not exist.
*/
char EXPORT
user_allowed_in_room(              /* may this player enter this room?     */
int usrnum,                        /*   the player                         */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
int from_type,                     /*   type of the room he is leaving     */
char look_only)                    /*   1: only looking in (LOOK command)  */
{
     struct room *rm;              /* the room he wants to enter           */
     struct player *plr;           /* his record (see the lair loop)       */
     int i;                        /* user numbers in the lair loop        */
     char found;                   /* a player is in the lair              */
#ifndef GCWINNT
     int j;                        /* monsters generated in the lair       */

#endif
     /* look up the room and the player */
     rm=get_room_data(room,map);
     plr=get_player(usrnum);
     found=0;
     /* no such room: nobody may go there */
     if (rm == NULL) {
          return(0);
     }
     /* an arena only lets in players up to its maximum level */
     if (rm->type == ROOM_ARENA && plr != NULL && plr->level > rm->maxlevel) {
          prf("You have progressed too far for this room.\r");
          tell_user(usrnum);
          return(0);
     }
     /*
     A room with a specific (unique) monster: create it if it is not alive
     now.  Generating a monster may take this room out of the room cache,
     so fetch the record again if the cached slot now holds another room.
     */
     if (rm->specmon != 0L && !(rm->flags&RF_SPECALIVE)) {
          /* any level (0..0x7FFF), owned by nobody (-1), not an ally */
          generate_monster(room,map,0,rm->specmon,0,0x7FFF,-1,0,0);
          if (rm->mapnum != map || rm->roomnum != room) {
               rm=get_room_data(room,map);
          }
     }
     /* a lair fills up with monsters when nobody is in it */
     if (rm->type == ROOM_LAIR) {
          /*
          Is any player in the game standing in this room now?  This
          reuses plr, so afterwards it no longer holds the entering
          player's record.  That does no harm: the only later use of plr
          is the colliseum health check, and a lair is not a colliseum.
          */
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)) {
                    plr=get_player(i);
                    if (plr != NULL && plr->room == room && plr->map == map) {
                         found=1;
                    }
               }
          }
          /*
          An empty lair: generate up to 16 monsters of the lair's monster
          group, monster number and level range, owned by nobody (-1),
          and stop early when generate_monster() returns 0 (inferred: the
          lair is full or nothing fits).
          */
          if (!found) {
#ifdef GCWINNT
               for (i=0 ; generate_monster(room,map,rm->mongroup,
                    rm->genmonster,rm->minlevel,rm->maxlevel,-1,0,0) != 0L
                 && i < 15 ; i++) {
#else
               for (j=0 ; generate_monster(room,map,rm->mongroup,
                    rm->genmonster,rm->minlevel,rm->maxlevel,-1,0,0) != 0L
                 && j < 15 ; j++) {
#endif
               }
          }
          /* the record may have left the cache meanwhile */
          if (rm->mapnum != map || rm->roomnum != room) {
               rm=get_room_data(room,map);
          }
     }
     /* the entry checks (skipped when the player only looks in) */
     if (!look_only) {
          /*
          Outside tournament play (tournament == TOURN_ON), a protected room
          cannot be entered by a player who is fighting or who is in a
          retaliation period (after attacking another player).
          */
          if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)) {
               if (is_inside_autocombat(usrnum)) {
                    prf("You may not enter that room while in combat.\r");
                    tell_user(usrnum);
                    return(0);
               }
               if (is_in_retaliation(usrnum)) {
                    prf("You may not enter that room during a retaliation "
                        "time-period.\r");
                    tell_user(usrnum);
                    return(0);
               }
          }
          /*
          Arena-safe option: a player who leaves a colliseum for any other
          room stops fighting, and everybody fighting him stops too.
          */
          if (arenasafe && from_type == ROOM_COLLISEUM
           && rm->type != ROOM_COLLISEUM) {
               kill_autocombat_against(usrnum);
               kill_autocombat(usrnum,1);
          }
          /*
          Arena-safe option: a player entering a colliseum from outside
          needs at least half of his hit points and may not be in a
          retaliation period.
          */
          if (arenasafe && rm->type == ROOM_COLLISEUM
           && from_type != ROOM_COLLISEUM) {
               if (plr != NULL && plr->hp < plr->maxhp/2) {
                    prf("You are not healthy enough to enter that room.\r");
                    tell_user(usrnum);
                    return(0);
               }
               if (is_in_retaliation(usrnum)) {
                    prf("You may not enter that room during a retaliation "
                        "time-period.\r");
                    tell_user(usrnum);
                    return(0);
               }
          }
     }
     /*
     (sic) The original tests for tournament play here and then does
     nothing either way: the compiler still emits the comparison
     (2:396A).  Probably the remains of a removed check.
     */
     if (tournament == TOURN_ON) {
     }
     return(1);
}

/*
Forgets that a player had found the hidden things of a room, when he
leaves it, hangs up (ljngame_huprou, LJNGAME) or kills himself
(commit_suicide, LJNMISC5), and from the background update
(fast_update_character, LJNBKGND).

A room counts how many players present have searched it successfully
(room.searchers); while the count is above 0 the room remembers which
hidden slots were found (room.foundmask).  When the player had found
something here (ST_SEARCHED), his flag is cleared and the room's count
goes down by one; the cached room is marked as changed.  When nobody is
left who found anything, the found slots are hidden again.
*/
void EXPORT
clear_search_flags(                /* player stops counting as a searcher  */
struct player *plr,                /*   the player                         */
struct room *rm)                   /*   the room he searched               */
{
     if (plr != NULL && rm != NULL && (plr->status&ST_SEARCHED)) {
          plr->status&=~ST_SEARCHED;
          /* one searcher fewer in this room */
          if (rm->searchers > 0) {
               rm->searchers--;
               rm->changed=1;
               /* the last one gone: everything hidden is hidden again */
               if (rm->searchers == 0) {
                    rm->foundmask=0L;
               }
          }
     }
}

/*
Returns the name of an add-on pack.  Its only caller, cmd_sysop
(LJNCMDB, 23:3203), puts it into "You must purchase the %s before you
may move through this exit." (seg61:0B45) when is_addon_activated() has
said no.  The numbers are those of is_addon_activated() above.  An
unknown number gets the text "appropriate addon (and upgrade to the
latest MajorMUD Version - most likely not available yet)", which
completes the same sentence.  The names are the char arrays
addon_dragonsteeth .. addon_guilds of the file's data (seg35:0089-020E).
*/
char *
get_addon_name(                    /* name of an add-on                    */
long addon)                        /*   add-on number                      */
{
     switch (addon) {
     case 2:
          return(addon_dragonsteeth);
     case 3:
          return(addon_cursedruins);
     case 8:
          return(addon_strangers);
     case 6:
          return(addon_terror);
     case 9:
          return(addon_risingdawn);
     case 12:
          return(addon_sandsoftime);
     case 13:
          return(addon_quests);                        /* not yet released */
     case 14:
          return(addon_unnamed);                       /* not yet released */
     case 15:
          return(addon_calltoarms);
     case 4:
          return(addon_guilds);                        /* not yet released */
     case 16:
          return(addon_savagelands);
     case 17:
          return(addon_prophecy);
     default:
          return(addon_unknown);
     }
}

#ifdef GCWINNT
/*
Moves a player out of his room through one of its exits.  This is the
heart of all movement in the realm: walking (the background cycle carries
out the direction a player typed), following a party leader, typed exit
words, bashing a door open, fleeing in fear and walking through a trap.
The how argument says which of these it is, and changes a few checks:

     how 3  following the party leader (fast_update_character, LJNBKGND)
     how 4  a "Text" exit's words were typed (execute_input, LJNPEND)
     how 5  the player bashed the door (cmd_bash, LJNCMDA)
     how 6  a spell sends the player off in a random direction (LJNSPELL,
            13:BD76; fleeing in fear, inferred)
     how 7  a trap is walked into on purpose (cmd_disarm, LJNCMDB; and
            run_room_exit_action, LJNSUPP)
     how 1  a sneaking player's move (sneak() passes it)
     how 2  a move that drags another player (drag_user() passes it)
     how 0  any other move (an ordinary walk)

Only the values 3 to 7 change what move_user() itself does.  Sneaking
and dragging are decided by the movesneak and movedrag variables that
sneak() and drag_user() set, not by how 1 and 2.

Before calling, drag_user() and sneak() may set movedrag/dragvictim and
movesneak (this file's variables) to make the move a drag or a sneak.

The steps are:
  * a held, stunned or over-loaded player cannot move at all;
  * a dragged player who is not down any more, or too heavy, is let go;
  * a sneaking player rolls to stay unseen (Perfect Stealth always does);
  * the exit's type decides whether the way is open (doors, gates, keys,
    tolls, class, race, level and alignment gates, add-on maps, timed
    exits) or does something else instead (item, action, text, trap and
    spell trap exits move the player themselves and tell the rooms);
  * for an open exit the room's own entry check (user_allowed_in_room)
    runs, the monsters in the room get a free attack at a player who was
    seen leaving, and the player (and the one he drags) is put into the
    new room.  Both rooms are told, the new room is shown, and monsters
    that follow players come along (handle_following_monsters).
Returns 1 when the player ended up in another room, 0 otherwise.  The
reason for a refusal has already been shown to the player.

Every refusal jumps to the common end of the function (finish: the Cast
exit epilogue).  The early ends that skip it reset movesneak and return
by themselves.
movedrag, dragvictim and movesneak are
this file's variables (declared at the top); dirnames[], dirnames2[],
dirnames3[] and revdir[] are LJNTABLE's direction tables.
*/
#else
/*
Moves a player out of his room through one of its exits.  This is the
heart of all movement in the realm: walking (the background cycle carries
out the direction a player typed), following a party leader, typed exit
words, bashing a door open, fleeing in fear and walking through a trap.
The how argument says which of these it is, and changes a few checks:

     how 3  following the party leader (fast_update_character, LJNBKGND)
     how 4  a "Text" exit's words were typed (execute_input, LJNPEND)
     how 5  the player bashed the door (cmd_bash, LJNCMDA)
     how 6  a spell sends the player off in a random direction (LJNSPELL,
            13:BD76; fleeing in fear, inferred)
     how 7  a trap is walked into on purpose (cmd_disarm, LJNCMDB; and
            run_room_exit_action, LJNSUPP)
     how 1  a sneaking player's move (sneak() passes it)
     how 2  a move that drags another player (drag_user() passes it)
     how 0  any other move (an ordinary walk)

Only the values 3 to 7 change what move_user() itself does.  Sneaking
and dragging are decided by the movesneak and movedrag variables that
sneak() and drag_user() set, not by how 1 and 2.

Before calling, drag_user() and sneak() may set movedrag/dragvictim and
movesneak (this file's variables) to make the move a drag or a sneak.

The steps are:
  * a held, stunned or over-loaded player cannot move at all;
  * a dragged player who is not down any more, or too heavy, is let go;
  * a sneaking player rolls to stay unseen (Perfect Stealth always does);
  * the exit's type decides whether the way is open (doors, gates, keys,
    tolls, class, race, level and alignment gates, add-on maps, timed
    exits) or does something else instead (item, action, text, trap and
    spell trap exits move the player themselves and tell the rooms);
  * for an open exit the room's own entry check (user_allowed_in_room)
    runs, the monsters in the room get a free attack at a player who was
    seen leaving, and the player (and the one he drags) is put into the
    new room.  Both rooms are told, the new room is shown, and monsters
    that follow players come along (handle_following_monsters).
Returns 1 when the player ended up in another room, 0 otherwise.  The
reason for a refusal has already been shown to the player.

The original jumps a lot: every refusal goes straight to the common end
of the function, and two kinds of early end skip parts of it.  These
jumps are written as goto finish (the Cast exit epilogue, 2:5B9A) and
goto out (the very end, 2:5CEC), which is what the code shows: the
refusals of the exit checks all share one "prf, tell_user, jump to
2:5B9A" tail (2:5092, 2:42D1).  movedrag, dragvictim and movesneak are
this file's variables (declared at the top); dirnames[], dirnames2[],
dirnames3[] and revdir[] are LJNTABLE's direction tables.
*/
#endif
char EXPORT
move_user(                         /* move a player through an exit        */
int usrnum,                        /*   channel of the player who moves    */
int direction,                     /*   exit to use, DIR_NORTH..DIR_DOWN   */
int how)                           /*   kind of move (see above)           */
{
     int dir;                      /* the exit used (copy of direction)    */
     long room,map;                /* where the player starts              */
     struct room *rm;              /* the room he starts in                */
     struct player *plr;           /* the player who moves                 */
     struct mudmsg *msg;           /* an exit's WCCMSG texts               */
     struct item *itm;             /* the key item of an Item exit         */
     int i;                        /* inventory slot                       */
     char unseen;                  /* 1 = sneaking and not noticed         */
     char moved;                   /* 1 = has reached another room         */
     long newmap;                  /* map of the room he arrives in        */
     int dmg;                      /* damage done by a trap                */
     int chance;                   /* sneak chance, percent                */
     int charges;                  /* uses left of the key item            */
     char buf[80];                 /* " (Dragging NAME)" or empty          */
     int abil;                     /* value of an Ability exit's ability   */

     /* the original copies the direction into a local first (2:3AC0) */
     dir=direction;
     plr=get_player(usrnum);
     unseen=0;
     moved=0;
     /* no player record on this channel: nothing to move */
     if (plr == NULL) {
#ifdef GCWINNT
          return(moved);
#else
          return(0);
#endif
     }
     /* moving away ends any backstab the player was setting up */
     clear_backstab_attack_type(usrnum);
     /*
     A held or stunned player cannot move.  If he was following his party
     leader he drops out of the party's march as well.
     */
     if (plr->status2&ST2_HELD) {
          prf("You can't seem to move anywhere!\r");
          tell_user(usrnum);
          if (how == 3) {
               stop_following(plr->leader,usrnum);
          }
          return(moved);
     }
     else if (plr->status2&ST2_KNOCKEDDOWN) {
          prf("You are too stunned to move anywhere!\r");
          tell_user(usrnum);
          if (how == 3) {
               stop_following(plr->leader,usrnum);
          }
          return(moved);
     }
     /*
     Following the party leader: a sneaking follower keeps sneaking, but
     nobody may drag someone along in a party march.
     */
     if (how == 3) {
          if (plr->status&ST_SNEAKING) {
               movesneak=1;
               prf(ANSI_CLRLINE ANSI_GREY);
               prf("Sneaking...\r");
               tell_user(usrnum);
          }
          if (plr->dragging != -1) {
               prf(ANSI_CLRLINE ANSI_WHITE);
               prf("You may not drag someone while in a party!\r");
               tell_user(usrnum);
               movedrag=0;
               plr->status&=~ST_DRAGGING;
               plr->dragging=-1;
          }
     }
     /*
     Remember where the player starts.  newmap is the map of the room he
     will arrive in: the same map, unless a Map Change exit says otherwise.
     */
     room=plr->room;
     map=plr->map;
     newmap=map;
#ifdef GCWINNT
     FRESH_RECORD(rm,get_room_data(room,map));
#else
     rm=get_room_data(room,map);
#endif
     if (rm == NULL) {
#ifdef GCWINNT
          movesneak=0;
          return(moved);
#else
          goto out;
#endif
     }
     /* moving ends hiding, resting and meditating */
     plr->hidden=0;
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     /* a player carrying more than he can (over 100%) cannot move */
     get_encumbrance_percent(-1,plr);
     if (plr->encumpct > 100) {
          prf(ANSI_CLRLINE ANSI_WHITE);
          prf("You are too heavy to move!\r");
          tell_user(usrnum);
          if (how == 3) {
               stop_following(plr->leader,usrnum);
          }
#ifdef GCWINNT
          movesneak=0;
          return(moved);
#else
          goto out;
#endif
     }
     /*
     Dragging: only a player who is down (no hit points left) can be
     dragged, and only if he is not too heavy.  Otherwise the drag ends
     here and the player walks alone.  buf gets the " (Dragging NAME)" text
     that the movement messages append.
     */
     if (movedrag) {
          /*
          Declared in this block, as the stack layout shows: vplr sits at
          bp-0x2E (2:3CA8), after the compiler's own temporary for
          plr->evil at bp-0x2A (Alignment exit, 2:5044).  Declared at the
          top of the function it would take bp-0x2A itself.
          */
          struct player *vplr;      /* the player being dragged             */

          vplr=get_player(dragvictim);
          if (vplr != NULL) {
               /* work out how loaded he is (sets vplr->encumpct) */
               get_encumbrance_percent(-1,vplr);
               if (vplr->encumpct > 100) {
                    /* too heavy: tell him, and stop dragging */
                    prf(ANSI_CLRLINE ANSI_WHITE);
                    prf("You are too heavy to be dragged!\r");
                    tell_user(dragvictim);
                    movedrag=0;
                    plr->status&=~ST_DRAGGING;
                    plr->dragging=-1;
                    buf[0]='\0';
               }
               else if (vplr->hp > 0) {
                    /* he has got up again: let him go */
                    movedrag=0;
                    plr->status&=~ST_DRAGGING;
                    plr->dragging=-1;
                    buf[0]='\0';
               }
               else {
                    /* still down: he comes along, and is named */
                    sprintf(buf," (Dragging %s)",vplr->firstname);
               }
          }
          else {
               /*
               The dragged player is gone (logged off): the drag ends, but
               this one move still says "something" is dragged along.
               */
               plr->status&=~ST_DRAGGING;
               plr->dragging=-1;
               strcpy(buf," (Dragging something)");
          }
     }
     else {
          /* not dragging: nothing to add to the messages */
          buf[0]='\0';
     }
     /*
     Sneaking: Perfect Stealth always goes unnoticed; anyone else rolls
     0..101 against his hide/sneak chance and stops sneaking on a failure.
     */
     if (movesneak) {
          if (user_has_ability(ABL_PERFECTSTEALTH,-1,plr)) {
               unseen=1;
          }
          else {
               /* chance in percent, at most 100 */
               chance=calc_hide_sneak_chance(plr,100,usrnum);
               if (genrdn(0,101) < chance) {
                    unseen=1;
               }
               else {
                    plr->status&=~ST_SNEAKING;
               }
          }
     }
     /* is there an exit that way at all? (0 = none; else at the end) */
     if (rm->exits[dir] != 0L) {
          /*
          The player stops counting as one who searched this room
          (ST_SEARCHED); when the last searcher leaves, the hidden things
          found there are hidden again (clear_search_flags, 2:397C).
          */
          clear_search_flags(plr,rm);
          /*
          The exit type decides whether the player may pass.  A case that
          ends with break lets him through to the normal move below; a
          refusal tells him why and jumps to finish.  The cases stand in
          the order of the original's code.
          */
          switch (rm->exittypes[dir]) {
          case EXIT_SPELL:
               /*
               A Spell exit lets through only a move of kind 3 (behind the
               leader) or 4 (by typed words); a plain walk is told that a
               spell is needed.  No exit with a condition may be passed
               while dragging someone.
               */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (how != 3 && how != 4) {
                    prf(ANSI_LTREDBLK);
                    prf("You need to cast a spell to go that way!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_KEY:
               /*
               exitpar2s != 0: the door is locked; only a bash (how 5)
               gets through it.
               */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (rm->exitpar2s[dir] != 0 && how != 5) {
                    prf(ANSI_LTREDBLK);
                    prf("There is a closed door in that direction!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_ITEM:
               /*
               The player must carry the item numbered exitpar1s.  If he
               does, this exit moves him itself: the rooms get the texts
               of message exitpar3s, the new room is shown and one use of
               the item is spent.
               */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (plr->items[i] == rm->exitpar1s[dir]) {
                         /* found it: the exit's texts are message exitpar3s */
                         msg=get_message_data(rm->exitpar3s[dir]);
                         if (msg != NULL) {
                              /* msgs[1]: seen in the room he leaves */
                              if (msg->msgs[1][0] != '\0') {
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[1],
                                       spr("%s%s",ANSI_GREEN,plr->firstname),
                                       dirnames[dir]);
                                   prf("\r");
                                   tell_room(map,room,usrnum,-1,TRN_ALWAYS,
                                             TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                              }
                              /* msgs[2]: seen in the room he enters */
                              if (msg->msgs[2][0] != '\0') {
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[2],
                                       spr("%s%s",ANSI_GREEN,plr->firstname),
                                       dirnames[revdir[dir]]);
                                   prf("\r");
                                   tell_room(map,rm->exits[dir],usrnum,
                                             dragvictim,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                         }
                         /* carry him through (he counts as just arrived) */
                         moved=1;
                         plr->status|=ST_JUSTARRIVED;
                         set_user_location(usrnum,rm->exits[dir],newmap,0);
                         /* msgs[0]: the player's own text, before the room */
                         if (msg != NULL && msg->msgs[0][0] != '\0') {
                              prf(ANSI_CLRLINE ANSI_GREEN);
                              prf("%s\r",msg->msgs[0]);
                         }
                         /* show the new room, entered from the far side */
                         display_room_desc(usrnum,
                                           get_user_display_mode(usrnum),0,
                                           revdir[dir],0);
#ifdef GCWINNT
                         /*
                         Spend a use of the item.  deduct_item_charge()
                         finds the inventory slot by item number and use
                         count (charges), takes one use off it and drops
                         the item when it is used up.  The Item exit then
                         ends here: no prompt, and dragvictim
                         is not reset.
                         */
#else
                         /*
                         Spend a use of the item.  deduct_item_charge()
                         finds the inventory slot by item number and use
                         count (charges), takes one use off it and drops
                         the item when it is used up.  The Item exit then
                         ends here (goto out): no prompt, and dragvictim
                         is not reset.
                         */
#endif
                         itm=get_item_data(plr->items[i]);
                         charges=plr->itemuses[i];
                         if (itm != NULL) {
                              deduct_item_charge(usrnum,itm,&charges);
                         }
#ifdef GCWINNT
                         movesneak=0;
                         return(moved);
#else
                         goto out;
#endif
                    }
               }
               /*
               Not carried: show message exitpar2s (the player's text, and
               the room's text) or the standard refusal.
               */
               msg=get_message_data(rm->exitpar2s[dir]);
               if (msg != NULL) {
                    /* msgs[0] to the player, msgs[1] to the room */
                    if (msg->msgs[0][0] != '\0') {
                         prf(ANSI_CLRLINE ANSI_YELLOW);
                         prf("%s\r",msg->msgs[0]);
                         tell_user(usrnum);
                    }
                    if (msg->msgs[1][0] != '\0') {
                         prf(ANSI_CLRLINE ANSI_YELLOW);
                         prf(msg->msgs[1],
                             spr("%s%s",ANSI_GREEN,plr->firstname));
                         prf("\r");
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
               }
               else {
                    /* no message: the standard refusal */
                    prf("You do not have the appropriate item to go that "
                        "direction!\r");
                    tell_user(usrnum);
               }
               goto finish;
          case EXIT_TOLL:
               /* exitpar1s gold crowns (CUR_GOLD) are paid to pass */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (check_currency(usrnum,0L,0L,rm->exitpar1s[dir],0L,0L)) {
                    /*
                    He can pay.  Paying gives a sneaker away (unseen is
                    cleared).  deduct_currency() with show 1 writes the
                    amount paid into the sentence (inferred from the two
                    halves of the text around it).
                    */
                    prf(ANSI_NORMAL);
                    unseen=0;
                    prf("You just paid");
                    deduct_currency(usrnum,0L,0L,rm->exitpar1s[dir],0L,0L,1);
                    prf(" in toll charges.\r");
                    tell_user(usrnum);
                    break;
               }
               /* (the amount is shown from the low word only) */
               prf("You do not have enough to cover the toll of %d %s.\r",
                   (int)rm->exitpar1s[dir],
                   proper_currency_name(rm->exitpar1s[dir],CUR_GOLD));
               tell_user(usrnum);
               goto finish;
          case EXIT_ACTION:
               /*
               An action exit (exitpar1s = WCCMSG message, 0 = a plain exit)
               moves a player who is seen; a player sneaking unseen walks
               through as through a normal exit.
               */
               if (rm->exitpar1s[dir] == 0L || unseen) {
                    break;
               }
               if (!user_allowed_in_room(usrnum,rm->exits[dir],newmap,
                                         rm->type,0)) {
                    prf("You are not permitted in that room!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               /* no such message: treat it as an ordinary exit */
               msg=get_message_data(rm->exitpar1s[dir]);
               if (msg == NULL) {
                    break;
               }
               /*
               Move the player, and the one he drags, into the room on the
               same map (an Action exit cannot change maps).
               */
               set_user_location(usrnum,rm->exits[dir],plr->map,0);
               if (movedrag) {
                    clear_search_flags(get_player(dragvictim),rm);
                    set_user_location(dragvictim,rm->exits[dir],plr->map,0);
               }
               /* msgs[1] for the room left, msgs[2] for the room entered */
               if (msg->msgs[1][0] != '\0') {
                    prf(ANSI_CLRLINE ANSI_YELLOW);
                    prf(msg->msgs[1],
                        spr("%s%s",ANSI_GREEN,get_user_name(usrnum)),buf);
                    prf("\r");
                    tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
               if (msg->msgs[2][0] != '\0') {
                    prf(ANSI_CLRLINE ANSI_YELLOW);
                    prf(msg->msgs[2],
                        spr("%s%s",ANSI_GREEN,get_user_name(usrnum)),buf);
                    prf("\r");
                    tell_room(map,get_user_room(usrnum),usrnum,dragvictim,
                              TRN_ALWAYS,TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
               /* msgs[0]: the player's own text */
               if (msg->msgs[0][0] != '\0') {
                    prf(ANSI_CLRLINE ANSI_GREEN);
                    prf(msg->msgs[0],buf);
                    prf("\r");
               }
               /* show him the new room, and the dragged player too */
               display_room_desc(usrnum,get_user_display_mode(usrnum),0,
                                 revdir[dir],0);
               if (movedrag) {
                    prf(ANSI_LTREDBLK);
                    prf("%s is dragging you around.\r",get_user_name(usrnum));
                    tell_user(dragvictim);
                    display_room_desc(dragvictim,
                                      get_user_display_mode(dragvictim),0,
                                      revdir[dir],0);
               }
               moved=1;
               goto finish;
          case EXIT_GATE:
               /* exitpar1s: 1 or 2 = the gate is closed (two spellings) */
               if (rm->exitpar1s[dir] == 1L) {
                    prf(ANSI_LTREDBLK);
                    prf("The gate is Closed!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               else if (rm->exitpar1s[dir] == 2L) {
                    prf(ANSI_LTREDBLK);
                    prf("The gate is closed!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_DOOR:
               /* exitpar1s: 1 or 2 = the door is closed (two spellings) */
               if (rm->exitpar1s[dir] == 1L) {
                    prf(ANSI_LTREDBLK);
                    prf("The door is Closed!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               else if (rm->exitpar1s[dir] == 2L) {
                    prf(ANSI_LTREDBLK);
                    prf("The door is closed!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_TEXT:
               /*
               A text exit is used by typing its words (how 4) or by
               following a leader who did (how 3); otherwise it is not
               there.  exitpar3s is its message (0 = a plain exit).
               (The refusal is the else branch.  A leading
               "if (how != 4 && how != 3)" test gives the same code but
               puts the literal "There is no exit..." before "%s%s%s" in
               the data segment, so the original was evidently an
               if/else.)
               */
               if (how == 4 || how == 3) {
                    /* without a message it works like an ordinary exit */
                    if (rm->exitpar3s[dir] == 0L) {
                         break;
                    }
                    msg=get_message_data(rm->exitpar3s[dir]);
                    if (msg == NULL) {
                         break;
                    }
                    /* the room's own entry rules still apply */
                    if (!user_allowed_in_room(usrnum,rm->exits[dir],newmap,
                                              rm->type,0)) {
                         prf("You are not permitted in that room!\r");
                         tell_user(usrnum);
                         goto finish;
                    }
                    /* move him (and the one he drags), same map */
                    set_user_location(usrnum,rm->exits[dir],plr->map,0);
                    if (movedrag) {
                         set_user_location(dragvictim,rm->exits[dir],
                                           plr->map,0);
                    }
                    /* msgs[1]: the room he left sees him go (name yellow) */
                    if (msg->msgs[1][0] != '\0') {
                         prf(ANSI_CLRLINE);
                         prf(msg->msgs[1],
                             spr("%s%s%s",ANSI_YELLOW,get_user_name(usrnum),
                                 ANSI_GREEN),buf);
                         prf("\r");
                         tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
                    clrprf();
                    /* msgs[2]: the room he enters sees him arrive */
                    if (msg->msgs[2][0] != '\0') {
                         prf(ANSI_CLRLINE ANSI_GREEN);
                         prf(msg->msgs[2],
                             spr("%s%s%s",ANSI_YELLOW,get_user_name(usrnum),
                                 ANSI_GREEN),buf);
                         prf("\r");
                         tell_room(map,plr->room,usrnum,dragvictim,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
                    /*
                    Empty the output buffer once more, by hand as well as with
                    clrprf() (both are in the original, 2:4856-4881).
                    */
                    clrprf();
                    prfptr=prfbuf;
                    *prfptr='\0';
                    /* msgs[0]: the player's own text */
                    if (msg->msgs[0][0] != '\0') {
                         prf(ANSI_CLRLINE ANSI_YELLOW);
                         prf(msg->msgs[0],buf);
                         prf("\r");
                         tell_user(usrnum);
                    }
                    /*
                    Typed words come from the input handler, so the room and a
                    fresh prompt are sent at once (also to the dragged player).
                    */
                    display_room_desc(usrnum,get_user_display_mode(usrnum),0,
                                      revdir[dir],0);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    if (movedrag) {
                         prf(ANSI_LTREDBLK);
                         prf("%s is dragging you around.\r",
                             get_user_name(usrnum));
                         tell_user(dragvictim);
                         display_room_desc(dragvictim,
                                           get_user_display_mode(dragvictim),0,
                                           revdir[dir],0);
                         prf_prompt(dragvictim);
                         tell_user(dragvictim);
                    }
                    moved=1;
                    goto finish;
               }
               else {
                    prf("There is no exit in that direction!\r");
                    tell_user(usrnum);
                    goto finish;
               }
          case EXIT_TRAP:
               /*
               exitpar2s says when the trap springs: 0 or 3 always, 2 only
               when walked into on purpose (how 7), 1 and 4 never (the
               exit is then an ordinary one).  It does exitpar1s/2 to
               exitpar1s+1 damage; exitpar3s is its message.
               */
               switch (rm->exitpar2s[dir]) {
#ifndef GCWINNT
               case 1:
               case 4:
                    /* not armed: on to the normal move */
                    break;
#endif
               case 2:
                    /* only on purpose; otherwise there seems to be no exit */
                    if (how != 7) {
                         prf("There is no exit in that direction!\r");
                         tell_user(usrnum);
                         goto finish;
                    }
                    /* fall through: walked into on purpose */
               case 0:
               case 3:
                    /* the damage, and the texts of message exitpar3s */
                    dmg=genrdn((int)(rm->exitpar1s[dir]/2),
                               (int)rm->exitpar1s[dir]+1);
                    plr->hp-=dmg;
                    msg=get_message_data(rm->exitpar3s[dir]);
                    if (msg != NULL) {
                         if (msg->msgs[1][0] != '\0') {
                              prf(ANSI_CLRLINE ANSI_YELLOW);
                              prf(msg->msgs[1],
                                  spr("%s%s",ANSI_GREEN,plr->firstname));
                              prf("\r");
                              tell_room(map,room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                                        TELL_PROMPT,TELL_NOCOLOR);
                         }
                         if (msg->msgs[2][0] != '\0') {
                              prf(ANSI_CLRLINE ANSI_YELLOW);
                              prf(msg->msgs[2],
                                  spr("%s%s",ANSI_GREEN,plr->firstname));
                              prf("\r");
                              tell_room(map,rm->exits[dir],usrnum,dragvictim,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                         }
                    }
                    /*
                    (sic) The room's entry check runs, but its answer is not
                    used: the trap carries the player in either way.
                    */
                    if (user_allowed_in_room(usrnum,rm->exits[dir],newmap,
                                             rm->type,0)) {
                    }
                    /* through the exit he goes, hurt */
                    moved=1;
                    plr->status|=ST_JUSTARRIVED;
                    set_user_location(usrnum,rm->exits[dir],newmap,0);
                    if (msg != NULL) {
                         /* msgs[0] gets the damage done as its %d */
                         if (msg->msgs[0][0] != '\0') {
                              prf(ANSI_CLRLINE ANSI_GREEN);
                              prf(msg->msgs[0],dmg);
                              prf("\r");
                         }
                         display_room_desc(usrnum,
                                           get_user_display_mode(usrnum),0,
                                           revdir[dir],0);
                    }
                    goto finish;
               default:
                    /* any other setting: nothing happens, he stays */
                    goto finish;
#ifdef GCWINNT
               case 1:
               case 4:
                    /* not armed: on to the normal move */
                    break;
#endif
               }
               break;
          case EXIT_SPELLTRAP:
               /*
               A spell trap: exitpar2s as for a trap, exitpar1s the spell
               cast on the player, exitpar4s its message.
               */
               switch (rm->exitpar2s[dir]) {
#ifndef GCWINNT
               case 1:
               case 4:
                    /* not armed: on to the normal move */
                    break;
#endif
               case 2:
                    /* only on purpose; otherwise there seems to be no exit */
                    if (how != 7) {
                         prf("There is no exit in that direction!\r");
                         tell_user(usrnum);
                         goto finish;
                    }
                    /* fall through: walked into on purpose */
               case 0:
               case 3:
                    /*
                    The room texts here end with a blank line ("\r\r")
                    and have no line-clearing prefix.
                    */
                    msg=get_message_data(rm->exitpar4s[dir]);
                    if (msg != NULL) {
                         if (msg->msgs[1][0] != '\0') {
                              prf(msg->msgs[1],
                                  spr("%s%s",ANSI_GREEN,plr->firstname));
                              prf("\r\r");
                              tell_room(map,room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                                        TELL_PROMPT,TELL_NOCOLOR);
                         }
                         if (msg->msgs[2][0] != '\0') {
                              prf(msg->msgs[2],
                                  spr("%s%s",ANSI_GREEN,plr->firstname));
                              prf("\r\r");
                              tell_room(map,rm->exits[dir],usrnum,dragvictim,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                         }
                    }
                    /*
                    (sic) msgs[0] is read without the NULL check above, and
                    its %d gets dmg, which only a Trap exit sets (here it
                    holds whatever was on the stack).
                    */
                    if (msg->msgs[0][0] != '\0') {
                         prf(ANSI_CLRLINE ANSI_GREEN);
                         prf(msg->msgs[0],dmg);
                         prf("\r");
                         tell_user(usrnum);
                    }
                    /* the trap's spell strikes the player */
                    room_cast_on_user(usrnum,(int)rm->exitpar1s[dir]);
                    moved=1;
                    /*
                    The spell may have moved the player already (teleport)
                    or killed him; only if he is still where he started is
                    he carried through the exit.
                    */
                    plr=get_player(usrnum);
                    if (plr->room == room && plr->map == map) {
                         plr->status|=ST_JUSTARRIVED;
                         set_user_location(usrnum,rm->exits[dir],newmap,0);
                    }
                    display_room_desc(usrnum,get_user_display_mode(usrnum),0,
                                      revdir[dir],0);
                    goto finish;
               default:
                    /* any other setting: nothing happens, he stays */
                    goto finish;
#ifdef GCWINNT
               case 1:
               case 4:
                    /* not armed: on to the normal move */
                    break;
#endif
               }
               break;
          case EXIT_HIDDEN:
               /*
               A hidden exit can be passed when it is passable, has been
               found by searching, or is visible but blocked (EXF_ flags
               in exitpar1s); otherwise it does not seem to be there.
               */
               if ((rm->exitpar1s[dir]&EXF_PASSABLE)
                || (rm->exitpar1s[dir]&EXF_VISSEARCHED)
                || (rm->exitpar1s[dir]&EXF_VISBLOCKED)) {
                    break;
               }
#ifdef GCWINNT
               prf("There is no exit in that direction!\r");
               tell_user(usrnum);
               goto finish;
#endif
               /* fall through: not found yet */
          case EXIT_REMOTE:
               /*
               A Remote Action exit is never walked through (it is worked
               from elsewhere, inferred from its name): no exit here.
               */
               prf("There is no exit in that direction!\r");
               tell_user(usrnum);
               goto finish;
          case EXIT_CLASS:
               /*
               exitpar1s != 0: only that class may pass; otherwise
               exitpar2s != 0: every class but that one may pass.  Not
               while dragging, and never in a tournament.
               */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               /* tournament play (TOURNAMENT_PLAY option) is on */
               if (tournament == TOURN_ON) {
                    prf(ANSI_CLRLINE);
                    prf("You may not go through this exit during tournament "
                        "play!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (rm->exitpar1s[dir] != 0L) {
                    /* class-only exit: any other class is refused */
                    if (plr->class != rm->exitpar1s[dir]) {
                         prf(ANSI_CLRLINE);
                         prf("You may not go through this exit!\r");
                         tell_user(usrnum);
                         goto finish;
                    }
               }
               /* class-barred exit: that one class is refused */
               else if (rm->exitpar2s[dir] != 0
                     && plr->class == rm->exitpar2s[dir]) {
                    prf(ANSI_CLRLINE);
                    prf("You may not go through this exit!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_RACE:
               /* the same as a class exit, for the race */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               /* tournament play (TOURNAMENT_PLAY option) is on */
               if (tournament == TOURN_ON) {
                    prf(ANSI_CLRLINE);
                    prf("You may not go through this exit during tournament "
                        "play!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (rm->exitpar1s[dir] != 0L) {
                    /* race-only exit: any other race is refused */
                    if (plr->race != rm->exitpar1s[dir]) {
                         prf(ANSI_CLRLINE);
                         prf("You may not go through this exit!\r");
                         tell_user(usrnum);
                         goto finish;
                    }
               }
               /* race-barred exit: that one race is refused */
               else if (rm->exitpar2s[dir] != 0
                     && plr->race == rm->exitpar2s[dir]) {
                    prf(ANSI_CLRLINE);
                    prf("You may not go through this exit!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_LEVEL:
               /*
               exitpar1s: lowest level allowed, exitpar2s: highest (0 = no
               limit on that side)
               */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               /* tournament play (TOURNAMENT_PLAY option) is on */
               if (tournament == TOURN_ON) {
                    prf(ANSI_CLRLINE);
                    prf("You may not go through this exit during tournament "
                        "play!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (rm->exitpar1s[dir] != 0L
                && plr->level < rm->exitpar1s[dir]) {
                    prf(ANSI_CLRLINE);
                    prf("You have not progressed far enough to go through "
                        "this exit!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (rm->exitpar2s[dir] != 0
                && plr->level > rm->exitpar2s[dir]) {
                    prf(ANSI_CLRLINE);
                    prf("You have progressed too far to go through this "
                        "exit!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_ALIGNMENT:
               /*
               The player's evil points must lie between exitpar1s (read
               as an int) and exitpar2s.  The compiler keeps plr->evil in
               a temporary of its own between the two tests (2:5044,
               2:506B).
               */
               if (dragvictim != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You may not drag anyone through this exit.\r");
                    tell_user(usrnum);
                    goto finish;
               }
               /* tournament play (TOURNAMENT_PLAY option) is on */
               if (tournament == TOURN_ON) {
                    prf(ANSI_CLRLINE);
                    prf("You may not go through this exit during tournament "
                        "play!\r");
                    tell_user(usrnum);
                    goto finish;
               }
#ifdef GCWINNT
               if (plr->evil < (SHORT)rm->exitpar1s[dir]) {
#else
               if (plr->evil < (int)rm->exitpar1s[dir]) {
#endif
                    prf(ANSI_CLRLINE);
                    prf("You are too good to go through this exit!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               if (plr->evil > rm->exitpar2s[dir]) {
                    prf(ANSI_CLRLINE);
                    prf("You are too evil to go through this exit!\r");
                    tell_user(usrnum);
                    goto finish;
               }
               break;
          case EXIT_MAPCHANGE:
               /*
               The exit leads into map exitpar1s.  The map number is also
               the add-on number: map 1 is the base game, the others come
               with the add-ons (Dragon's Teeth is add-on and map 2, see
               get_addon_name()).  is_addon_activated() (registration
               code, recreated with its checks unchanged) says whether
               the sysop has entered a valid activation code for it.
               */
               newmap=rm->exitpar1s[dir];
               if (is_addon_activated(newmap)) {
                    /* activated: on to the normal move, into that map */
                    break;
               }
               /* not activated: tell the player which add-on is needed */
               prf(ANSI_CLRLINE);
               prf("%sYour sysop must purchase the %s%s%s before you may "
                   "move through this exit.\r",ANSI_GREY,ANSI_WHITE,
                   get_addon_name(newmap),ANSI_GREY);
               tell_user(usrnum);
               goto finish;
          case EXIT_TIMED:
               /*
               A timed exit is closed while exitpar3s is not 0 (LJNEXITS
               opens and closes it).  The refusal is msgs[2] of message
               exitpar1s, or a standard text.
               */
               if (rm->exitpar3s[dir] == 0L) {
                    /* open now */
                    break;
               }
               /* closed: the exit's own text gets the direction as %s */
               prf(ANSI_CLRLINE);
               msg=get_message_data(rm->exitpar1s[dir]);
               if (msg != NULL && msg->msgs[2][0] != '\0') {
                    prf(msg->msgs[2],dirnames[dir]);
               }
               else {
                    prf("You may not pass through that exit at this point in "
                        "time.");
               }
               prf("\r");
               tell_user(usrnum);
               goto finish;
          case EXIT_CAST:
               /*
               Passing casts spell exitpar1s on the player first.  If that
               kills, holds or stuns him he stays; otherwise message
               exitpar3s is shown and he walks on.
               */
               if (rm->exitpar1s[dir] == 0L) {
                    break;
               }
               room_cast_on_user(usrnum,(int)rm->exitpar1s[dir]);
               /* dead (below 0 hit points), held or stunned: he stays */
               if (plr->hp < 0 || plr->status2&ST2_HELD
                || plr->status2&ST2_KNOCKEDDOWN) {
                    goto finish;
               }
               /* no message, or no such message: just walk on */
               if (rm->exitpar3s[dir] == 0L) {
                    break;
               }
               msg=get_message_data(rm->exitpar3s[dir]);
               if (msg == NULL) {
                    break;
               }
               /* msgs[0] to the player, msgs[1] to the room he leaves */
               if (msg->msgs[0][0] != '\0') {
                    prf(ANSI_CLRLINE);
                    prf("%s\r",msg->msgs[0]);
                    tell_user(usrnum);
               }
               if (msg->msgs[1][0] == '\0') {
                    break;
               }
               prf(ANSI_CLRLINE);
               prf(msg->msgs[1],spr("%s",plr->firstname));
               prf("\r");
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
               break;
          case EXIT_ABILITY:
               /*
               Only a player whose ability exitpar1s lies between exitpar2s
               and exitpar3s may pass.  Anyone else sees message exitpar4s
               (nothing if there is none) and stays.
               */
               if (rm->exitpar1s[dir] != 0L
                && user_has_ability((int)rm->exitpar1s[dir],-1,plr)) {
                    abil=get_user_ability_value((int)rm->exitpar1s[dir],-1,
                                                plr,0,NULL);
                    /*
                    In range: on to the normal move.  The upper bound is
                    compared as an unsigned long (2:5382 ja), so a
                    negative ability value never passes it.
                    */
                    if (rm->exitpar2s[dir] <= abil
                     && abil <= (unsigned long)rm->exitpar3s[dir]) {
                         break;
                    }
               }
               /* refused: show message exitpar4s, if there is one */
               if (rm->exitpar4s[dir] == 0L) {
                    goto finish;
               }
               msg=get_message_data(rm->exitpar4s[dir]);
               if (msg == NULL) {
                    goto finish;
               }
               if (msg->msgs[0][0] != '\0') {
                    prf(ANSI_CLRLINE);
                    prf("%s\r",msg->msgs[0]);
                    tell_user(usrnum);
               }
               if (msg->msgs[1][0] == '\0') {
                    goto finish;
               }
               prf(ANSI_CLRLINE);
               prf(msg->msgs[1],spr("%s",plr->firstname));
               prf("\r");
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
               goto finish;
          case EXIT_NORMAL:
               /*
               An ordinary exit has nothing to check.  Ticket, User Count,
               Block Guard and Delay exits (17-19, 21) have no case here
               either and pass like ordinary exits (the jump table at
               2:5D0D sends them to the same place); whether other code
               checks them is not known from this function.
               */
               break;
          }
          /*
          The way is open.  The room's own rules (owner, gang house, arena
          and so on, user_allowed_in_room) have the last word.
          */
          if (!user_allowed_in_room(usrnum,rm->exits[dir],newmap,rm->type,
                                    0)) {
               prf("You are not permitted in that room!\r");
               tell_user(usrnum);
               goto finish;
          }
          /*
          A player who is seen leaving gives the monsters in the room a
          free attack.  If it costs him a life (give_monsters_a_free_attack
          returns 1), the move is off.  If it leaves him held or stunned,
          he stays too, and drops out of his party's march.
          */
          if (!unseen) {
               if (give_monsters_a_free_attack(usrnum)) {
                    goto finish;
               }
               if (plr->status2&ST2_HELD || plr->status2&ST2_KNOCKEDDOWN) {
                    if (how == 3) {
                         stop_following(plr->leader,usrnum);
                    }
#ifdef GCWINNT
                    movesneak=0;
                    return(moved);
#else
                    goto out;
#endif
               }
          }
          /*
          Move the player (and the one he drags).  The room record is
          fetched again first, presumably because the free attack may have
          reused its cache slot (inferred).
          */
#ifdef GCWINNT
          FRESH_RECORD(rm,get_room_data(room,map));
#else
          rm=get_room_data(room,map);
#endif
          moved=1;
          plr->status|=ST_JUSTARRIVED;
          set_user_location(usrnum,rm->exits[dir],newmap,0);
          if (movedrag) {
               set_user_location(dragvictim,rm->exits[dir],newmap,0);
          }
          /*
          The rooms next to the new one hear movement (display_entry_
          movement), unless he follows his leader or sneaks in unseen.
          */
          if (how != 3 && (!movesneak || !unseen)) {
               display_entry_movement((long)revdir[dir],rm->exits[dir],newmap);
          }
          /* a party member is told where the march went */
          if (how == 3) {
               prf(ANSI_CLRLINE ANSI_GREY);
               prf(" -- Following your Party leader %s --\r",dirnames[dir]);
               tell_user(usrnum);
          }
          /* a player who was seen: no longer hidden, and both rooms told */
          if (!unseen) {
               plr->hidden=0;
               if (movesneak) {
                    /*
                    A failed sneak: he stops sneaking, and both rooms are
                    told that he was noticed.  The "you make a sound" roll
                    is made against his own perception, so a perceptive
                    sneaker hears it more often (as in the original;
                    purpose unknown).
                    */
                    plr->status&=~ST_SNEAKING;
                    if (genrdn(0,100) < plr->perception) {
                         prf(ANSI_FGRED);
                         prf("You make a sound as you enter the room!\r");
                         tell_user(usrnum);
                    }
                    prf(ANSI_CLRLINE);
                    prf(ANSI_BROWN);
                    if (dir == DIR_UP) {
                         prf("You notice %s sneaking out upwards%s.\r",
                             get_user_name(usrnum),buf);
                    }
                    else if (dir == DIR_DOWN) {
                         prf("You notice %s sneaking out downwards%s.\r",
                             get_user_name(usrnum),buf);
                    }
                    else {
                         prf("You notice %s sneaking out to the %s%s.\r",
                             get_user_name(usrnum),dirnames[dir],buf);
                    }
                    tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
                    /* and the room he sneaks into */
                    prf(ANSI_CLRLINE);
                    prf(ANSI_BROWN);
                    if (revdir[dir] == DIR_UP) {
                         prf("You notice %s sneak in from above%s.\r",
                             get_user_name(usrnum),buf);
                    }
                    else if (revdir[dir] == DIR_DOWN) {
                         prf("You notice %s sneak in from below%s.\r",
                             get_user_name(usrnum),buf);
                    }
                    else {
                         prf("You notice %s sneak in from the %s%s.\r",
                             get_user_name(usrnum),dirnames[revdir[dir]],buf);
                    }
                    tell_room(newmap,get_user_room(usrnum),usrnum,dragvictim,
                              TRN_ALWAYS,TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    /*
                    A plain walk.  Each line goes out in parts so that the
                    name and the text get their own colours (COL_ rows):
                    clear the line, the name, the text, then the line end
                    with the listener's prompt.
                    */
                    prf(ANSI_CLRLINE);
                    tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,TRB_ALL,
                              TELL_NOPROMPT,TELL_NOCOLOR);
                    prf("%s",plr->firstname);
                    tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,TRB_ALL,
                              TELL_NOPROMPT,COL_MOVENAME);
                    /*
                    " \b" (a space and a backspace, which show nothing) is
                    put into some of the texts; the three ways of saying
                    "just left to the north" differ only in where it goes
                    (purpose unknown).
                    */
                    if (dir == DIR_UP) {
                         prf(" just left up%swards%s."," \b",buf);
                    }
                    else if (dir == DIR_DOWN) {
                         prf(" just left down%swards%s."," \b",buf);
                    }
                    else {
                         /* one of three wordings at random (4 = the first) */
                         switch (genrdn(1,4)) {
                         case 1:
                         default:
                              prf(" just left to t%she %s%s."," \b",
                                  dirnames[dir],buf);
                              break;
                         case 2:
                              prf(" just left to %sthe %s%s."," \b",
                                  dirnames2[dir],buf);
                              break;
                         case 3:
                              prf(" just left to th%se %s%s."," \b",
                                  dirnames3[dir],buf);
                              break;
                         }
                    }
                    tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,TRB_ALL,
                              TELL_NOPROMPT,COL_MOVETEXT);
                    prf("\r");
                    tell_room(map,room,usrnum,dragvictim,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,COL_LINEEND);
                    /* the same for the room he walks into */
                    clrprf();
                    prf(ANSI_CLRLINE);
                    tell_room(newmap,get_user_room(usrnum),usrnum,dragvictim,
                              TRN_ALWAYS,TRB_ALL,TELL_NOPROMPT,TELL_NOCOLOR);
                    prf("%s",plr->firstname);
                    tell_room(newmap,plr->room,usrnum,dragvictim,TRN_ALWAYS,
                              TRB_ALL,TELL_NOPROMPT,COL_MOVENAME);
                    if (revdir[dir] == DIR_UP) {
                         prf(" walks into the room from above%s.",buf);
                    }
                    else if (revdir[dir] == DIR_DOWN) {
                         prf(" walks into the room from below%s.",buf);
                    }
                    else {
                         prf(" walks into the room from the %s%s.",
                             dirnames[revdir[dir]],buf);
                    }
                    tell_room(newmap,plr->room,usrnum,dragvictim,TRN_ALWAYS,
                              TRB_ALL,TELL_NOPROMPT,COL_MOVETEXT);
                    prf("\r");
                    tell_room(newmap,plr->room,usrnum,dragvictim,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,COL_LINEEND);
               }
               /*
               Back to normal colours for the player's own output; a
               dragger is reminded whom he drags.
               */
               prf(ANSI_NORMAL);
               if (movedrag) {
                    prf(ANSI_CLRLINE ANSI_WHITE);
                    prf("You are dragging %s.\r",get_user_name(dragvictim));
               }
               /* a party member set to follow blind does not see the room */
               if (how != 3 || !(plr->settings&PS_BLINDFOLLOW)) {
                    display_room_desc(usrnum,get_user_display_mode(usrnum),0,
                                      revdir[dir],0);
               }
               /* the dragged player sees where he has been dragged */
               if (movedrag) {
                    prf(ANSI_CLRLINE ANSI_WHITE);
                    prf("%s is dragging you around.\r",get_user_name(usrnum));
                    tell_user(dragvictim);
                    display_room_desc(dragvictim,
                                      get_user_display_mode(dragvictim),0,
                                      revdir[dir],0);
                    prf_prompt(dragvictim);
                    tell_user(dragvictim);
               }
          }
          else if (how == 3 && (plr->settings&PS_BLINDFOLLOW)) {
               /*
               Sneaked out unseen behind a leader, following blind: nothing
               to show (the original has an empty branch here, 2:5B51).
               */
          }
          else {
               /* sneaked out unseen: nobody is told, just show the room */
               display_room_desc(usrnum,get_user_display_mode(usrnum),0,
                                 revdir[dir],0);
          }
          /* monsters that follow players come after one who was seen */
          if (!unseen) {
               handle_following_monsters(usrnum,map,room,dir);
          }
finish:
          /*
          After any attempt through a Cast exit: cast spell exitpar2s too,
          and show the room msgs[2] of message exitpar3s.
          */
          switch (rm->exittypes[dir]) {
          case EXIT_CAST:
               /* exitpar2s: a second spell, cast after the attempt */
               if (rm->exitpar2s[dir] != 0) {
                    room_cast_on_user(usrnum,rm->exitpar2s[dir]);
               }
               if (rm->exitpar3s[dir] != 0L) {
                    msg=get_message_data(rm->exitpar3s[dir]);
                    if (msg != NULL && msg->msgs[2][0] != '\0') {
                         prf(ANSI_CLRLINE);
                         prf(msg->msgs[2],spr("%s",plr->firstname));
                         prf("\r");
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
               }
               break;
          }
     }
     else {
          /* no exit that way */
          prf(ANSI_CLRLINE);
          prf("There is no exit in that direction!\r");
          tell_user(usrnum);
     }
     /*
     The drag is over (drag_user sets it again for each move).  A move by
     typed exit words or behind a leader ends with the player's prompt.
     */
     dragvictim=-1;
     if (how == 3 || how == 4) {
          prf_prompt(usrnum);
          tell_user(usrnum);
     }
#ifndef GCWINNT
out:
#endif
     /* the sneak flag only ever lasts for one move */
     movesneak=0;
     return(moved);
}

/*
A second entry point to ljnsame() that simply passes its arguments on.
The command and target finders (LJNFIND, LJNACTS, cmd_look in LJNCMDA)
call it under this name; it behaves exactly like ljnsame().
*/
int EXPORT
h_ljnsame(                         /* same as ljnsame()                    */
char *typed,                       /*   what the player typed              */
char *name)                        /*   name to match it against           */
{
     return(ljnsame(typed,name));
}

/*
Decides whether what a player typed names a thing, by matching it as an
abbreviation (kernel sameto(): typed is the start of the word, case not
counting) against each word of the name in turn.  So "dag", "sil" and
"silver" all match "silver dagger".  The first match ends the search.
Returns nonzero when one of the words matches, 0 when none does or when
either string is missing.  This is the matcher behind every typed name in
the module: the item, spell and player lookups of this file, the find
functions (LJNFIND), the help text (LJNHELP) and the command dispatcher.
*/
int EXPORT
ljnsame(                           /* does typed abbreviate a word of name */
char *typed,                       /*   what the player typed              */
char *name)                        /*   name of the item, monster, player  */
{
     int rc;                       /* result of the latest sameto()        */
     char *cp;                     /* end of the word just tried           */

     cp=name;
     /* nothing to compare: no match */
     if (typed == NULL || name == NULL) {
          return(0);
     }
     /* try the whole name first (this covers its first word) */
     rc=sameto(typed,name);
     /* then step from word to word until one matches or the name ends */
     while (rc == 0 && name != NULL && *name != '\0'
         && cp != NULL && *cp != '\0') {
          /* skip the word just tried ... */
          cp=skpwrd(name);
          if (*cp != '\0') {
               /* ... and the spaces after it, then try the next word */
               name=skpwht(cp);
               if (*name != '\0') {
                    rc=sameto(typed,name);
               }
          }
     }
     return(rc);
}

/*
Puts an active monster into the first free monster slot of a room
(NROOMMONS slots) and marks the room's cache slot as changed so that it
is written back.  The caller may pass the room record it already has, or
NULL to have it looked up from the room and map numbers.  The monster
generator and the monster movement code (LJNMONST) and combat (LJNCOMBT)
call it.  Returns the slot used, or -1 when the room does not exist or
all of its slots are taken.
*/
int EXPORT
add_monster_to_room(               /* put a monster into a room's list     */
struct room *rm,                   /*   the room record, or NULL           */
long room,                         /*   room number (used when rm is NULL) */
long map,                          /*   map number (used when rm is NULL)  */
long monster)                      /*   active monster number to add       */
{
     int i;                        /* room monster slot                    */

     /* look the room up if the caller did not pass it */
     if (rm == NULL) {
          rm=get_room_data(room,map);
     }
#ifdef GCWINNT
     if (rm == NULL) {
          return(-1);
     }
     /* find the first empty slot (monster number 0) */
     for (i=0 ; i < NROOMMONS ; i++) {
          if (rm->monsters[i] == 0L) {
               rm->changed=1;         /* save the room record later   */
               rm->monsters[i]=monster;
               return(i);
#else
     if (rm != NULL) {
          /* find the first empty slot (monster number 0) */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] == 0L) {
                    rm->changed=1;         /* save the room record later   */
                    rm->monsters[i]=monster;
                    return(i);
               }
#endif
          }
     }
     /* no such room, or the room is full */
     return(-1);
}

/*
Takes an active monster out of a room's monster list (when it moves away),
the reverse of add_monster_to_room(), and marks the room's cache slot as
changed.  As there, the caller passes the room record or NULL to have it
looked up.  Called by move_monster (LJNMONST) when a monster walks out of
a room.  Returns the slot the monster was in, or -1 when the room does
not exist or the monster is not in it.
*/
int EXPORT
take_monster_from_room(            /* remove a monster from a room's list  */
struct room *rm,                   /*   the room record, or NULL           */
long room,                         /*   room number (used when rm is NULL) */
long map,                          /*   map number (used when rm is NULL)  */
long monster)                      /*   active monster number to remove    */
{
     int i;                        /* room monster slot                    */

     /* look the room up if the caller did not pass it */
     if (rm == NULL) {
          rm=get_room_data(room,map);
     }
#ifdef GCWINNT
     if (rm == NULL) {
          return(-1);
     }
     /* find the monster's slot and empty it */
     for (i=0 ; i < NROOMMONS ; i++) {
          if (monster == rm->monsters[i]) {
               rm->changed=1;         /* save the room record later   */
               rm->monsters[i]=0L;
               return(i);
#else
     if (rm != NULL) {
          /* find the monster's slot and empty it */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] == monster) {
                    rm->changed=1;         /* save the room record later   */
                    rm->monsters[i]=0L;
                    return(i);
               }
#endif
          }
     }
     /* no such room, or the monster is not there */
     return(-1);
}

/*
Checks whether an active monster is still listed in a room, for example
before combat lets it attack someone there (attack_monster_user,
LJNCOMBT).  Returns the monster's slot in the room, or -1 when the room
does not exist or the monster is not in it.
*/
int EXPORT
confirm_monster_in_room(           /* is this monster in that room?        */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
long monster)                      /*   active monster number              */
{
     struct room *rm;              /* the room                             */
     int i;                        /* room monster slot                    */

     rm=get_room_data(room,map);
#ifdef GCWINNT
     if (rm == NULL) {
          return(-1);
     }
     /* look for the monster in the room's slots */
     for (i=0 ; i < NROOMMONS ; i++) {
          if (monster == rm->monsters[i]) {
               return(i);
#else
     if (rm != NULL) {
          /* look for the monster in the room's slots */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] == monster) {
                    return(i);
               }
#endif
          }
     }
     return(-1);
}

/*
Finds a place on the floor for an item that has to be left somewhere,
for example the belongings of a dead monster (check_kill_monster,
LJNMONST), the contents of a room that is being moved (LJNSUPP) or a
character's items after a suicide (LJNMISC5).

The item is put into the given room if there is space.  If the room is
full, the search moves on through the room's exits (except map-change
and remote-action exits) and tries each neighbouring room in the same
way, which in turn tries its own neighbours.  disposedepth counts how
deep this search has gone; once more than five calls are active, the
search stops going further.  Returns 1 when the item was placed
somewhere, 0 when no room with space was found.
*/
int EXPORT
dispose_of_item_in_room(           /* leave an item in or near a room      */
long room,                         /*   room to start from                 */
long map,                          /*   its map number                     */
long item,                         /*   item number to place               */
int charges)                       /*   uses left on the item              */
{
     struct room *rm;              /* the room being filled                */
     int i;                        /* exit direction                       */
     int tried;                    /* 1 = a neighbouring room was tried    */
#ifndef GCWINNT

#endif
     rm=get_room_data(room,map);
     tried=0;
     /* no such room, or the search has already gone deep enough */
     if (rm == NULL || disposedepth > 5) {
          return(0);
     }
     disposedepth++;
     /*
     Try to put the item into this room as a visible item.  (sic) The
     original tries the same call twice; dispose_of_item_in_trail() below
     passes 1 (hidden) on its second try, so this second call was
     probably meant to try the room's hidden-item slots.
     */
#ifdef GCWINNT
     if (add_item_to_room(room,map,item,0,charges) == -1) {
     if (add_item_to_room(room,map,item,0,charges) == -1) {
          /* the room is full: try the rooms its exits lead to */
          for (i=0 ; i < NDIRS ; i++) {
               /*
               The nested call below may have replaced the room cache slot that
               rm points to, so look the room up again if it is no longer the
               one we started from.
               */
               if (rm->roomnum != room || map != rm->mapnum) {
                    rm=get_room_data(room,map);
               }
               /* skip missing exits, remote-action and map-change exits */
               if (rm->exits[i] != 0L && rm->exittypes[i] != EXIT_REMOTE
                && rm->exittypes[i] != EXIT_MAPCHANGE) {
                    tried=1;
                    if (dispose_of_item_in_room(rm->exits[i],map,item,
                                                charges) == 1) {
                         disposedepth--;
                         return(1);
                    }
#else
     if (add_item_to_room(room,map,item,0,charges) != -1
      || add_item_to_room(room,map,item,0,charges) != -1) {
          goto placed;
     }
     /* the room is full: try the rooms its exits lead to */
     for (i=0 ; i < NDIRS ; i++) {
          /*
          The nested call below may have replaced the room cache slot that
          rm points to, so look the room up again if it is no longer the
          one we started from.
          */
          if (rm->roomnum != room || rm->mapnum != map) {
               rm=get_room_data(room,map);
          }
          /* skip missing exits, remote-action and map-change exits */
          if (rm->exits[i] != 0L && rm->exittypes[i] != EXIT_REMOTE
           && rm->exittypes[i] != EXIT_MAPCHANGE) {
               tried=1;
               if (dispose_of_item_in_room(rm->exits[i],map,item,
                                           charges) == 1) {
                    goto placed;
#endif
               }
          }
#ifdef GCWINNT
          /*
          No space anywhere.  The original tests whether any neighbour was
          tried, but both outcomes end the same way.
          */
          if (tried == 0) {
                         disposedepth--;
                         return(0);
                    }
                    }
                    else {
                         disposedepth--;
                         return(1);
                    }
               }
               else {
                    disposedepth--;
                    return(1);
               }
               disposedepth--;
               return(0);
#else
     }
     /*
     No space anywhere.  The original tests whether any neighbour was
     tried, but both outcomes end the same way.
     */
     if (tried == 0) {
          goto notplaced;
     }
     goto notplaced;
placed:
     disposedepth--;
     return(1);
notplaced:
     disposedepth--;
     return(0);
#endif
}

/*
Leaves an item in one of the rooms a character has recently walked
through (his trail of the last NTRAIL rooms), used when a character's
items have to be put down somewhere (commit_suicide, LJNMISC5).  Each
trail room in turn is tried, first as a visible item and then as a hidden
one.  Returns 1 when the item was placed, 0 when no trail room had space
(or no character was given).
*/
int EXPORT
dispose_of_item_in_trail(          /* leave an item along a player's trail */
long item,                         /*   item number to place               */
int charges,                       /*   uses left on the item              */
struct player *plr)                /*   the character whose trail is used  */
{
     struct room *rm;              /* a room of the trail                  */
     int i;                        /* trail slot                           */

     if (plr == NULL) {
          return(0);
     }
     /* go through the remembered rooms, most recent first (inferred) */
     for (i=0 ; i < NTRAIL ; i++) {
          rm=get_room_data(plr->trailrooms[i],plr->trailmaps[i]);
          if (rm == NULL) {
               continue;
          }
          /* first as a visible item, then hidden */
#ifdef GCWINNT
          if (add_item_to_room(plr->trailrooms[i],plr->trailmaps[i],item,0,
          charges) == -1) {
               if (add_item_to_room(plr->trailrooms[i],plr->trailmaps[i],item,1,
               charges) != -1) {
                    return(1);
               }
          }
          else {
#else
          if (add_item_to_room(plr->trailrooms[i],plr->trailmaps[i],item,0,
                               charges) != -1
           || add_item_to_room(plr->trailrooms[i],plr->trailmaps[i],item,1,
                               charges) != -1) {
#endif
               return(1);
          }
     }
     return(0);
}

/*
Checks whether a character has died and, if so, carries out the death.
The game calls it after anything that can take hit points away: combat,
spells cast by monsters (LJNMONST), poison and other effects of the
background cycles (LJNBKGND), and when a player hangs up while fighting
(ljngame_huprou, LJNGAME).

A character is dead when his hit points have fallen to deathhp or below
(a configuration option; between that and 0 he is only unconscious).  In
a colliseum room, while arenasafe is set, any hit points of 0 or less
count as a death.  A death then goes like this:

  * the player and the room are told, his followers stop following him,
    he lets go of anyone he was dragging, and his spells end;
  * in a safe colliseum he is simply restored and put into the
    reincarnation room, and keeps everything;
  * otherwise his coins are left in the room, his inventory and keys are
    dropped (in the room, along his trail, or in room 164 of map 1; an
    item that fits nowhere, or that is destroyed on death, "returns to its
    rightful place"), and his worn items and weapon are taken off.  Loyal
    and major-cursed items stay with him unless this was his last life;
  * he loses a life.  With lives left he wakes up in the reincarnation
    room (the room's own death room if it has one, else the evil or the
    normal reincarnation room) with full hit points and mana;
  * with no lives left the character is deleted for good: his gang and
    bank books are removed, and the player is sent back to the main menu.

Returns 1 when the character died (whatever happened next), 0 when he is
still alive or could not be found.
*/
int EXPORT
check_kill_user(                   /* handle a character's death, if dead  */
struct player *plr,                /*   the character, or NULL to look up  */
int unum)                          /*   his user number                    */
{
     struct room *rm;              /* the room he dies in                  */
     struct item *itm;             /* an item he carries                   */
     struct spell *spl;            /* a spell working on him               */
     int i;                        /* loop counter                         */
     long deathroom;               /* room he wakes up in                  */
     long deathmap;                /* map he wakes up on                   */
#ifdef GCWINNT
     SHORT spellval;
     SHORT deathtext;                /* death text block of an item          */
#else
     int spellval;                 /* strength of the spell being ended    */
     int deathtext;                /* death text block of an item          */
#endif

     deathtext=0;
     /* find the character if the caller did not pass him */
     if (plr == NULL) {
          plr=get_player(unum);
     }
#ifdef GCWINNT
     if (plr == NULL || plr->hp > 0) {
#else
     if (plr == NULL) {
#endif
          return(0);
     }
#ifdef GCWINNT
     deathmap=1L;
     if (plr->evil >= EVIL_OUTLAW) {
          deathroom=evilreincroom;
#else
     /* still has hit points: nothing to do */
     if (plr->hp > 0) {
          return(0);
#endif
     }
#ifdef GCWINNT
     else {
          deathroom=reincroom;
     }
#else
     /*
     Where he will wake up: map 1, and the evil reincarnation room for an
     evil character (40 evil points or more), else the normal one.  A
     death room set on the room he dies in overrides this further down.
     */
     deathmap=1L;
     deathroom=plr->evil >= EVIL_OUTLAW ? evilreincroom : reincroom;
#endif
     /* all his followers (-1 = every one) stop following him */
     stop_following(unum,-1);
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return(0);
     }
     clear_search_flags(plr,rm);
     /*
     Hit points above deathhp mean unconscious, not dead: he only lets go
     of anyone he was dragging.  In a safe colliseum there is no
     unconscious state; 0 hit points or less always ends the fight.
     */
     if ((rm->type != ROOM_COLLISEUM || !arenasafe)
      && plr->hp > deathhp) {
          plr->dragging=-1;
          return(0);
     }
     /* tell the player, and log the death if the sysop wants that */
     prf(ANSI_CLRLINE ANSI_LTREDBLK);
     prf("You have been killed!\r");
     if (logdeaths == 1) {
#ifdef GCWINNT
          MMLog("User %s has been killed.\r\n",plr->firstname);
#else
          mmlog("User %s has been killed.\r\n",plr->firstname);
#endif
     }
     tell_user(unum);
     /*
     Untie him from the rest of the game as if he had left: autocombat
     against him ends, his dragging, followers, gang invitations, angels
     and pending commands are cleared (2:F95F).
     */
     cleanup_when_user_leaves(unum);
     /* clear the state a living character may have had */
     plr->status&=~ST_DRAGGING;
     plr->dragging=-1;                 /* not dragging anyone              */
     plr->readied=-1;                  /* nothing readied                  */
     plr->light=0;                     /* his light source goes out        */
     plr->lighttime=0;
     plr->movedir=-1;                  /* no move pending                  */
     plr->delay=0;                     /* no command delay                 */
     /* tell the others in the room */
     prf(ANSI_LTREDBLK);
     prf("\r%s is dead.\r",plr->firstname);
     tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
               TELL_NOCOLOR);
     /* end every spell that is still working on him */
     for (i=0 ; i < NSPELLCAST ; i++) {
          if (plr->spells[i] != 0) {
               spellval=plr->spellvals[i];
               spl=get_spell_data(plr->spells[i]);
               plr->spells[i]=0;
               plr->spellvals[i]=0;
               plr->spellrnds[i]=0;
               /* undo the spell's effects (and show its end message) */
               if (spl != NULL) {
#ifdef GCWINNT
                    perform_spell_termination_player_upkeep(unum,plr,spl,spellval,0);
#else
                    perform_spell_termination_player(unum,plr,spl,spellval,0);
#endif
               }
          }
     }
     plr->poison=0;                    /* death cures poison               */
     /* a room with its own death room sends the dead there instead */
     if (rm->deathroom != 0L) {
          deathroom=rm->deathroom;
          deathmap=rm->mapnum;
     }
     /*
     A safe colliseum: the fight was only a game.  He gets back the hit
     points kept in arenahp (probably those he had when he entered,
     inferred) and full mana, keeps all his belongings and lives, and
     wakes up in the reincarnation room.
     */
     if (arenasafe && rm->type == ROOM_COLLISEUM) {
          plr->hp=plr->arenahp;
          plr->mana=plr->maxmana;
          plr->map=deathmap;
          plr->room=deathroom;
          /* mode 2: recompute, but keep the mana set above (2:7828) */
          calculate_secondary_stats(unum,2);
          prf(ANSI_NORMAL);
          prf("But, because you were in a colliseum, you have been saved.\r");
          prf("You have %d lives left.\r",plr->lives);
          tell_user(unum);
          /* tell the people in the room he wakes up in */
          prf("\r%s appeared on the floor in the middle of the room.\r",
              plr->firstname);
          tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
          echonu(unum);
          return(1);
     }
     /* a real death: all his coins are left lying in the room */
     rm->changed=1;                    /* save the room record later       */
     rm->runic+=plr->runic;
     rm->platinum+=plr->platinum;
     rm->gold+=plr->gold;
     rm->silver+=plr->silver;
     rm->copper+=plr->copper;
     plr->runic=plr->platinum=plr->silver=plr->gold=plr->copper=0L;
     /* drop everything in his inventory */
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] != 0L) {
               itm=get_item_data(plr->items[i]);
               if (itm != NULL) {
                    /*
                    Remember the item's "death text block" ability, run
                    below once he has woken up.  (sic) Every item read
                    here overwrites the value, also with 0, so only the
                    last item handled counts.
                    */
                    deathtext=get_item_ability_value(ABL_DEATHTEXT,0L,itm);
                    /*
                    Loyal items and items with a major curse stay with
                    him, unless this was his last life.
                    */
                    if (plr->lives != 1
                     && (item_has_ability(ABL_LOYALITEM,0L,itm)
                      || item_has_ability(ABL_MAJORCURSE,0L,itm))) {
                         continue;
                    }
                    /*
                    For a limited item, delete the record (in the limited
                    items file) that says he owns a copy.
                    */
                    remove_logical_from_user(itm,plr->userid);
                    if (!itm->destroy) {
                         /*
                         Put it down in the room where he died, else in
                         a room of his trail, else in room 164 of map 1.
                         */
                         if (dispose_of_item_in_room(plr->room,plr->map,
                                   plr->items[i],plr->itemuses[i]) == 0
                          && dispose_of_item_in_trail(plr->items[i],
                                   plr->itemuses[i],plr) == 0
                          && dispose_of_item_in_room(164L,1L,plr->items[i],
                                   plr->itemuses[i]) == 0) {
                              /* no room anywhere: the item is lost */
                              prf("Your %s has returned to its rightful "
                                  "place.\r",itm->name);
                              tell_user(unum);
                              /* developer mode: report the lost item */
                              if (devmode) {
                                   internal_error(spr("Failed to drop %s%s "
                                        "in %d/%d",itm->limit == 0 ? ""
                                        : "limited ",itm->name,
                                        (int)plr->room,(int)plr->map),-1);
                              }
                         }
                    }
                    else {
#ifdef GCWINNT
                         prf("Your %s has returned to its rightful "
                         "place.\r",itm->name);
#else
                         /* items destroyed on death simply vanish */
                         prf("Your %s has returned to its rightful "
                             "place.\r",itm->name);
#endif
                         tell_user(unum);
                    }
#ifdef GCWINNT
                    plr->items[i]=0L;
                    plr->itemuses[i]=-1;
#endif
               }
               else {
#ifdef GCWINNT
                    internal_error(spr("Kil:Item %d not found",
                                   plr->items[i]),unum);
                    plr->items[i]=0L;
                    plr->itemuses[i]=-1;
#else
                    /* the slot names an item that does not exist */
                    internal_error(spr("Kil:Item %d not found",
                                       plr->items[i]),unum);
#endif
               }
#ifndef GCWINNT
               /* the inventory slot is now empty */
               plr->items[i]=0L;
               plr->itemuses[i]=-1;
#endif
          }
     }
     /* the same for his keys */
     for (i=0 ; i < NKEYS ; i++) {
          if (plr->keys[i] != 0L) {
               itm=get_item_data(plr->keys[i]);
               if (itm != NULL) {
                    /* a limited key is no longer recorded as his */
                    remove_logical_from_user(itm,plr->userid);
                    if (!itm->destroy) {
                         if (dispose_of_item_in_room(plr->room,plr->map,
                                   plr->keys[i],plr->keyuses[i]) == 0
                          && dispose_of_item_in_trail(plr->keys[i],
                                   plr->keyuses[i],plr) == 0) {
                              /* no room anywhere: the key is lost */
                              prf("Your %s has returned to its rightful "
                                  "place.\r",itm->name);
                              tell_user(unum);
                              /* developer mode: report the lost key */
                              if (devmode) {
                                   internal_error(spr("Failed to drop %s%s "
                                        "in %d/%d",itm->limit == 0 ? ""
                                        : "limited ",itm->name,
                                        (int)plr->room,(int)plr->map),-1);
                              }
                         }
                    }
                    else {
                         /* keys destroyed on death simply vanish */
                         prf("Your %s has returned to its rightful "
                             "place.\r",itm->name);
                         tell_user(unum);
                    }
               }
               else {
                    /* the slot names an item that does not exist */
                    internal_error(spr("Kil:Key %d not found",
                                       plr->keys[i]),unum);
               }
               /* the key slot is now empty (-2 marks an empty key slot) */
               plr->keys[i]=0L;
               plr->keyuses[i]=-2;
          }
     }
     /* take off everything he wore and take back its abilities */
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] != 0L) {
               itm=get_item_data(plr->worn[i]);
               unequip_apply_item_abilities(unum,plr,itm);
          }
          plr->worn[i]=0L;
          plr->wornuses[i]=-1;
     }
     /* and the weapon he wielded */
     if (plr->weapon != 0L) {
          itm=get_item_data(plr->weapon);
          unequip_apply_item_abilities(unum,plr,itm);
     }
#ifdef GCWINNT
     plr->weapon=plr->spareweapon=0L;
#else
     plr->weapon=plr->unk_0x61b=0L;
#endif
     /* the death costs a life */
     plr->lives--;
     if (plr->lives > 0) {
          /*
          Lives left: he wakes up in the reincarnation room with nothing
          to carry, full hit points and full mana.
          */
          plr->wgt=0;
          update_weight_carried(plr,unum);
          plr->hp=plr->maxhp;
          plr->mana=plr->maxmana;
          plr->map=deathmap;
          plr->room=deathroom;
          /* mode 2: recompute, but keep the mana set above (2:7828) */
          calculate_secondary_stats(unum,2);
          prf(ANSI_NORMAL);
          prf("But, due to a miracle, you have been saved.\r");
          prf("You have %d lives left.\r",plr->lives);
          echonu(unum);
          prf_prompt(unum);
          tell_user(unum);
          /* tell the people in the room he wakes up in */
          prf("\r%s appeared on the floor in the middle of the room.\r",
              plr->firstname);
          tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
          save_player(unum);
          /* run the death text block of his items, if one had any */
          if (deathtext != 0) {
#ifdef GCWINNT
               perform_text_block_as_special_command(unum,(long)deathtext);
#else
               perform_text_block_as_special_co(unum,(long)deathtext);
#endif
          }
#ifndef GCWINNT
          return(1);
#endif
     }
#ifdef GCWINNT
     else {
          save_evil_points(unum);
          plr->deathdate=today();
          save_permanent_info(unum,(plr->settings&PS_KEEPEXP) ? (keepexp ? 1 : 0)
                              : 0);
          if (plr->gang[0] != '\0') {
               remove_from_gang(unum,plr->gang);
          }
          remove_users_bankbooks(unum);
          delete_player(unum);
          clear_player(unum);
          end_screen_mode(unum);
          prf(ANSI_LTREDBLK);
          prf("\rYou have no lives remaining!\r");
          prf(ANSI_NORMAL);
          prf_menu(unum);
          prf(ANSI_NORMAL);
          tell_user(unum);
          usroff(unum)->substt=SUBST_MAIN_MENU;
          rstmbk();
#else
     /*
     No lives left: the character is gone for good.  What survives a
     permanent death (the permanent info) is saved first; with the
     player's "keep experience" setting and the sysop's keepexp option
     both on, some of his experience is kept as well.
     */
     save_evil_points(unum);
     plr->deathdate=today();
     save_permanent_info(unum,(plr->settings&PS_KEEPEXP) ? (keepexp ? 1 : 0)
                         : 0);
     /* leave his gang, close his bank books, delete the character */
     if (plr->gang[0] != '\0') {
          remove_from_gang(unum,plr->gang);
#endif
     }
#ifndef GCWINNT
     remove_users_bankbooks(unum);
     delete_player(unum);
     clear_player(unum);
     end_screen_mode(unum);
     /* tell him, and put him back at the MajorMUD main menu */
     prf(ANSI_LTREDBLK);
     prf("\rYou have no lives remaining!\r");
     prf(ANSI_NORMAL);
     prf_menu(unum);
     prf(ANSI_NORMAL);
     tell_user(unum);
     user[unum].substt=SUBST_MAIN_MENU;
     rstmbk();
#endif
     return(1);
}

/*
Sets up the stats of a character: called from ljngame_sttrou (LJNGAME)
when a new character's race and class have been chosen, and from
load_player() (2:1257) when a record's stats are reset for retraining.
Despite the name nothing is random here: every stat starts at
the race's minimum, and the player raises them by spending the character
points (cp) the race gives him (inferred from the field names; the
training code is elsewhere).

It copies the race minimums into the current and the base stats, gives
the race's starting character points, sets randomhp of a level 0 or 1
character to his class's "hit points per level" value, takes the sex
from the BBS account, recomputes the secondary stats and sets the class
title for the character's level.
*/
void EXPORT
roll_stats(                        /* starting stats for a new character   */
int unum)                          /*   user number of the new character   */
{
     struct player *plr;           /* the new character                    */
     struct race *rac;             /* his race                             */
     struct class *cls;            /* his class                            */

     plr=get_player(unum);
     if (plr == NULL) {
          return;
     }
     rac=get_race_data(plr->race);
     if (rac == NULL) {
          return;
     }
     /* every stat starts at the race's minimum ... */
     plr->intel=rac->minint;
     plr->wil=rac->minwil;
     plr->str=rac->minstr;
     plr->hea=rac->minhea;
     plr->agi=rac->minagi;
     plr->cha=rac->mincha;
     /* ... and so do the base stats the training code raises */
     plr->basint=plr->intel;
     plr->baswil=plr->wil;
     plr->basstr=plr->str;
     plr->bashea=plr->hea;
     plr->basagi=plr->agi;
     plr->bascha=plr->cha;
     /* the race's starting character points, to spend on stats */
     plr->cp=rac->basecp;
     plr->totalcp=rac->basecp;
     /* below level 2: randomhp starts at the class's HP per level */
     if (plr->level < 2) {
          cls=get_class_data(plr->class);
          if (cls != NULL) {
               plr->randomhp=cls->hplevel;
          }
     }
     /* the character's sex is the one in the BBS account */
     plr->sex=uacoff(unum)->sex;
     /*
     Work out the secondary stats from the new stats.  Mode 0 also fills
     his mana up to the new maximum (2:7828).
     */
     calculate_secondary_stats(unum,0);
     /* the title that goes with his class, level and sex */
     sprintf(plr->title,"%s",get_class_title(plr->class,plr->level,plr->sex));
}

/*
Works out a character's secondary (derived) statistics from his current
stats, level, class, race and abilities: carrying capacity, perception,
stealth, thievery, traps and disarming, picklocks, tracking, maximum mana
(or kai), spellcasting, magic resistance, maximum hit points and martial
arts.  It is called whenever something that feeds these numbers changes:
spells cast on or ending for the character, readying a weapon, picking
up or dropping items, room spells, the sysop command, and entering the
realm (ljndun, LJNGAME).

The stats are recomputed from scratch each time.  update_dynamic_stats()
(LJNABIL) first brings the ability-driven stats up to date, and each
skill then adds the totals of its abilities over everything the
character has (get_user_ability_value).  A skill the character has no
ability for at all is set to 0.  A skill never drops below 0.

The mode bits say what happens to the character's current values:
  bit 0 (1)  keep the current maximum hit points (not recomputed), and
             raise the maximum mana and magic resistance to the current
             values if those are higher (the sysop command, 23:61F9);
  bit 1 (2)  recompute, but leave the current mana and hit points alone
             (most callers);
  neither    recompute and fill mana and hit points up to the new
             maximums (ljndun passes 0 for a character without any
             experience yet, a new one, and 2 otherwise, 3:3A1C).

Some formulas mix signed and unsigned arithmetic: the stats are unsigned
fields, but the original divided several of them as signed numbers.  The
(int) casts below reproduce exactly that.
*/
void EXPORT
calculate_secondary_stats(         /* work out a character's derived stats */
int unum,                          /*   user number of the character       */
int mode)                          /*   1 keep max HP, 2 keep HP and mana  */
{
     struct player *plr;           /* the character                        */
     struct class *cls;            /* his class                            */
     struct race *rac;             /* his race                             */
     int extra;                    /* second ability total of a call       */
     char clsstealth,racestealth;  /* has Class / Race Stealth             */
     int lvl;                      /* level figure of the skill formulas   */
     int castbase;                 /* spellcasting base from the stats     */

     /* the character, his class and his race; give up if any is missing */
     plr=get_player(unum);
     if (plr == NULL) {
          return;
     }
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
     rac=get_race_data(plr->race);
     if (rac == NULL) {
          return;
     }
     /* bring the ability-driven stats (current stats included) up to date */
     update_dynamic_stats(plr);

     /*
     Carrying capacity: 48 per point of strength, and 36 more for each
     point above 100.
     */
     plr->maxwgt=plr->str*48;
     if (plr->str > 100) {
          plr->maxwgt+=(int)(plr->str-100)*36;
     }

     /*
     Perception: (5 x intellect + 2 x willpower + charm) / 8, plus the
     character's "Perception" abilities.  The same call also totals his
     "Stealth" abilities into extra, used for the stealth skill below.
     */
     plr->perception=(plr->intel*5+plr->wil*2+plr->cha)/8;
     plr->perception+=get_user_ability_value(ABL_PERCEPTION,-1,plr,ABL_STEALTH,
                                             &extra);

     /*
     Stealth comes from "Class Stealth" (103) or "Race Stealth" (102).
     Without either the character cannot sneak at all.
     */
     clsstealth=user_has_ability(ABL_CLASSSTEALTH,-1,plr);
     racestealth=user_has_ability(ABL_RACESTEALTH,-1,plr);
     if (clsstealth || racestealth) {
          int tmp;

          /*
          The level part: 2 per level up to level 15, then 1 per level
          (30 plus (level-15)*2/2).  lvl holds the multiplier 2 here.
          */
          lvl=2;
          if (plr->level > 15) {
               tmp=lvl*15;
               tmp=(plr->level-15)*lvl/2+tmp;
          }
          else {
               tmp=plr->level*lvl;
          }
          plr->stealth=plr->agi/4+tmp+plr->cha/6+plr->intel/8+20;
          /*
          Remember where the stealth comes from in player.flags: race
          stealth alone costs 15 points, class stealth alone nothing, and
          having both is worth 10 points more.
          */
          if (racestealth && !clsstealth) {
               plr->flags|=PF_RACESTEALTH;
               plr->flags&=~PF_CLASSSTEALTH;
               plr->stealth-=15;
          }
          else if (clsstealth && !racestealth) {
               plr->flags|=PF_CLASSSTEALTH;
               plr->flags&=~PF_RACESTEALTH;
          }
          else {
               plr->flags|=(PF_CLASSSTEALTH|PF_RACESTEALTH);
               plr->stealth+=10;
          }
          /* add the "Stealth" abilities totalled above */
          plr->stealth+=extra;
          if (plr->stealth < 0) {
               plr->stealth=0;
          }
     }
     else {
          /* no stealth ability: no stealth, and neither flag */
          plr->stealth=0;
          plr->flags&=~(PF_CLASSSTEALTH|PF_RACESTEALTH);
     }

     /*
     Thievery, for characters with the "Thievery" ability.  The level
     part of this and the next three skills counts each level up to 15
     fully and each level after that half.  The sum is done in long
     arithmetic, as in the original.
     */
     if (user_has_ability(ABL_THIEVERY,-1,plr)) {
          if (plr->level > 15) {
               lvl=(plr->level-15)/2+15;
          }
          else {
               lvl=plr->level;
          }
          plr->thievery=((long)plr->agi+plr->intel+plr->cha+lvl*24L)/6;
          plr->thievery+=get_user_ability_value(ABL_THIEVERY,-1,plr,0,NULL);
          if (plr->thievery < 0) {
               plr->thievery=0;
          }
     }
     else {
          plr->thievery=0;
     }

     /*
     Finding and disarming traps, for characters with "Find Traps".  Both
     start from the same base; "Find Traps" and "Find traps value" add to
     the first, "Disarm Traps" (totalled into extra) to the second.
     */
     if (user_has_ability(ABL_FINDTRAPS,-1,plr)) {
          if (plr->level > 15) {
               lvl=(plr->level-15)/2+15;
          }
          else {
               lvl=plr->level;
          }
          plr->traps=(plr->intel+plr->agi+plr->cha*2+lvl*28)/7;
          plr->disarm=plr->traps;
          plr->traps+=get_user_ability_value(ABL_FINDTRAPS,-1,plr,
                                             ABL_DISARMTRAPS,&extra);
          plr->traps+=get_user_ability_value(ABL_FINDTRAPSVAL,-1,plr,0,NULL);
          if (plr->traps < 0) {
               plr->traps=0;
          }
          plr->disarm+=extra;
          if (plr->disarm < 0) {
               plr->disarm=0;
          }
     }
     else {
          plr->traps=0;
          plr->disarm=0;
     }

     /*
     Picking locks, for characters with "Picklocks"; "Picklocks value"
     (totalled into extra) adds to it as well.
     */
     if (user_has_ability(ABL_PICKLOCKS,-1,plr)) {
          if (plr->level > 15) {
               lvl=(plr->level-15)/2+15;
          }
          else {
               lvl=plr->level;
          }
          plr->picklocks=(plr->agi+plr->intel+lvl*10)*2/7;
          plr->picklocks+=get_user_ability_value(ABL_PICKLOCKS,-1,plr,
                                                 ABL_PICKLOCKSVAL,&extra);
          plr->picklocks+=extra;
          if (plr->picklocks < 0) {
               plr->picklocks=0;
          }
     }
     else {
          plr->picklocks=0;
     }

     /* tracking, for characters with "Tracking" (long arithmetic again) */
     if (user_has_ability(ABL_TRACKING,-1,plr)) {
          if (plr->level > 15) {
               lvl=(plr->level-15)/2+15;
          }
          else {
               lvl=plr->level;
          }
          plr->tracking=((long)(plr->intel*2)+plr->wil+plr->cha+lvl*40L)/8;
          plr->tracking+=get_user_ability_value(ABL_TRACKING,-1,plr,0,NULL);
          if (plr->tracking < 0) {
               plr->tracking=0;
          }
     }
     else {
          plr->tracking=0;
     }

     /*
     Maximum mana and the base of the spellcasting skill depend on the
     class's magery type.  The four spellcaster types get "Mana"
     abilities + 2 x (magery level x level + 3) + the mana bonus, and a
     spellcasting base from the stats their magic draws on.  Kai users
     get level-1 kai and a base of 500; classes without magic get no
     mana and a base of -150.
     */
     switch (cls->magery) {
     default:
     case MAGERY_NONE:
          plr->maxmana=0;
          plr->spellcast=0;
          castbase=-150;
          break;
     case MAGERY_MAGE:
          plr->maxmana=get_user_ability_value(ABL_MANA,-1,plr,0,NULL)
                      +(cls->magelvl*plr->level+3)*2+(int)plr->manabonus;
          castbase=(plr->intel*3+plr->wil)/6;     /* intellect counts most */
          break;
     case MAGERY_PRIEST:
          plr->maxmana=get_user_ability_value(ABL_MANA,-1,plr,0,NULL)
                      +(cls->magelvl*plr->level+3)*2+(int)plr->manabonus;
          castbase=(plr->wil*3+plr->intel)/6;     /* willpower counts most */
          break;
     case MAGERY_DRUID:
          plr->maxmana=get_user_ability_value(ABL_MANA,-1,plr,0,NULL)
                      +(cls->magelvl*plr->level+3)*2+(int)plr->manabonus;
          castbase=(plr->intel+plr->wil)/3;                /* both equally */
          break;
     case MAGERY_BARD:
          plr->maxmana=get_user_ability_value(ABL_MANA,-1,plr,0,NULL)
                      +(cls->magelvl*plr->level+3)*2+(int)plr->manabonus;
          castbase=(plr->cha*3+plr->wil)/6;           /* charm counts most */
          break;
     case MAGERY_KAI:
          plr->maxmana=plr->level-1;
          castbase=500;
          break;
     }
     /* (maxmana is unsigned; the original tested it as a signed number) */
     if ((int)plr->maxmana < 0) {
          plr->maxmana=0;
     }
     /*
     Spellcasting: 2 per level + the base + 5 per magery level, plus the
     "Spellcasting" abilities.  (For classes without magic this overwrites
     the 0 set above.)  The same call totals "Magic Resistance" into extra.
     */
     plr->spellcast=plr->level*2+castbase+cls->magelvl*5;
     plr->spellcast+=get_user_ability_value(ABL_SPELLCASTING,-1,plr,
                                            ABL_MAGICRESIST,&extra);
     /* magic resistance: (intellect + 3 x willpower) / 4 + abilities */
     plr->maxmr=(plr->intel+plr->wil*3)/4;
     plr->maxmr+=extra;
     plr->mr=plr->maxmr;

     /*
     Maximum hit points, unless mode bit 0 says keep them: half the base
     health, the class's and the race's hit points per level, a share of
     the base health above 50 per level, the hit points rolled when
     training, "Alter HP" abilities and the character's fixed bonus.
     */
     if (!(mode&1)) {
          int tmp;

          plr->maxhp=(int)plr->bashea/2;
          plr->maxhp+=(int)plr->level*cls->basehp;
          plr->maxhp+=(int)plr->level*rac->hpbonus;
          tmp=((int)plr->bashea-50)*(int)plr->level/16;
          plr->maxhp+=tmp;
          plr->maxhp+=plr->randomhp;
          plr->maxhp+=get_user_ability_value(ABL_ALTERHP,-1,plr,0,NULL);
          plr->maxhp+=(int)plr->hpbonus;
     }
     if (mode&1) {
          /* keeping current values: let the maximums cover them */
          if (plr->mana > plr->maxmana) {
               plr->maxmana=plr->mana;
          }
          if (plr->mr > plr->maxmr) {
               plr->maxmr=plr->mr;
          }
     }
     else if (!(mode&2)) {
          /* a full recalculation fills mana and hit points */
          plr->mana=plr->maxmana;
          plr->hp=plr->maxhp;
     }

     /*
     Martial arts.  Its base (player.mabase) comes from level, intellect,
     agility and charm and is kept between 1 and 75.  The skill adds the
     "Alter Critical Hit Chance" total (player.critbonus), ability 34
     (named "Dodge" in the ability table), charm, agility and level.  A
     character with "Jumpkick" gets the skill plus his level, doubled.
     */
#ifdef GCWINNT
     {
          int base;
          base=plr->level/10+((int)plr->intel-50)/10+((int)plr->agi-50)/20
          +((int)plr->cha-50)/30;
          
          if (base > 75) {
               base=75;
          }
          else if (base < 1) {
               base=1;
          }
          plr->mabase=base;
#else
     lvl=plr->level/10+((int)plr->intel-50)/10+((int)plr->agi-50)/20
        +((int)plr->cha-50)/30;
     if (lvl > 75) {
          lvl=75;
#endif
     }
#ifndef GCWINNT
     else if (lvl < 1) {
          lvl=1;
     }
     plr->mabase=lvl;
#endif
     plr->martial=plr->mabase+plr->critbonus
                 +get_user_ability_value(ABL_DODGE,-1,plr,0,NULL)
                 +plr->cha/10+plr->agi/5+plr->level/5;
     if (user_has_ability(ABL_JUMPKICK,-1,plr)) {
          plr->martial=(plr->martial+plr->level)*2;
     }
}

/*
Looks an item up by name in the whole item database (all item numbers
from 1 to the last one); used by the sysop command (cmd_sysop, LJNCMDB)
to name items.  A name matches when what was typed is an abbreviation of
the item's name (ljnsame).  When a shop is given, only items that shop
sells count.

An exact match among the first two candidates, or later, is returned at
once.  When several items match and none exactly, their names are
collected in a "please be more specific" list (add_multiple_option) that
is sent to the player, and NULL is returned.  *count receives the number
of matches when the whole database has been searched; when an exact
match ends the search early, *count is not touched.  Returns NULL at
once when name or count is missing.
*/
struct item * EXPORT
get_item_from_name(                /* find an item in the database by name */
char *name,                        /*   what was typed                     */
struct shop *shop,                 /*   only items it sells, or NULL       */
int *count)                        /*   receives the number of matches     */
{
     struct item *itm;             /* item being checked                   */
     unsigned long i;              /* item number being checked            */
     unsigned long last;           /* highest item number                  */
     unsigned long firstno;        /* first candidate's number             */
     int cnt;                      /* matches so far                       */
#ifndef GCWINNT

#endif
     firstno=0L;
     cnt=0;
#ifdef GCWINNT
     if (name == NULL || count == NULL) {
                    return(NULL);
#else
     if (name == NULL) {
          return(NULL);
     }
     if (count == NULL) {
          return(NULL);
     }
     /* go through every item number in the database */
     last=get_last_item_number();
     for (i=1L ; i <= last ; i++) {
          itm=get_item_data(i);
          if (itm == NULL) {
               continue;
          }
          /* the typed text must be an abbreviation of the item's name */
          if (!ljnsame(name,itm->name)) {
               continue;
          }
          /* and the shop, when one is given, must sell it */
          if (shop != NULL && !shop_sells_item(shop,itm)) {
               continue;
          }
          cnt++;
          if (firstno == 0L) {
               /* first candidate: take it if exact, else remember it */
               if (sameas(itm->name,name)) {
                    return(itm);
#endif
               }
#ifdef GCWINNT
               {
          /* go through every item number in the database */
          last=get_last_item_number();
          for (i=1L ; i <= last ; i++) {
               itm=get_item_data(i);
               if (itm == NULL) {
                    continue;
               }
               /* the typed text must be an abbreviation of the item's name */
               if (!ljnsame(name,itm->name)) {
                    continue;
               }
               /* and the shop, when one is given, must sell it */
               if (shop != NULL && !shop_sells_item(shop,itm)) {
                    continue;
               }
               cnt++;
               if (firstno == 0L) {
                    /* first candidate: take it if exact, else remember it */
#else
               firstno=i;
          }
          else {
               if (cnt == 2) {
                    /*
                    Second candidate: take it if exact.  Otherwise start
                    the list with this item, then the first candidate
                    (added below).
                    */
#endif
                    if (sameas(itm->name,name)) {
                         return(itm);
                    }
#ifdef GCWINNT
                    firstno=i;
#else
                    add_multiple_option(itm->name);
                    itm=get_item_data(firstno);
#endif
               }
#ifdef GCWINNT
               else {
                    if (cnt == 2) {
                         /*
                         Second candidate: take it if exact.  Otherwise start
                         the list with this item, then the first candidate
                         (added below).
                         */
                         if (sameas(itm->name,name)) {
                              return(itm);
                         }
                         add_multiple_option(itm->name);
                         itm=get_item_data(firstno);
                         add_multiple_option(itm->name);
                    }
                    else if (sameas(itm->name,name)) {
                         /* a later exact match: drop the list, take this one */
                         clrprf();
                         return(itm);
                    }
                    else {
                         add_multiple_option(itm->name);
                    }
#else
               else if (sameas(itm->name,name)) {
                    /* a later exact match: drop the list, take this one */
                    clrprf();
                    return(itm);
#endif
               }
#ifndef GCWINNT
               add_multiple_option(itm->name);
#endif
          }
#ifdef GCWINNT
          *count=cnt;
          /* exactly one candidate: that is the item */
          if (cnt == 1) {
               itm=get_item_data(firstno);
               return(itm);
          }
          /* none or several: send what is in the output buffer (the list) */
          tell_user(usrnum);
#endif
     }
#ifndef GCWINNT
     *count=cnt;
     /* exactly one candidate: that is the item */
     if (cnt == 1) {
          itm=get_item_data(firstno);
          return(itm);
     }
     /* none or several: send what is in the output buffer (the list) */
     tell_user(usrnum);
#endif
     return(NULL);
}

/*
Looks an item up by name among the goods of one shop (its NSHOPITEMS
item slots), for the shop commands: the item display in a shop
(display_item_in_shop, LJNDISP) and UNSTOCK (cmd_unstock, LJNCMDA).
Works exactly like get_item_from_name() above: an abbreviation matches,
an exact match is returned at once, one candidate is returned, several
give a "please be more specific" list and NULL.  *count receives the
number of matches when all slots were searched.  Returns NULL at once
when an argument is missing.
*/
struct item * EXPORT
get_shop_item_from_name(           /* find an item a shop sells by name    */
char *name,                        /*   what was typed                     */
struct shop *shop,                 /*   the shop                           */
int *count)                        /*   receives the number of matches     */
{
     struct item *itm;             /* item being checked                   */
     int i;                        /* shop slot                            */
     long firstno;                 /* first candidate's number             */
     int cnt;                      /* matches so far                       */
#ifndef GCWINNT

#endif
     firstno=0L;
     cnt=0;
#ifdef GCWINNT
     if (name == NULL || shop == NULL || count == NULL) {
#else
     if (name == NULL) {
#endif
          return(NULL);
     }
#ifdef GCWINNT
     {
          /* go through the shop's item slots; empty slots hold 0 */
          for (i=0 ; i < NSHOPITEMS ; i++) {
               if (shop->items[i] == 0L) {
                    continue;
#else
     if (shop == NULL) {
          return(NULL);
     }
     if (count == NULL) {
          return(NULL);
     }
     /* go through the shop's item slots; empty slots hold 0 */
     for (i=0 ; i < NSHOPITEMS ; i++) {
          if (shop->items[i] == 0L) {
               continue;
          }
          itm=get_item_data(shop->items[i]);
          if (itm == NULL) {
               continue;
          }
          /* the typed text must be an abbreviation of the item's name */
          if (!ljnsame(name,itm->name)) {
               continue;
          }
          cnt++;
          if (firstno == 0L) {
               /* first candidate: take it if exact, else remember it */
               if (sameas(itm->name,name)) {
                    return(itm);
#endif
               }
#ifdef GCWINNT
               itm=get_item_data(shop->items[i]);
               if (itm == NULL) {
                    continue;
               }
               /* the typed text must be an abbreviation of the item's name */
               if (!ljnsame(name,itm->name)) {
                    continue;
               }
               cnt++;
               if (firstno == 0L) {
                    /* first candidate: take it if exact, else remember it */
#else
               firstno=shop->items[i];
          }
          else {
               if (cnt == 2) {
                    /*
                    Second candidate: take it if exact.  Otherwise start
                    the list with this item, then the first candidate
                    (added below).
                    */
#endif
                    if (sameas(itm->name,name)) {
                         return(itm);
                    }
#ifdef GCWINNT
                    firstno=shop->items[i];
#else
                    add_multiple_option(itm->name);
                    itm=get_item_data(firstno);
#endif
               }
#ifdef GCWINNT
               else {
                    if (cnt == 2) {
                         /*
                         Second candidate: take it if exact.  Otherwise start
                         the list with this item, then the first candidate
                         (added below).
                         */
                         if (sameas(itm->name,name)) {
                              return(itm);
                         }
                         add_multiple_option(itm->name);
                         itm=get_item_data(firstno);
                         add_multiple_option(itm->name);
                    }
                    else if (sameas(itm->name,name)) {
                         /* a later exact match: drop the list, take this one */
                         clrprf();
                         return(itm);
                    }
                    else {
                         add_multiple_option(itm->name);
                    }
#else
               else if (sameas(itm->name,name)) {
                    /* a later exact match: drop the list, take this one */
                    clrprf();
                    return(itm);
#endif
               }
#ifndef GCWINNT
               add_multiple_option(itm->name);
#endif
          }
#ifdef GCWINNT
          *count=cnt;
          /* exactly one candidate: that is the item */
          if (cnt == 1) {
               itm=get_item_data(firstno);
               return(itm);
          }
          /* none or several: send what is in the output buffer (the list) */
          tell_user(usrnum);
#endif
     }
#ifndef GCWINNT
     *count=cnt;
     /* exactly one candidate: that is the item */
     if (cnt == 1) {
          itm=get_item_data(firstno);
          return(itm);
     }
     /* none or several: send what is in the output buffer (the list) */
     tell_user(usrnum);
#endif
     return(NULL);
}

/*
Looks a spell up by name in the spell database (spell numbers 1 to the
last one), for the sysop command (cmd_sysop, LJNCMDB).  Returns the
first spell whose name what was typed abbreviates (ljnsame), or NULL.
Unlike the item searches there is no exact-match preference and no list
of candidates.
*/
struct spell * EXPORT
get_spell_from_name(               /* find a spell in the database by name */
char *name)                        /*   what was typed                     */
{
     struct spell *spl;            /* spell being checked                  */
     unsigned i;                   /* spell number being checked           */
     unsigned last;                /* highest spell number                 */

#ifdef GCWINNT
     if (name == NULL) {
          return(NULL);
     }
     /* the first spell whose name fits is the one */
     last=get_last_spell_number();
     for (i=1 ; i <= last ; i++) {
          spl=get_spell_data(i);
          if (spl != NULL && ljnsame(name,spl->name)) {
               return(spl);
#else
     if (name != NULL) {
          /* the first spell whose name fits is the one */
          last=get_last_spell_number();
          for (i=1 ; i <= last ; i++) {
               spl=get_spell_data(i);
               if (spl != NULL && ljnsame(name,spl->name)) {
                    return(spl);
               }
#endif
          }
     }
     return(NULL);
}

/*
Writes a spell into a character's spell book.  Used when he learns a
spell (do_action_learnspell), by items and spells that give a spell
(equip_apply_item_abilities and use_no_target, LJNUSE; cast_user_target,
LJNSPELL), by text-block actions and by the sysop command.
Returns 1 when the spell was written into a free slot, and 0 when the
character does not exist, already knows the spell, or has no free slot.

Only the first player.nspellslots slots of the book are used; a count
above NSPELLBOOK is first cut back to NSPELLBOOK.  Free slots hold 0.
*/
char EXPORT
add_spell_to_spellbook(            /* write a spell into the spell book    */
int unum,                          /*   user number of the character       */
int spell)                         /*   spell number                       */
{
     struct player *plr;           /* the character                        */
     int i;                        /* spell book slot                      */
     char found;                   /* 1 = written into a slot              */

     plr=get_player(unum);
     found=0;
     if (plr == NULL) {
#ifdef GCWINNT
          return(found);
#else
          return(0);
#endif
     }
     /* the book never has more than NSPELLBOOK slots */
     if (plr->nspellslots > NSPELLBOOK) {
          plr->nspellslots=NSPELLBOOK;
     }
     /*
     A spell he already knows is not written twice.  (The found test in
     this loop is always false; the loop repeats the shape of the next.)
     */
     for (i=0 ; i < plr->nspellslots && !found ; i++) {
          if (plr->spellbook[i] == spell) {
               return(0);
          }
     }
     /* write it into the first free slot */
     for (i=0 ; i < plr->nspellslots && !found ; i++) {
          if (plr->spellbook[i] == 0) {
               plr->spellbook[i]=spell;
               found=1;
          }
     }
     return(found);
}

#ifdef GCWINNT
/*
Takes a spell out of a character's spell book: every slot holding the
spell is emptied (set to 0), whatever the character's number of slots.
Used by the PURGE command (cmd_purge), by text-block actions, and when
a spell given by an item or another spell ends
(unequip_apply_item_abilities, LJNUSE; perform_spell_termination_player_upkeep,
LJNSPELL).
*/
#else
/*
Takes a spell out of a character's spell book: every slot holding the
spell is emptied (set to 0), whatever the character's number of slots.
Used by the PURGE command (cmd_purge), by text-block actions, and when
a spell given by an item or another spell ends
(unequip_apply_item_abilities, LJNUSE; perform_spell_termination_player,
LJNSPELL).
*/
#endif
void EXPORT
purge_spell_from_spellbook(        /* take a spell out of the spell book   */
struct player *plr,                /*   the character                      */
int spell)                         /*   spell number                       */
{
     int i;                        /* spell book slot                      */

     for (i=0 ; i < NSPELLBOOK ; i++) {
          if (plr->spellbook[i] == spell) {
               plr->spellbook[i]=0;
          }
     }
}

/*
Puts an item into a character's inventory: keys go into the key slots
(the first player.nkeyslots of them), every other item into the first
free one of the NINVITEMS inventory slots.  Used whenever a character
gets an item: GET, GIVE, UNSTOCK, HIDE and DROP (to give an item back),
text-block actions and the sysop command.

The item is given either by number (itemno not 0; the record is then
looked up) or as a record (itemno 0).  charges is the number of uses the
copy has; -2 means "a new copy", which gets the item's standard number
of uses (item.charges).

Before anything is stored, a limited item is registered as held by this
player (add_logical_to_user, WCCITOWN); when all copies are already in
play the player is told "A strange force stops you from getting this
item."  The weight of the item, of what he already carries and of his
coins must not exceed what he can carry.  When it would, or when no slot
is free, the registration is undone and he is told "You cannot carry
that much!".  The carried weight goes up by the item's weight on
success.  Returns 1 when the item was stored, 0 otherwise.  The messages
are only put into the output buffer; the caller sends them.
*/
char EXPORT
add_item_to_inventory(             /* put an item into the inventory       */
int unum,                          /*   user number of the character       */
long itemno,                       /*   item number, or 0 to use itm       */
int charges,                       /*   uses of the copy, -2 for a new one */
struct item *itm)                  /*   item record when itemno is 0       */
{
     struct player *plr;           /* the character                        */
     char found;                   /* 1 = stored in a slot                 */
     int i;                        /* inventory or key slot                */

     plr=get_player(unum);
     found=0;
     /* an item number takes precedence over the record passed */
     if (itemno != 0L) {
          itm=get_item_data(itemno);
     }
#ifdef GCWINNT
     if (plr == NULL || itm == NULL) {
#else
     if (plr == NULL) {
          return(found);
     }
     if (itm == NULL) {
#endif
          return(found);
     }
     itemno=itm->number;
     /* a limited item must still have a copy free to hand out */
     if (!add_logical_to_user(itm,plr->userid)) {
          prf("A strange force stops you from getting this item.\r");
          return(0);
     }
     /*
     The new total weight (the item, what he carries, his coins) must not
     be more than he can carry.  The record is fetched again because the
     calls above may have reused the item buffer (inferred).
     */
     if ((itm->weight+plr->wgt)+get_coin_weight(-1,plr)
          > get_max_weight(-1,plr)) {
          itm=get_item_data(itemno);
          prf("You cannot carry that much!\r");
          remove_logical_from_user(itm,plr->userid);
          return(0);
     }
     itm=get_item_data(itemno);
     if (itm->type == ITEM_KEY) {
          /* keys: the first empty key slot (never more than NKEYS) */
          if (plr->nkeyslots > NKEYS) {
               plr->nkeyslots=NKEYS;
          }
          for (i=0 ; i < plr->nkeyslots && !found ; i++) {
               if (plr->keys[i] == 0L) {
                    plr->keys[i]=itemno;
                    if (charges == -2) {
                         plr->keyuses[i]=itm->charges;       /* a new copy */
                    }
                    else {
                         plr->keyuses[i]=charges;
                    }
                    found=1;
               }
          }
     }
     else {
          /* everything else: the first empty inventory slot */
          for (i=0 ; i < NINVITEMS && !found ; i++) {
               if (plr->items[i] == 0L) {
                    plr->items[i]=itemno;
                    if (charges == -2) {
                         plr->itemuses[i]=itm->charges;      /* a new copy */
                    }
                    else {
                         plr->itemuses[i]=charges;
                    }
                    found=1;
               }
          }
     }
     if (found == 1) {
          /* stored: he now carries its weight as well */
          plr->wgt+=itm->weight;
     }
     else {
          /* no free slot: give the copy back and say why */
          remove_logical_from_user(itm,plr->userid);
          prf("You cannot carry that much!\r");
     }
     return(found);
}

/*
Takes one copy of an item out of a character's inventory.  Used by
DROP, GIVE, HIDE and STOCK, by spells and room spells that take items,
by text-block actions, by the hang-up and cleanup routines of LJNGAME
(ljngame_huprou, ljngame_mcurou) and when an offline character is
deleted.  The character is given by user number, or by record
when unum is -1 (for characters not online).  *charges receives the
number of uses the removed copy had (0 when none was found).

The inventory slots are searched first.  When the copy removed was the
readied light source, the light goes out: the slot reference is cleared
and the item's "Alter General Light" is taken off the character's
light.  If the character wields or wears that item and no other copy
remains in his inventory, it is taken off as well (its abilities are
taken back by unequip_apply_item_abilities).  If the item is not in the
inventory, the key slots are searched.  The carried weight goes down by
the item's weight, a limited item's registration is removed
(remove_logical_from_user), and 1 is returned; 0 when the item was not
found or an argument is missing.
*/
char EXPORT
remove_item_from_inventory(        /* take an item out of the inventory    */
int unum,                          /*   user number, or -1 to use plr      */
long itemno,                       /*   item number                        */
int *charges,                      /*   receives the copy's uses           */
struct player *plr)                /*   the character when unum is -1      */
{
     struct item *itm;             /* the item to remove                   */
     int i;                        /* inventory or key slot                */
     int j;                        /* worn slot                            */
     char stillhave;               /* 1 = another copy is carried          */
     char found;                   /* 1 = a copy was removed               */
     int k;                        /* slot being counted                   */
#ifndef GCWINNT

#endif
     itm=get_item_data(itemno);
     found=0;
     if (unum != -1) {
          plr=get_player(unum);
     }
     if (plr == NULL || itm == NULL || charges == NULL) {
          return(0);
     }
     /* the inventory slots: the first slot holding the item */
     for (i=0 ; i < NINVITEMS && !found ; i++) {
          if (plr->items[i] != itemno) {
               continue;
          }
#ifdef GCWINNT
          else {
               /* the readied light source goes out when it leaves */
               if (itm->type == ITEM_LIGHT && plr->readied == i) {
                    plr->readied=-1;
                    plr->light-=get_item_ability_value(ABL_GENLIGHT,0L,itm);
#else
          /* the readied light source goes out when it leaves */
          if (itm->type == ITEM_LIGHT && plr->readied == i) {
               plr->readied=-1;
               plr->light-=get_item_ability_value(ABL_GENLIGHT,0L,itm);
          }
          /* empty the slot (-1: the slot holds no uses count) */
          *charges=plr->itemuses[i];
          plr->wgt-=itm->weight;
          plr->items[i]=0L;
          plr->itemuses[i]=-1;
          found=1;
          /*
          A wielded weapon of this number is put away when no other copy
          is left in the inventory.
          */
          if (plr->weapon == itemno) {
               stillhave=0;
               for (k=0 ; k < NINVITEMS ; k++) {
                    if (plr->items[k] == itemno) {
                         stillhave=1;
                    }
#endif
               }
#ifdef GCWINNT
               /* empty the slot (-1: the slot holds no uses count) */
               *charges=plr->itemuses[i];
               plr->wgt-=itm->weight;
               plr->items[i]=0L;
               plr->itemuses[i]=-1;
               found=1;
               /*
               A wielded weapon of this number is put away when no other copy
               is left in the inventory.
               */
               if (plr->weapon == itemno) {
#else
               if (!stillhave) {
                    unequip_apply_item_abilities(unum,plr,itm);
                    plr->weapon=0L;
               }
          }
          /* the same for every worn slot holding the item */
          for (j=0 ; j < NWORN ; j++) {
               if (plr->worn[j] == itemno) {
#endif
                    stillhave=0;
                    for (k=0 ; k < NINVITEMS ; k++) {
                         if (plr->items[k] == itemno) {
                              stillhave=1;
                         }
                    }
                    if (!stillhave) {
                         unequip_apply_item_abilities(unum,plr,itm);
#ifdef GCWINNT
                         plr->weapon=0L;
                    }
               }
               /* the same for every worn slot holding the item */
               for (j=0 ; j < NWORN ; j++) {
                    if (plr->worn[j] == itemno) {
                         stillhave=0;
                         for (k=0 ; k < NINVITEMS ; k++) {
                              if (plr->items[k] == itemno) {
                                   stillhave=1;
                              }
                         }
                         if (!stillhave) {
                              unequip_apply_item_abilities(unum,plr,itm);
                              plr->worn[j]=0L;
                              plr->wornuses[j]=-1;
                         }
#else
                         plr->worn[j]=0L;
                         plr->wornuses[j]=-1;
#endif
                    }
               }
          }
     }
     if (!found) {
          /* not in the inventory: try the key slots */
          *charges=0;
          if (plr->nkeyslots > NKEYS) {
               plr->nkeyslots=NKEYS;
          }
          for (i=0 ; i < plr->nkeyslots && !found ; i++) {
               if (plr->keys[i] == itemno) {
                    *charges=plr->keyuses[i];
                    plr->wgt-=itm->weight;
                    plr->keys[i]=0L;
                    plr->keyuses[i]=-2;                  /* empty key slot */
                    found=1;
               }
          }
     }
     /* a limited item is no longer held by this player */
     if (found) {
          remove_logical_from_user(itm,plr->userid);
     }
     return(found);
}

/*
Uses up one charge of a charged item (a scroll, potion, wand, key and so
on) that a player carries.  The command handlers call it after the item
has been used: USE, EAT, DRINK and OPEN (LJNCMDA, LJNCMDB), spell
components (LJNSPELL) and pending input (LJNPEND).

*charges holds the number of uses the item had when the player picked
it, and is used to find the right copy: the first inventory slot that
holds this item number with exactly that many uses left (and if no
inventory slot matches, the first key slot).  One use is taken from that
slot and the new count is written back to *charges.  An item with
*charges of -1 has unlimited uses and is never touched.

When the last use is gone and the item is not one that is kept when
empty (item.retain), the item disappears: its weight is taken off the
player, the slot is emptied, it is taken off if it was wielded or worn
(with its abilities), its light is taken back if it was the readied
light source, and its logical copy (the count of limited items in the
game) is released.  The player is then told, either with the item's own
destroy message from WCCMSG (and the room sees the room part of it) or
with the standard "It's uses gone" line.

Returns 0 while the item still exists (uses left, unlimited, or kept
when empty) and 1 when it has gone, and also 1 when the player, the item
or the charge pointer is missing or no carried copy matched.
*/
char EXPORT
deduct_item_charge(                /* use up one charge of a carried item  */
int usrnum,                        /*   user number of the player          */
struct item *itm,                  /*   the item that was used             */
int *charges)                      /*   uses it had; gets the new count    */
{
     struct player *plr;           /* the player                           */
     int i,j;                      /* carried slot, worn slot              */
#ifndef GCWINNT

#endif
     /* nothing to do without a player, an item and a charge count */
     plr=get_player(usrnum);
     if (plr == NULL || itm == NULL || charges == NULL) {
          return(1);
     }
     /* -1 uses means unlimited: the item is never used up */
     if (*charges == -1) {
          return(0);
     }
     /*
     Look for the item in the inventory: the slot with this item number
     and the same number of uses left as the copy that was used.
     */
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] == itm->number && plr->itemuses[i] == *charges) {
               /* take one use away and report the new count */
               plr->itemuses[i]--;
               *charges=plr->itemuses[i];
               /* no uses left, and not an item kept when empty: it goes */
               if (*charges == 0 && !itm->retain) {
                    /*
                    The message record is declared here, inside the block,
                    and again in the key ring loop below.  Both copies
                    share one stack slot, but the compiler treats them as
                    different variables, and that decides how much of the
                    two (otherwise identical) message codes it merges.
                    Declared once at the top, the bytes differ.
                    */
                    struct mudmsg *msg;
#ifndef GCWINNT

#endif
                    /* take its weight off and empty the slot */
                    plr->wgt-=itm->weight;
                    plr->items[i]=0L;
                    /* if it was the wielded weapon, unwield it */
                    if (plr->weapon == itm->number) {
                         unequip_apply_item_abilities(usrnum,plr,itm);
                         plr->weapon=0L;
                    }
                    /* take it out of every worn-item slot that holds it */
                    for (j=0 ; j < NWORN ; j++) {
                         if (plr->worn[j] == itm->number) {
                              unequip_apply_item_abilities(usrnum,plr,itm);
                              plr->worn[j]=0L;
                         }
                    }
                    /*
                    If it was the readied light source, nothing is readied
                    any more and the light it gave (its Alter General Light
                    value) is taken off the player's light level.
                    */
                    if (plr->readied == i) {
                         plr->readied=-1;
                         plr->light-=get_item_ability_value(ABL_GENLIGHT,0L,
                                                            itm);
                    }
                    /* release the player's logical copy of a limited item */
                    remove_logical_from_user(itm,plr->userid);
                    /*
                    Tell the player.  An item with a destroy message uses
                    its WCCMSG texts: the first for the player, the second
                    (when it has one) for the others in the room, with the
                    player's first name and the item name filled in.
                    */
                    if (itm->destroymsg != 0L) {
                         msg=get_message_data(itm->destroymsg);
#ifdef GCWINNT
                         if (msg != NULL) {
                              prf(msg->msgs[0],itm->name);
#else
                         if (msg == NULL) {
                              return(1);
                         }
                         prf(msg->msgs[0],itm->name);
                         prf("\r");
                         tell_user(usrnum);
                         if (msg->msgs[1][0] != '\0') {
                              prf(msg->msgs[1],plr->firstname,itm->name);
#endif
                              prf("\r");
#ifdef GCWINNT
                              tell_user(usrnum);
                              if (msg->msgs[1][0] != '\0') {
                                   prf(msg->msgs[1],plr->firstname,itm->name);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
#else
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
#endif
                         }
                    }
                    else {
                         prf("It's uses gone, %s disappears from your "
                             "inventory!\r",itm->name);
                         tell_user(usrnum);
                    }
                    return(1);
               }
               /* uses left, or kept when empty: the item stays */
               return(0);
          }
     }
     /*
     Not in the inventory: look in the key ring the same way.  A key that
     is used up is handled like an inventory item, except that keys can
     not be wielded or readied, so only the worn slots are checked.
     */
     for (i=0 ; i < NKEYS ; i++) {
          if (plr->keys[i] == itm->number && plr->keyuses[i] == *charges) {
               /* take one use away and report the new count */
               plr->keyuses[i]--;
               *charges=plr->keyuses[i];
               /* no uses left, and not kept when empty: the key goes */
               if (*charges == 0 && !itm->retain) {
                    struct mudmsg *msg;    /* (see the inventory loop)     */
#ifndef GCWINNT

#endif
                    /* take its weight off and empty the slot */
                    plr->wgt-=itm->weight;
                    plr->keys[i]=0L;
                    /* take it out of every worn-item slot that holds it */
                    for (j=0 ; j < NWORN ; j++) {
                         if (plr->worn[j] == itm->number) {
                              unequip_apply_item_abilities(usrnum,plr,itm);
                              plr->worn[j]=0L;
                         }
                    }
                    /* release the player's logical copy of a limited item */
                    remove_logical_from_user(itm,plr->userid);
                    /* tell the player (and the room), as for inventory */
                    if (itm->destroymsg != 0L) {
                         msg=get_message_data(itm->destroymsg);
#ifdef GCWINNT
                         if (msg != NULL) {
                              prf(msg->msgs[0],itm->name);
#else
                         if (msg == NULL) {
                              return(1);
                         }
                         prf(msg->msgs[0],itm->name);
                         prf("\r");
                         tell_user(usrnum);
                         if (msg->msgs[1][0] != '\0') {
                              prf(msg->msgs[1],plr->firstname,itm->name);
#endif
                              prf("\r");
#ifdef GCWINNT
                              tell_user(usrnum);
                              if (msg->msgs[1][0] != '\0') {
                                   prf(msg->msgs[1],plr->firstname,itm->name);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
#else
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
#endif
                         }
                    }
                    else {
                         prf("It's uses gone, %s disappears from your "
                             "inventory!\r",itm->name);
                         tell_user(usrnum);
                    }
                    return(1);
               }
               /* uses left, or kept when empty: the key stays */
               return(0);
          }
     }
     /* no carried copy with that many uses */
     return(1);
}

/*
Tells whether a shop has an item in its list of goods (any of its
NSHOPITEMS slots holds the item's number), whatever its stock.  Used by
get_item_from_name() (2:79FC) when a name is looked up in a shop.
Returns 1 if the shop lists the item, 0 if not or if either pointer is
NULL.
*/
char EXPORT
shop_sells_item(                   /* does the shop list this item?        */
struct shop *shp,                  /*   the shop                           */
struct item *itm)                  /*   the item                           */
{
     int i;                        /* shop slot                            */

#ifdef GCWINNT
     if (shp == NULL || itm == NULL) {
          return(0);
     }
     for (i=0 ; i < NSHOPITEMS ; i++) {
          if (shp->items[i] == itm->number) {
               return(1);
#else
     if (shp != NULL && itm != NULL) {
          for (i=0 ; i < NSHOPITEMS ; i++) {
               if (shp->items[i] == itm->number) {
                    return(1);
               }
#endif
          }
     }
     return(0);
}

/*
The BUY command (cmd_buy, LJNCMDA 19:2D9A): the player buys something in
the shop he is standing in.  What can be bought depends on the shop:

  * Hospital: "healing" heals all hit points for 2 copper per missing
    hit point; "curing" (or "cure poison") cures poison for 25 silver,
    or 15 silver when the player was not poisoned after all.  Curing
    also ends every spell on the player that has the Poison ability.
  * Training: "training" trains the player to the next level
    (train_level).
  * Gang shop (shop type 11, stocked by a gang leader with STOCK): the
    price and its currency are the ones the leader set for that slot,
    and the money goes to the gang leader's bank account.
  * Deed shop (shop type 12): gang house deeds.  Only a gang's leader
    may buy one, only if his gang has at least gangexp*10000 experience
    and only if he has not sold a deed to a deed shop before.
  * Every other shop, and the hospital and training hall for any other
    name: an item from the shop's list of goods, at the item's price.

An item's price is converted to copper, raised by the shop's markup
(percent) and then adjusted for the player's charm: the price is
multiplied by (110 - charm/5) percent, so a player with charm 50 pays
exactly the marked-up price and every 5 points of charm more take 1% off.
Prices above 100,000 copper are worked out in hundreds of copper,
evidently so that the long arithmetic cannot overflow (inferred).

A limited item (item.limit > 0) can only be bought while a copy is free
in the game: remove_logical_from_room() takes one of the logical copies
(the count of copies in the game) and fails when none is left.  If the
player then cannot pay, the copy is given back with add_logical_to_room().

When something stops the purchase the player is told why (the reason
codes are listed in the function).  When the purchase goes ahead the
item is put into the player's inventory, the money is taken, the room
sees it, and the shop's stock goes down by one.
*/
void EXPORT
buy_item(                          /* the BUY command in a shop            */
long shopnum,                      /*   shop number (WCCSHOPS)             */
char *name)                        /*   what the player typed              */
{
     struct item *itm;             /* the item bought                      */
     struct shop *shp;             /* the shop                             */
     struct gang *gng;             /* his gang (deed shop)                 */
#ifdef GCWINNT
     USHORT price;               /* the item's price                     */
#else
     unsigned price;               /* the item's price                     */
#endif
     unsigned long cost;           /* total price, in copper               */
     char scaled,ok,shown;         /* flags, explained below               */
     int count,i,slot,j;           /* matches, counters, shop slot         */
     struct spell *spl;            /* a spell on the player                */
     long itemnum;                 /* item number, to reload the record    */
#ifdef GCWINNT
     SHORT power;                    /* strength of a spell being ended      */
#else
     int power;                    /* strength of a spell being ended      */
#endif
     unsigned long gangxp;         /* gang experience counted for a deed   */
     char reason;                  /* why the purchase failed              */
     struct player *plr;           /* the buyer                            */
#ifdef GCWINNT
     struct class *cls;                      /* price of healing or curing           */
#else
     struct class *cls;            /* his class                            */
     int fee;                      /* price of healing or curing           */
#endif

     shp=get_shop_data(shopnum);
     cost=0L;                      /* the price in copper                  */
     scaled=0;                     /* 1: cost is in hundreds of copper     */
     ok=0;                         /* 1: the purchase can go ahead         */
     shown=0;                      /* (sic) never set to 1 anywhere        */
     /*
     Why the purchase failed: 0 not a known item, 1 cannot buy it here,
     2 cannot afford it, 4 already owns a gang house, 5 gang has too
     little experience, 6 not a gang leader, 7 sold a deed before.
     */
     reason=0;
     /* the player, the shop and a name are needed */
     plr=get_player(usrnum);
     if (plr == NULL || shp == NULL || name == NULL) {
          return;
     }
     /* (the class record is only checked for existence) */
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
     /* the hospital sells healing and curing */
     if (shp->type == SHOP_HOSPITAL) {
          if (sameto(name,"healing")) {
#ifdef GCWINNT
               int fee;
#endif
               /* healing costs 2 copper per missing hit point */
               fee=(plr->maxhp-plr->hp)*2;
               if (check_currency(usrnum,0L,0L,0L,0L,(long)fee)) {
                    prf(ANSI_CLRLINE ANSI_LTBLUE);
                    prf("You hand over");
                    deduct_currency(usrnum,0L,0L,0L,0L,(long)fee,1);
                    prf(" and all your wounds are healed.\r");
                    tell_user(usrnum);
                    plr->hp=plr->maxhp;
                    return;
               }
#ifdef GCWINNT
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("You do not have sufficient funds to buy full healing!\r");
                    tell_user(usrnum);
                    return;
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("You do not have sufficient funds to buy full healing!\r");
               tell_user(usrnum);
               return;
#endif
          }
#ifdef GCWINNT
          else if (sameto(name,"curing") || sameto(name,"cure poison")) {
               int fee;
#else
          if (sameto(name,"curing") || sameto(name,"cure poison")) {
#endif
               /* curing costs 25 silver ... */
               fee=25;
               if (plr->poison == 0) {
                    /*
                    ... but only 15 silver when the player was not
                    poisoned (he is charged anyway).
                    */
                    fee=15;
                    if (check_currency(usrnum,0L,0L,0L,(long)fee,0L)) {
                         prf(ANSI_CLRLINE ANSI_LTBLUE);
                         prf("You hand over");
                         deduct_currency(usrnum,0L,0L,0L,(long)fee,0L,1);
                         prf(" and find that you were not poisoned!\r");
#ifdef GCWINNT
                         tell_user(usrnum);
                         return;
#endif
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTRED);
#ifdef GCWINNT
                         prf("You do not have sufficient funds to buy "
                         "curing!\r");
                         tell_user(usrnum);
                         return;
#else
                         prf("You do not have sufficient funds to buy "
                             "curing!\r");
#endif
                    }
               }
               else if (check_currency(usrnum,0L,0L,0L,(long)fee,0L)) {
                    prf(ANSI_CLRLINE ANSI_LTBLUE);
                    prf("You hand over");
                    deduct_currency(usrnum,0L,0L,0L,(long)fee,0L,1);
                    prf(" and your poisoning is cured.\r");
                    tell_user(usrnum);
                    plr->poison=0;
                    /*
                    End every spell on the player that poisons (has the
                    Poison ability), with its normal end-of-spell effects.
                    A slot whose spell no longer exists is just emptied.
                    */
                    for (j=0 ; j < NSPELLCAST ; j++) {
                         if (plr->spells[j] != 0) {
                              spl=get_spell_data(plr->spells[j]);
                              if (spl != NULL) {
                                   if (spell_has_ability(ABL_POISON,0,spl)) {
                                        power=plr->spellvals[j];
                                        plr->spells[j]=0;
                                        plr->spellvals[j]=0;
                                        plr->spellrnds[j]=0;
#ifdef GCWINNT
                                        perform_spell_termination_player_upkeep(
                                             usrnum,plr,spl,power,1);
#else
                                        perform_spell_termination_player(
                                             usrnum,plr,spl,power,1);
#endif
                                   }
                              }
                              else {
                                   plr->spells[j]=0;
                                   plr->spellvals[j]=0;
                                   plr->spellrnds[j]=0;
                              }
                         }
                    }
                    return;
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("You do not have sufficient funds to buy curing!\r");
#ifdef GCWINNT
                    tell_user(usrnum);
                    return;
#endif
               }
#ifndef GCWINNT
               tell_user(usrnum);
               return;
#endif
          }
     }
     /* the training hall sells the next level */
     else if (shp->type == SHOP_TRAINING && sameto(name,"training")) {
          train_level(usrnum);
          return;
     }
     /*
     Everything else is an item from the shop's list.  count gets the
     number of goods whose names match what the player typed.
     */
     itm=get_shop_item_from_name(name,shp,&count);
     if (itm != NULL) {
          reason=1;
          if (shp->type == SHOP_GANG) {
               /*
               Gang shop: find the slot that sells this item and has
               stock.  Only the first 10 slots are searched.  The price
               is the one the gang leader set (kept in regentime[], its
               currency in regennum[]).
               */
               for (i=0 ; i < 10 ; i++) {
                    if (shp->items[i] == itm->number && shp->qty[i] > 0) {
                         if (itm->limit > 0
                          && !remove_logical_from_room(itm,plr->map,
                                                       plr->room)) {
                              /* a limited item with no free copy left */
                              ok=0;
                              reason=1;
                              /*
                              (sic) qty[i] is above 0 here, so this
                              never takes the item off the stock list.
                              */
                              if (shp->qty[i] == 0) {
                                   if (uflags[usrnum].debug) {
                                        prf(ANSI_NORMAL);
                                        prf("REMOVING ITEM FROM STOCK "
                                            "LIST.\r");
                                   }
                                   shp->items[i]=0L;
                                   shp->dirty=1;
                                   shp->regentime[i]=0;
                                   shp->regennum[i]=5;
                              }
                         }
                         else {
                              slot=i;
                              ok=1;
                              price=shp->regentime[i];
                         }
                    }
               }
          }
          else if (shp->type == SHOP_DEED) {
               /* deed shop: only the leader of a gang may buy */
               gng=get_gang_data(plr->gang);
               if (gng != NULL && sameas(gng->leader,plr->firstname)) {
                    if (uflags[usrnum].debug) {
                         prf(ANSI_NORMAL);
                         prf("FOUND GANG LEADER %s MATCHES %s.\r",gng->leader,
                             plr->firstname);
                         tell_user(usrnum);
                    }
                    /* already carrying a gang house deed? */
                    for (i=0 ; i < NINVITEMS ; i++) {
                         if (plr->items[i] != 0L
                          && item_has_ability(ABL_GANGDEED,plr->items[i],
                                              NULL)) {
                              ok=0;
                              reason=4;
                         }
                    }
                    /*
                    The gang needs gangexp*10000 experience (GANGEXP
                    option).  A gang whose experience has overflowed has
                    more than can be counted, so it is treated as having
                    exactly enough.
                    */
                    if ((gng->flags&GF_OVERFLOW) && reason != 4) {
                         if (uflags[usrnum].debug) {
                              prf("GANG EXP : USING SECONDARY FLAG.\r"
                                  "           ADJUSTING TEMP GANG EXP TO REQ "
                                  "GANG_EXP_FOR_GANGHOUSE.\r");
                              tell_user(usrnum);
                         }
                         gangxp=gangexp*10000L;
                    }
                    else {
                         if (uflags[usrnum].debug) {
                              /* (sic) %u shows only the low word of exp */
                              prf("GANG EXP : %s\r",spr("%u",gng->exp));
                              prf("GANG EXP : REQ BASE (* 10000) %s\r",
                                  spr("%d",gangexp));
                              prf("GANG EXP : REQUIRED           %s\r",
                                  spr("%ld",gangexp*10000L));
                              tell_user(usrnum);
                         }
                         gangxp=gng->exp;
                    }
                    /*
                    Enough experience: look for the deed in the shop's
                    list.  (sic) A leader who already has a deed (reason
                    4) is refused as if his gang lacked experience, so he
                    never sees the "already the owner" message.
                    */
                    if (gangexp*10000L <= gangxp && reason != 4) {
                         for (i=0 ; i < NSHOPITEMS ; i++) {
                              if (shp->items[i] == itm->number
                               && shp->qty[i] > 0) {
                                   if (itm->limit > 0
                                    && !remove_logical_from_room(itm,
                                                plr->map,plr->room)) {
                                        /* no free copy: one less in stock */
                                        ok=0;
                                        reason=1;
                                        shp->dirty=1;
                                        shp->qty[i]--;
                                   }
                                   else {
                                        slot=i;
                                        ok=1;
                                        price=itm->cost;
                                   }
                              }
                         }
                    }
                    else {
                         ok=0;
                         reason=5;
                    }
                    /* a player who sold a deed may not buy another */
                    if (plr->flags&PF_SOLDDEED) {
                         reason=7;
                         ok=0;
                    }
               }
               else {
                    reason=6;
                    ok=0;
               }
          }
          else {
               /* any other shop: find the slot that sells this item */
               for (i=0 ; i < NSHOPITEMS ; i++) {
                    if (shp->items[i] == itm->number) {
                         if (shp->qty[i] > 0) {
                              if (itm->limit > 0
                               && !remove_logical_from_room(itm,plr->map,
                                                            plr->room)) {
                                   /* no free copy: one less in stock */
                                   ok=0;
                                   reason=1;
                                   shp->dirty=1;
                                   shp->qty[i]--;
                              }
                              else {
                                   slot=i;
                                   ok=1;
                                   price=itm->cost;
                              }
                         }
                         /*
                         (sic) Out of stock: qty[i] is 0 here, so the test
                         for more than 1 is never true.  It would turn a
                         gang house deed slot into a single item that is
                         never restocked.
                         */
                         else if (shp->qty[i] > 1
                               && item_has_ability(ABL_GANGDEED,
                                                   shp->items[i],NULL)) {
                              shp->qty[i]=1;
                              shp->maxqty[i]=1;
                              shp->regentime[i]=0;
                              shp->regennum[i]=0;
                              shp->regenpct[i]=0;
                              shp->dirty=1;
                         }
                    }
               }
          }
          if (ok) {
               /*
               Convert the price to copper.  Only the argument for the
               price's currency (CUR_COPPER .. CUR_RUNIC) gets the price,
               the others are 0.
               */
               if (shp->type == SHOP_GANG) {
                    cost=convert_currency(
                         shp->regennum[slot] == CUR_RUNIC ? price : 0,
                         shp->regennum[slot] == CUR_PLATINUM ? price : 0,
                         shp->regennum[slot] == CUR_GOLD ? price : 0,
                         shp->regennum[slot] == CUR_SILVER ? price : 0,
                         shp->regennum[slot] == CUR_COPPER ? price : 0);
               }
               else {
                    cost=convert_currency(
                         itm->currency == CUR_RUNIC ? price : 0,
                         itm->currency == CUR_PLATINUM ? price : 0,
                         itm->currency == CUR_GOLD ? price : 0,
                         itm->currency == CUR_SILVER ? price : 0,
                         itm->currency == CUR_COPPER ? price : 0);
               }
               /* large prices are worked out in hundreds of copper */
               if (cost > 100000L) {
#ifdef GCWINNT
                    cost=cost/100;
#else
                    cost/=100;
#endif
                    scaled=1;
               }
               /*
               Add the shop's markup (percent), then adjust for charm:
               times (110 - charm/5) percent.  The charm division is done
               in unsigned long arithmetic, as in the original (it calls
               LUDIV@ there, 2:9474), hence the 5UL.
               */
               cost=cost*(shp->markup+100L)/100L*(110L-plr->cha/5UL)/100L;
               if (scaled) {
                    cost=100*cost;
               }
               /* cannot pay: give the logical copy back */
               if (!check_currency(usrnum,0L,0L,0L,0L,cost)) {
                    ok=0;
                    reason=2;
                    add_logical_to_room(itm,plr->map,plr->room);
               }
          }
     }
     /*
     No single match.  When the name matched several goods, the player
     has been asked which one he means (inferred from
     get_shop_item_from_name()), so stop here.
     */
     else if (count > 0) {
          return;
     }
     if (!ok && !shown) {
          /* tell the player why he cannot buy */
          switch (reason) {
          case 0:
          default:
               prf("%s is not a known item.\r",name);
               break;
          case 1:
               prf("You cannot buy %s here!\r",itm != NULL ? itm->name : name);
               break;
          case 2:
               prf("You cannot afford %s.\r",itm != NULL ? itm->name : name);
               break;
          case 4:
               prf("You are already the owner of a gang house.\r");
               break;
          case 5:
               prf("Your gang does not have enough experience for you to "
                   "purchase a gang house now.\r");
               break;
          case 6:
               prf("You must be a gang leader to purchase a gang house "
                   "deed.\r");
               break;
          case 7:
               prf("Due to outstanding paper-work we are unable to provide "
                   "you with another\rproperty today. Please call back "
                   "tomorrow!\r\n");
#ifdef GCWINNT
                   break;
              }
              tell_user(usrnum);
              return;
         }
#else
               break;
          }
     }
#endif
     else if (ok) {
          /* hand the item over; stop if it does not fit */
          itemnum=itm->number;
          if (add_item_to_inventory(usrnum,0L,-2,itm)) {
               /*
               Look the item record up again by its number: adding it to
               the inventory may have reused the item cache slot that itm
               pointed to (inferred).
               */
               itm=get_item_data(itemnum);
               /* show the room, then the player, and take the money */
               prf(ANSI_CLRLINE);
               prf("You see %s buy a %s.\r",plr->firstname,itm->name);
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
               prf("You just bought %s for",itm->name);
               deduct_currency(usrnum,0L,0L,0L,0L,cost,1);
               prf(".\r");
               /* one less in stock */
               shp->qty[slot]--;
               shp->dirty=1;
               if (shp->type == SHOP_GANG) {
                    /* the last one of a gang shop slot: clear the slot */
                    if (shp->qty[slot] == 0) {
                         if (uflags[usrnum].debug) {
                              prf(ANSI_NORMAL);
                              prf("REMOVING ITEM FROM STOCK LIST.\r");
                         }
                         shp->items[slot]=0L;
                         shp->dirty=1;
                         shp->regentime[slot]=0;
                         shp->regennum[slot]=5;
                    }
                    /* the gang shop's takings go to its leader */
                    deposit_gangleaders_account(shp,cost);
               }
               /*
               An empty test for the deed shop: the original compares the
               shop type and then does nothing either way (2:977B).
               Perhaps code that was removed (inferred).
               */
               if (shp->type == SHOP_DEED) {
               }
          }
     }
     else {
          /*
          Never reached: shown is always 0, so a purchase that is not ok
          always takes the first branch.  ("buyspell" may be an older
          name of this function; it is not used anywhere else.)
          */
          internal_error("buyspell",usrnum);
     }
     tell_user(usrnum);
}

/*
Sells (or only appraises) an item the player carries to the shop he is
standing in.  Called by the SELL command (cmd_sell, LJNCMDA) with
appraise=0 and by the APPRAISE command (cmd_appraise, LJNCMDB) with
appraise=1.

The shop must list the item among the things it trades in; gang shops
never buy.  A cursed item the player is wearing may only be sold when he
carries a second copy of it.  The price is the item's cost converted to
copper, scaled by the player's charm: (charm/2 + 25) percent of the
cost, so a player with 50 charm gets half the value.  It is always paid
in copper farthings.

When the shop's stock of that item is below its restocking ceiling, an
ordinary shop puts the sold item back on its shelf (one more in stock,
and for a limited item an ownership record in the shop's room).  A deed
shop instead marks the player PF_SOLDDEED, which stops him buying another
deed.  Nothing is returned; the messages have been sent to the player
and the room.
*/
void EXPORT
sell_item(                         /* sell or appraise an item at a shop   */
long shop,                         /*   shop number of the room            */
char *name,                        /*   item name as the player typed it   */
char appraise)                     /*   1 = only say what it would fetch   */
{
     struct item *itm;             /* the item sold                        */
     struct shop *shp;             /* the shop                             */
     struct player *plr;           /* the seller                           */
     int charges;                  /* uses left of the item                */
     char found;                   /* 1 = the shop trades in the item      */
     unsigned long price;          /* what the shop pays, in copper        */
     int words;                    /* word count (item finder's output)    */
     char slot;                    /* slot (item finder's output)          */
     int count;                    /* number of matches                    */
     char restocked;               /* 1 = the item goes back on sale       */
     int i;                        /* loop counter                         */
#ifndef GCWINNT

#endif
     shp=get_shop_data(shop);
     plr=get_player(usrnum);
     found=0;
     count=0;
     restocked=0;
     /* no such shop, no player record, or nothing named: do nothing */
     if (shp == NULL || plr == NULL || name == NULL) {
          return;
     }
     /* gang shops are stocked by their gang only (STOCK), never by selling */
     if (shp->type == SHOP_GANG) {
          prf("You may not sell items to a gang shop.\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          /* which carried item does the player mean? (any carried item) */
          itm=find_item_in_inventory(usrnum,name,&charges,&words,&slot,&count,
                                     SRCH_INVENTORY);
          /* the name fits several items: the "which one?" list was shown */
          if (count > 1) {
               terminate_multiple_matches(0);
               return;
          }
          terminate_multiple_matches(1);
          if (itm != NULL) {
               /*
               A cursed item that is being worn cannot be taken off, so it
               may only be sold when the player carries another copy of it
               (the copy he is not wearing is the one that goes).
               */
               if ((item_has_ability(ABL_CURSED,0L,itm)
                 || item_has_ability(ABL_MAJORCURSE,0L,itm))
                && user_is_wearing(usrnum,itm->number)) {
                    count=0;
                    for (i=0 ; i < NINVITEMS ; i++) {
                         if (plr->items[i] == itm->number) {
                              count++;
                         }
                    }
                    if (count < 2) {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You may not sell that item!\r");
                         tell_user(usrnum);
                         return;
                    }
               }
               /*
               Look for the item in the shop's list of wares.  If the shop
               has room for more of it, decide whether the sold copy goes
               back on the shelf (restocked).
               */
               for (i=0 ; i < NSHOPITEMS ; i++) {
                    if (shp->items[i] == itm->number) {
                         if (shp->qty[i] < shp->maxqty[i]) {
                              if (!appraise && shp->type != SHOP_DEED) {
                                   /* an ordinary shop: one more in stock */
                                   restocked=1;
                                   shp->dirty=1;
                                   shp->qty[i]++;
                              }
                              else if (shp->type == SHOP_DEED) {
                                   /*
                                   A deed shop takes its deed back: the
                                   player may not buy another deed now.
                                   (sic) This also happens when he only
                                   appraises the deed, since the test
                                   does not look at appraise; probably
                                   unintended (inferred).
                                   */
                                   plr->flags|=PF_SOLDDEED;
                                   restocked=1;
                              }
                         }
                         found=1;
                    }
               }
               if (found) {
                    /*
                    The item's value in copper: its cost in its own
                    currency, converted.  Then the player gets
                    (charm/2 + 25) percent of it.
                    */
                    price=convert_currency(
                         itm->currency == CUR_RUNIC ? itm->cost : 0,
                         itm->currency == CUR_PLATINUM ? itm->cost : 0,
                         itm->currency == CUR_GOLD ? itm->cost : 0,
                         itm->currency == CUR_SILVER ? itm->cost : 0,
                         itm->currency == CUR_COPPER ? itm->cost : 0);
                    price=price*((unsigned long)plr->cha/2+25)/100;
                    if (appraise) {
                         /* APPRAISE: only tell the player the offer */
                         prf("You would get %s %s for your %s.\r",
                             spr("%lu",price),proper_currency_name(price,0),
                             itm->name);
#ifdef GCWINNT
                         tell_user(usrnum);
                         return;
#endif
                    }
                    else {
                         /* pay the player, in copper */
                         plr->copper+=price;
                         /* tell the room, then the seller */
                         prf(ANSI_CLRLINE);
                         prf("You see %s sell a %s.\r",plr->firstname,
                             itm->name);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         prf("You sold %s for %s %s.\r",itm->name,
                             spr("%lu",price),proper_currency_name(price,0));
                         tell_user(usrnum);
                         /* change the coins to the fewest pieces */
                         cleanup_currency(usrnum);
                         /* the item leaves the player's inventory */
                         remove_item_from_inventory(usrnum,itm->number,
                                                    &charges,NULL);
                         /* sold to a deed shop, or not back on the shelf */
                         if (!restocked) {
                              return;
                         }
                         /*
                         A restocked limited item now lies in the shop's
                         room: record that.  When every allowed copy is
                         already in play the record cannot be made, and
                         the copy is taken back off the shelf.
                         */
                         if (add_logical_to_room(itm,plr->map,plr->room)) {
                              return;
                         }
                         for (i=0 ; i < NSHOPITEMS ; i++) {
                              if (shp->items[i] == itm->number
                               && shp->qty[i] > 0) {
                                   shp->dirty=1;
                                   shp->qty[i]--;
                              }
                         }
                         return;
                    }
               }
               else {
                    /* this shop does not deal in such items */
                    prf("You cannot sell %s here.\r",itm->name);
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               prf("You don't have %s to sell!\r",name);
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
#ifndef GCWINNT
     tell_user(usrnum);
#endif
}

/*
Tells whether a player is wearing a copy of the given item, by looking
through his worn-item slots.  Used by sell_item(), and by the STOCK, DROP,
HIDE and GIVE commands, which treat a worn item differently.  Returns 1
if one of the worn slots holds the item, 0 if none does or the channel
has no player.
*/
char EXPORT
user_is_wearing(                   /* is the player wearing this item?     */
int unum,                          /*   channel of the player              */
long itemno)                       /*   item number to look for            */
{
     struct player *plr;           /* the player                           */
     int i;                        /* worn slot                            */

     plr=get_player(unum);
     if (plr != NULL) {
          for (i=0 ; i < NWORN ; i++) {
               if (plr->worn[i] == itemno) {
                    return(1);
               }
          }
     }
     return(0);
}

/*
Puts on an item: the EQUIP/WEAR command (cmd_equip, LJNCMDB).  The item
is either given directly or looked up by name among the carried items
that are not already in use.

The item must have a wear location and the player must be allowed to use
it (user_can_use()).  Whatever already occupies that location is taken
off first and the room is told:
* an item worn on the same location, or one worn "Worn" (location 1),
  which clashes with everything;
* rings (both "Finger" locations) and bracelets (both "Wrist" locations)
  share their pair of slots: a ring or bracelet already worn is taken off
  when the pair is full, or when it is another copy of the same item.
A cursed item in the way cannot be taken off, and stops the new item.  An
off-hand item (a shield) cannot be worn with a two-handed weapon.  Putting
something on breaks off autocombat.

Returns 1 when the item was put on.  Returns 0 when it was not (the
reason has been shown), and also 1 when no name was given or the channel
has no player, without doing anything.  The secondary stats are worked
out again afterwards in every case that reaches the end.
*/
char EXPORT
wear_armour(                       /* put on (wear) an item                */
int unum,                          /*   channel of the player              */
char *name,                        /*   item name as the player typed it   */
struct item *item)                 /*   the item, or NULL to look up name  */
{
     struct item *witm;            /* a worn item in the way               */
     struct player *plr;           /* the player                           */
     int charges;                  /* uses left of the item                */
     int i;                        /* worn slot                            */
     int freeslot;                 /* the free worn slot                   */
     char worn;                    /* 1 = the item was put on              */
     int loc;                      /* the item's wear location             */
     long itemno;                  /* its item number                      */
     int words;                    /* word count (item finder's output)    */
     char slot;                    /* slot (item finder's output)          */
     unsigned char rings;          /* rings met (see the sic note)         */
     unsigned char bracelets;      /* bracelets met (likewise)             */
     int count;                    /* number of matches                    */
     long unused[NWORN];           /* cleared, never used                  */

     plr=get_player(unum);
     worn=0;
     rings=0;
     bracelets=0;
     /* nothing named or no player: nothing to do (reported as success) */
     if (name == NULL || plr == NULL) {
          return(1);
     }
     /* (this list is cleared but never used afterwards) */
     for (i=0 ; i < NWORN ; i++) {
          unused[i]=0L;
     }
     /* find a free worn-item slot */
     freeslot=-1;
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] == 0L) {
               freeslot=i;
               break;
          }
     }
     if (freeslot == -1) {
          prf("You have no more room to wear that item!\r");
          tell_user(unum);
          return(0);
     }
     /* no item given: look the name up among carried, unworn items */
     if (item == NULL) {
          count=0;
          item=find_item_in_inventory(unum,name,&charges,&words,&slot,&count,
                                      SRCH_UNWORN);
          terminate_multiple_matches(1);
     }
     if (item != NULL) {
          loc=item->worn;
          itemno=item->number;
          if (loc != WORN_NOWHERE) {
               /* class, race, level and other restrictions */
               if (!user_can_use(plr,item)) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("You may not wear that item!\r");
               }
               else {
                    /*
                    Take off whatever is in the way of the new item.

                    Nothing jumps to the label below.  It is kept because
                    the original's code needs it: at a label the compiler
                    forgets that i is 0, so it keeps the jump to the loop
                    test that the original has (2:9E32).  Written as a
                    plain "for (i=0 ; ...)" the jump is optimised away.
                    */
                    i=0;
takeoff:
                    for ( ; i < NWORN ; i++) {
                         if (plr->worn[i] == 0L) {
                              continue;
                         }
                         /* (sic) no check that the worn item still exists */
                         witm=get_item_data(plr->worn[i]);
                         /* does this worn item clash with the new one? */
                         if (witm->worn == loc || witm->worn == WORN_WORN
                          || ((loc == WORN_FINGER || loc == WORN_FINGER2)
                           && (witm->worn == WORN_FINGER
                            || witm->worn == WORN_FINGER2))
                          || ((loc == WORN_WRIST || loc == WORN_WRIST2)
                           && (witm->worn == WORN_WRIST
                            || witm->worn == WORN_WRIST2))) {
                              if (witm->worn == WORN_FINGER
                               || witm->worn == WORN_FINGER2
                               || witm->worn == WORN_WRIST
                               || witm->worn == WORN_WRIST2) {
                                   /*
                                   A ring or bracelet.  Both counters go up
                                   for either kind (sic: each was
                                   evidently meant to count its own kind;
                                   as written, a ring and a bracelet worn
                                   together count as two of each).
                                   */
                                   rings++;
                                   bracelets++;
                                   /* a cursed one stays on: give up */
                                   if (item_has_ability(ABL_CURSED,0L,witm)
                                    || item_has_ability(ABL_MAJORCURSE,0L,
                                                        witm)) {
                                        return(0);
                                   }
                                   if ((rings >= 2
                                     && (witm->worn == WORN_FINGER
                                      || witm->worn == WORN_FINGER2))
                                    || (bracelets >= 2
                                     && (witm->worn == WORN_WRIST
                                      || witm->worn == WORN_WRIST2))) {
                                        /* the pair is full: take it off */
                                        unequip_apply_item_abilities(unum,
                                                                     plr,
                                                                     witm);
                                        plr->worn[i]=0L;
                                        plr->wornuses[i]=0;
                                        prf(ANSI_CLRLINE ANSI_BROWN);
                                        prf("%s removes %s!\r",
                                            plr->firstname,witm->name);
                                        tell_room(plr->map,plr->room,unum,
                                                  -1,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                        prf(ANSI_CLRLINE);
                                        prf("You have removed %s.\r",
                                            witm->name);
                                        tell_user(unum);
                                        rings--;
                                        calculate_secondary_stats(unum,2);
                                   }
                                   else if (witm->number == itemno) {
                                        /* the same item: take it off */
                                        unequip_apply_item_abilities(unum,
                                                                     plr,
                                                                     witm);
                                        plr->worn[i]=0L;
                                        plr->wornuses[i]=0;
                                        prf(ANSI_CLRLINE ANSI_BROWN);
                                        prf("%s removes %s!\r",
                                            plr->firstname,witm->name);
                                        tell_room(plr->map,plr->room,unum,
                                                  -1,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                        prf(ANSI_CLRLINE);
                                        prf("You have removed %s.\r",
                                            witm->name);
                                        tell_user(unum);
                                        calculate_secondary_stats(unum,2);
                                   }
                              }
                              else {
                                   /* any other location: a cursed item */
                                   /* stays on and stops the new one    */
                                   if (item_has_ability(ABL_CURSED,0L,witm)
                                    || item_has_ability(ABL_MAJORCURSE,0L,
                                                        witm)) {
                                        prf("You are already wearing %s "
                                            "and it may not be removed.\r",
                                            witm->name);
                                        tell_user(unum);
                                        return(0);
                                   }
                                   /* otherwise take it off */
                                   unequip_apply_item_abilities(unum,plr,
                                                                witm);
                                   plr->worn[i]=0L;
                                   plr->wornuses[i]=0;
                                   prf(ANSI_CLRLINE ANSI_BROWN);
                                   prf("%s removes %s!\r",plr->firstname,
                                       witm->name);
                                   tell_room(plr->map,plr->room,unum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                                   prf(ANSI_CLRLINE);
                                   prf("You have removed %s.\r",witm->name);
                                   tell_user(unum);
                              }
                         }
                    }
                    /* a shield cannot be used with a two-handed weapon */
                    if (loc == WORN_OFFHAND && plr->weapon != 0L) {
                         witm=get_item_data(plr->weapon);
                         if (witm != NULL
                          && (witm->wpntype == WPN_2HBLUNT
                           || witm->wpntype == WPN_2HSHARP)) {
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("You may not wear an off-hand item while "
                                  "you have a 2-handed weapon readied.\r");
                              tell_user(unum);
                              return(0);
                         }
                    }
                    /* changing equipment breaks off autocombat */
                    if (is_inside_autocombat(unum)) {
                         display_autocombat_broken(unum,1);
                    }
                    kill_autocombat(unum,1);
                    /*
                    Put the item into the free slot, with its charges.
                    (sic) charges is only set by the name lookup above;
                    when the caller passes the item itself, an
                    uninitialised stack value is stored as the worn
                    item's uses.  The only caller, cmd_equip, passes an
                    item pointer of its own (23:8532), so this can
                    happen whenever that pointer is not NULL.
                    */
                    plr->worn[freeslot]=itemno;
                    plr->wornuses[freeslot]=charges;
                    worn=1;
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    /* apply its abilities and tell the room and player */
                    item=get_item_data(itemno);
                    if (item != NULL) {
                         equip_apply_item_abilities(unum,plr,item);
                         prf("%s wears %s!\r",plr->firstname,item->name);
                         tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         prf(ANSI_CLRLINE);
                         prf("You are now wearing %s.\r",item->name);
                    }
               }
          }
          else {
               /* the item has no wear location */
               prf(ANSI_CLRLINE);
               prf(ANSI_LTREDBLK);
               prf("%s may not be worn!\r",item->name);
          }
     }
     else {
          prf(ANSI_CLRLINE);
          prf(ANSI_LTREDBLK);
          prf("You do not have any %s.\r",name);
     }
     tell_user(unum);
     /* work out the derived stats again (mode 2: keep hit points, mana) */
     calculate_secondary_stats(unum,2);
     return(worn);
}

/*
Takes off a worn item, puts out a readied light, or unwields the weapon:
the REMOVE command and the spells and monster attacks that strip an item
(handle_commands, cast_no_target, monster_cast and others).  The item is
looked up by name among the items in use (worn, readied light, wielded
weapon).

A cursed item cannot be taken off unless force is set.  A light source
is put out only if it is the one readied.  The wielded weapon is handed
to ready_weapon() to be unwielded.  Any worn copy is taken off, its
abilities are removed and the room is told; this breaks off autocombat.
Afterwards the secondary stats are worked out again (except after the
cursed-item refusal) and the output is sent to the player.
*/
void EXPORT
remove_armour(                     /* take off, put out or unwield an item */
int unum,                          /*   channel of the player              */
char *name,                        /*   item name as typed                 */
char force)                        /*   1 = even a cursed item comes off   */
{
     int i;                        /* worn slot                            */
     int charges;                  /* uses left of the item                */
     struct item *itm;             /* the item to take off                 */
     struct player *plr;           /* the player                           */
     int words;                    /* word count (item finder's output)    */
     char slot;                    /* slot (item finder's output)          */
     int count;                    /* number of matches                    */

     plr=get_player(unum);
     /* nothing named or no player: nothing to do */
     if (name == NULL || plr == NULL) {
          return;
     }
     /* look the name up among the items in use (worn, lit, wielded) */
     count=0;
     itm=find_item_in_inventory(unum,name,&charges,&words,&slot,&count,
                                SRCH_WORN);
     terminate_multiple_matches(1);
     if (itm != NULL) {
          if (!force && (item_has_ability(ABL_CURSED,0L,itm)
                      || item_has_ability(ABL_MAJORCURSE,0L,itm))) {
               /* a cursed item stays on */
               prf("You cannot remove %s!\r",itm->name);
               tell_user(unum);
               return;
          }
          else if (itm->type == ITEM_LIGHT) {
               /* a light source: only the readied (lit) one can be put out */
               if (slot == plr->readied) {
                    plr->readied=-1;
                    /* its light no longer counts for the player */
                    plr->light-=get_item_ability_value(ABL_GENLIGHT,0L,itm);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("%s removes %s!\r",plr->firstname,itm->name);
                    tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
                    prf(ANSI_CLRLINE);
                    prf("You have removed %s and extinguished it.\r",
                        itm->name);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("You do not have %s lit.\r",name);
               }
          }
          else if (itm->number == plr->weapon) {
               /* the wielded weapon: unwield it (no name, no item) */
               ready_weapon(unum,NULL,NULL);
          }
          else {
               /* take off every worn copy of the item */
               for (i=0 ; i < NWORN ; i++) {
                    if (plr->worn[i] == itm->number) {
                         unequip_apply_item_abilities(unum,plr,itm);
                         plr->worn[i]=0L;
                         plr->wornuses[i]=0;
                         prf(ANSI_CLRLINE ANSI_BROWN);
                         prf("%s removes %s!\r",plr->firstname,itm->name);
                         tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         prf(ANSI_CLRLINE);
                         prf("You have removed %s.\r",itm->name);
                         /* changing equipment breaks off autocombat */
                         if (is_inside_autocombat(unum)) {
                              display_autocombat_broken(unum,1);
                         }
                         kill_autocombat(unum,1);
                    }
               }
          }
     }
     else {
          prf(ANSI_CLRLINE ANSI_LTREDBLK);
          prf("You are not wearing %s.\r",name);
     }
     /* work out the derived stats again (mode 2: keep hit points, mana) */
     calculate_secondary_stats(unum,2);
     tell_user(unum);
}

/*
Puts a copy of an item into a room, visible or hidden.  Used wherever an
item ends up on the floor: a player hanging up (ljngame_huprou), dropping
or hiding an item, buffers being preloaded, and so on.

First the copy is recorded as lying in the room (add_logical_to_room(),
which refuses when every allowed copy of a limited item is in play).  An
item without charges (charges -1) that is already in one of the room's
slots is stacked there by raising that slot's extra-copies count;
otherwise the first empty slot takes it.  When the room has no free slot
the record is taken back.  Returns the slot used, or -1 when the item
could not be put down (no such room or item, too many copies in play, or
no free slot).  The room's cache slot is marked changed.
*/
int EXPORT
add_item_to_room(                  /* put an item into a room              */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
long item,                         /*   item number                        */
char hidden,                       /*   1 = among the hidden items         */
int charges)                       /*   uses left, -1 for none             */
{
     struct room *rm;              /* the room                             */
     struct item *itm;             /* the item                             */
     int slot;                     /* slot used, -1 = none                 */
     int i;                        /* slot being checked                   */

     rm=get_room_data(room,map);
     itm=get_item_data(item);
     slot=-1;
     if (rm == NULL || itm == NULL) {
          return(slot);
     }
     /* limited items: record the copy in the room, if one is allowed */
     if (!add_logical_to_room(itm,map,room)) {
          return(slot);
     }
     if (hidden) {
          /* stack an uncharged item on a hidden slot that already has it */
          for (i=0 ; slot == -1 && i < NHIDITEMS ; i++) {
               if (rm->hiditems[i] == item && charges == -1) {
                    rm->changed=1;
                    rm->hidcounts[i]++;
                    slot=i;
                    break;
               }
          }
          /* otherwise use the first empty hidden slot */
          for (i=0 ; slot == -1 && i < NHIDITEMS ; i++) {
               if (rm->hiditems[i] == 0L) {
                    rm->changed=1;
                    rm->hiditems[i]=item;
                    rm->hiduses[i]=charges;
                    rm->hidcounts[i]=0;
                    slot=i;
                    break;
               }
          }
     }
     else {
          /* stack an uncharged item on a visible slot that already has it */
          for (i=0 ; slot == -1 && i < NROOMITEMS ; i++) {
               if (rm->items[i] == item && charges == -1) {
                    rm->changed=1;
                    rm->itemcounts[i]++;
                    slot=i;
                    break;
               }
          }
          /* otherwise use the first empty visible slot */
          for (i=0 ; slot == -1 && i < NROOMITEMS ; i++) {
               if (rm->items[i] == 0L) {
                    rm->changed=1;
                    rm->items[i]=item;
                    rm->itemuses[i]=charges;
                    rm->itemcounts[i]=0;
                    slot=i;
                    break;
               }
          }
     }
     /* no room for it: the copy is not in the room after all */
     if (slot == -1) {
          remove_logical_from_room(itm,map,room);
     }
     return(slot);
}

/*
Takes an item, chosen by name, out of a room: the GET command (cmd_get,
LJNCMDB) and the drag-and-drop code of the module's input handler
(ljngame_mcurou).

The visible items are searched first.  An item matches when its name
fits and it may be picked up (gettable, or the player's sysop debug mode
is on).  A hidden item matches the same way, but only once the player's
search has found its slot (bit i of the room's foundmask).  One copy is
taken: a slot with extra copies just loses one, otherwise the slot is
emptied (and a hidden slot's found bit is cleared).  The copy's room
ownership record is removed.

Returns the item, with *charges set to its uses left and *hidden to 1
when it came from the hidden items; returns NULL when nothing matched (or
the room, name or result pointers are missing).  The room's cache slot
is marked changed.
*/
struct item * EXPORT
remove_item_from_room(             /* take an item out of a room           */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
char *name,                        /*   item name as typed                 */
char *hidden,                      /*   set to 1 if it was a hidden item   */
int *charges)                      /*   set to the item's uses left        */
{
     struct item *itm;             /* item being checked                   */
     struct room *rm;              /* the room                             */
     int i;                        /* slot being checked                   */
     unsigned long mask;           /* foundmask bit of a hidden slot       */

     rm=get_room_data(room,map);
     if (rm == NULL || name == NULL || hidden == NULL || charges == NULL) {
          return(NULL);
     }
     *hidden=0;
     /* the visible items */
     for (i=0 ; i < NROOMITEMS ; i++) {
          if (rm->items[i] != 0L) {
               itm=get_item_data(rm->items[i]);
               /*
               (sic) Because && binds tighter than ||, a Gang House Deed
               lying in an earlier slot is taken whatever name was typed.
               The deed test was probably meant to sit next to the
               gettable test, letting a deed be picked up although it is
               not gettable (inferred).
               */
               if ((itm != NULL && ljnsame(name,itm->name)
                 && (itm->gettable != 0 || uflags[usrnum].debug != 0))
                || item_has_ability(ABL_GANGDEED,0L,itm)) {
                    *charges=rm->itemuses[i];
                    rm->changed=1;
                    if (rm->itemcounts[i] > 0) {
                         /* more copies in this slot: one fewer */
                         rm->itemcounts[i]--;
                    }
                    else {
                         /* the last copy: empty the slot */
                         rm->items[i]=0L;
                         rm->itemuses[i]=-1;
                         rm->itemcounts[i]=0;
                    }
                    /* the copy no longer lies in the room */
                    remove_logical_from_room(itm,rm->mapnum,rm->roomnum);
                    return(itm);
               }
          }
     }
     /* the hidden items */
     for (i=0 ; i < NHIDITEMS ; i++) {
          if (rm->hiditems[i] != 0L) {
               itm=get_item_data(rm->hiditems[i]);
               if (itm != NULL && ljnsame(name,itm->name)
                && (itm->gettable != 0 || uflags[usrnum].debug != 0)) {
                    /* the bit of foundmask that says slot i was found */
                    switch (i) {
                    default:
                         return(NULL);
                    case 0:
                         mask=0x00000001L;
                         break;
                    case 1:
                         mask=0x00000002L;
                         break;
                    case 2:
                         mask=0x00000004L;
                         break;
                    case 3:
                         mask=0x00000008L;
                         break;
                    case 4:
                         mask=0x00000010L;
                         break;
                    case 5:
                         mask=0x00000020L;
                         break;
                    case 6:
                         mask=0x00000040L;
                         break;
                    case 7:
                         mask=0x00000080L;
                         break;
                    case 8:
                         mask=0x00000100L;
                         break;
                    case 9:
                         mask=0x00000200L;
                         break;
                    case 10:
                         mask=0x00000400L;
                         break;
                    case 11:
                         mask=0x00000800L;
                         break;
                    case 12:
                         mask=0x00001000L;
                         break;
                    case 13:
                         mask=0x00002000L;
                         break;
                    case 14:
                         mask=0x00004000L;
                         break;
                    }
                    /* only an item the player's search has found */
                    if ((rm->foundmask&mask) != 0L) {
                         *hidden=1;
                         *charges=rm->hiduses[i];
                         rm->changed=1;
                         if (rm->hidcounts[i] > 0) {
                              /* more copies in this slot: one fewer */
                              rm->hidcounts[i]--;
                         }
                         else {
                              /* the last copy: empty the slot, which */
                              /* is no longer "found"                 */
                              rm->hiditems[i]=0L;
                              rm->hiduses[i]=-1;
                              rm->hidcounts[i]=0;
                              rm->foundmask&=~mask;
                         }
                         /* the copy no longer lies in the room */
                         remove_logical_from_room(itm,rm->mapnum,
                                                  rm->roomnum);
                         return(itm);
                    }
               }
          }
     }
     return(NULL);
}

/*
Puts money into a player's account at a bank: the DEPOSIT command
(cmd_deposit, LJNCMDB).  The amount is in copper farthings; the player
must carry at least that value, in any mix of coins (check_currency()).
The coins are taken (deduct_currency(), which lists the coins handed over
after "You deposit") and added to the balance, unless the balance would
wrap past its 32-bit limit, in which case the bank refuses.  The
player's coins are then tidied and his record is saved.

Returns the amount deposited.  It is also returned when the bank refused
it (the money stays with the player then); 0 is returned when the player
has no record, no account at this bank, or not enough money.
*/
long EXPORT
deposit_gold(                      /* pay money into a bank account        */
long bank,                         /*   the bank's shop number             */
int unum,                          /*   channel of the player              */
long amount)                       /*   amount, in copper                  */
{
     long deposited;               /* amount paid in                       */
     struct player *plr;           /* the player                           */
     struct bankbook *bk;          /* his account here                     */

     deposited=0L;
     plr=get_player(unum);
     if (plr == NULL) {
          return(0L);
     }
     /* the player's account at this bank */
     bk=get_bankbook_data(plr->userid,bank);
     if (bk != NULL && check_currency(unum,0L,0L,0L,0L,amount)) {
          deposited=amount;
          prf(ANSI_CLRLINE ANSI_CYAN);
          /* refuse a deposit that would wrap the balance round */
          if (bk->balance+deposited > bk->balance) {
               prf("You deposit");
               /* take the coins; 1: list them in the message */
               deduct_currency(unum,0L,0L,0L,0L,deposited,1);
               prf(".\r");
               tell_user(unum);
               bk->balance+=deposited;
               bk->dirty=1;
          }
          else {
               prf("The bank cannot accept your deposit at this time.\r");
               tell_user(unum);
          }
          /* change the coins left to the fewest pieces, and save */
          cleanup_currency(unum);
          save_player(unum);
     }
     return(deposited);
}

/*
Takes money out of a player's account at a bank and puts it in his purse
as copper.  The withdraw command (cmd_withdraw, LJNCMDB) calls it with the
amount in copper.  Nothing happens, and nothing is shown, when the player
has no bankbook at this bank or the balance is smaller than the amount.
On success the player is told how much he took out, the purse is tidied
into larger coins (cleanup_currency()) and the character record is saved.
Returns the amount withdrawn, 0 when nothing was.
*/
long EXPORT
withdraw_gold(                     /* take money out of the bank           */
long bankbook,                     /*   the bank's shop number             */
int usrnum,                        /*   player withdrawing                 */
long amount)                       /*   amount in copper                   */
{
     long taken;                   /* amount taken out                     */
     struct player *plr;           /* the player                           */
     struct bankbook *bkb;         /* his account here                     */

     taken=0L;
     plr=get_player(usrnum);
     if (plr == NULL) {
          return(0L);
     }
     /* the player's account at this bank (the userid is its key) */
     bkb=get_bankbook_data(plr->userid,bankbook);
     /* only when he has an account here holding enough money */
     if (bkb != NULL && bkb->balance >= amount) {
          /* move the money from the account into the purse */
          taken=amount;
#ifdef GCWINNT
          plr->copper+=taken;
#else
          plr->copper+=amount;
#endif
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("You withdrew %s %s.\r",spr("%lu",taken),
              proper_currency_name(taken,0));
          tell_user(usrnum);
          bkb->balance-=taken;
          bkb->dirty=1;                /* write the bankbook back later    */
          /* change the copper into the largest coins, then save */
          cleanup_currency(usrnum);
          save_player(usrnum);
     }
     return(taken);
}

/*
Lends a player money from a bank.  The loan is secured with BBS credits:
for every unit of the amount (copper pieces; the money goes into the
copper purse) loancrdrate (10) credits are taken from the player's BBS
account with the kernel's odedcrd(), and repay_gold() gives them back.
Only a user who holds the key named by the LOANKEY option (loankey) may
borrow; note that the kernel's haskey() checks the current user (the one
whose command is being handled), not usrnum.  The money is added to the
purse and to the loan recorded in the player's bankbook.  Nothing in the
DLL calls it: the BORROW and REPAY commands (cmd_borrow and cmd_repay,
LJNCMDB 23:8972 and 23:8989) are empty stubs that only return 0, so the
loan code is never reached in this version.

The credit test asks only for amount credits, while amount*loancrdrate
are then deducted with "as much as he has" set (sic: a player with fewer
credits than the full collateral still gets the loan; the original
probably meant to test for amount*loancrdrate).

Returns the amount asked for whenever the player is allowed to borrow,
even when he did not have enough credits and nothing was lent (sic: a
caller cannot tell the two apart; the original probably meant to return
0 then).  Returns 0 when the player is not allowed to borrow.
*/
long EXPORT
borrow_gold(                       /* borrow money from the bank           */
long bankbook,                     /*   the bank's shop number             */
int usrnum,                        /*   player borrowing                   */
long amount)                       /*   amount in copper                   */
{
     long borrowed;                /* amount lent                          */
     struct player *plr;           /* the player                           */
     struct bankbook *bkb;         /* his account here                     */
#ifndef GCWINNT

#endif
     borrowed=0L;
     plr=get_player(usrnum);
     if (plr == NULL) {
          return(0L);
     }
     bkb=get_bankbook_data(plr->userid,bankbook);
     /*
     Make the module's message file current while the key is checked
     (put back with rstmbk() at the end).  Nothing in between reads a
     message from it, so this looks like a leftover (inferred).
     */
     setmbk(mudmb);
     if (bkb != NULL && haskey(loankey)) {
          borrowed=amount;
          /* does he have the credits (only amount, see above)? */
#ifdef GCWINNT
          if (otstcrd(usrnum,borrowed,1)) {
#else
          if (otstcrd(usrnum,amount,1)) {
#endif
               /* take the collateral: real credits, as much as he has */
               odedcrd(usrnum,borrowed*loancrdrate,1,1);
               prf("Your account has been charged %s credits as "
                   "collateral.\r",spr("%lu",borrowed*loancrdrate));
               tell_user(usrnum);
               /* hand over the money and record the debt */
               plr->copper+=borrowed;
               bkb->loan+=borrowed;
               bkb->dirty=1;           /* write the bankbook back later    */
               cleanup_currency(usrnum);
          }
          else {
               prf("You do not have sufficient credits to borrow that "
                   "amount!\r");
               tell_user(usrnum);
          }
     }
     else {
          prf("You are not allowed to borrow any money.\r");
          tell_user(usrnum);
     }
     rstmbk();
     return(borrowed);
}

/*
Pays back (part of) a bank loan.  The player must carry the amount, in
copper (check_currency()).  At most the money still owed is repaid; for
each unit repaid the loancrdrate (10) credits held as collateral by
borrow_gold() are given back to the player's BBS account (odedcrd() with
a negative amount).  Nothing in the DLL calls it (see borrow_gold()).

The whole amount asked for is taken from the purse even when it is more
than the loan (sic: the excess is lost; the original probably meant to
take only what was owed).  Returns the amount repaid, or 0 when the
player or the bankbook was not found or he did not carry the money.
*/
long EXPORT
repay_gold(                        /* repay a bank loan                    */
long bankbook,                     /*   the bank's shop number             */
int usrnum,                        /*   player repaying                    */
long amount)                       /*   amount in copper                   */
{
#ifdef GCWINNT
     long repaid=0L;                  /* amount repaid                        */
#else
     long repaid;                  /* amount repaid                        */
#endif
     struct player *plr;           /* the player                           */
     struct bankbook *bkb;         /* his account here                     */
#ifndef GCWINNT

#endif
     repaid=0L;
     plr=get_player(usrnum);
     if (plr == NULL) {
#ifdef GCWINNT
          return(0);
#else
          return(0L);
#endif
     }
     bkb=get_bankbook_data(plr->userid,bankbook);
     if (bkb == NULL) {
          return(0L);
     }
     /* the player must carry the amount (in copper) */
     if (check_currency(usrnum,0L,0L,0L,0L,amount)) {
          /* repay no more than is owed */
          repaid=(bkb->loan >= amount) ? amount : bkb->loan;
          /*
          Return the collateral credits: deducting a negative amount
          adds it.  Written 0L-x because the original subtracts from zero
          (xor/sub/sbb) rather than negating (neg/neg/sbb).
          */
          odedcrd(usrnum,0L-repaid*loancrdrate,1,1);
          prf("Your account has been given %s credits.\rThank you for "
              "repaying your loan.\r",spr("%lu",repaid*loancrdrate));
          tell_user(usrnum);
          /* take the money (the full amount, see above) quietly */
          deduct_currency(usrnum,0L,0L,0L,0L,amount,0);
          bkb->loan-=repaid;
          bkb->dirty=1;                /* write the bankbook back later    */
          cleanup_currency(usrnum);
     }
     return(repaid);
}

/*
Looks a word up in a NULL-terminated table of names and returns the index
of the first entry it matches.  With exact set the whole word must equal
the entry (kernel sameas(), case not counting); otherwise it may be an
abbreviation of any word of the entry (ljnsame()).  At most 1000 entries
are tried, as a guard against a table without its NULL end.  Used for
coin names, the share and get commands and similar lookups.  Returns -1
when nothing matches or either argument is NULL.
*/
int EXPORT
match_string(                      /* find a word in a table of names      */
char *str,                         /*   word typed by the player           */
char **table,                      /*   names, ended by a NULL entry       */
char exact)                        /*   1 = whole word, 0 = abbreviation   */
{
     int i,cnt;                    /* table index, entries tried           */

     i=0;
     cnt=0;
     /* nothing to look up, or nowhere to look */
#ifdef GCWINNT
     if (str == NULL || table == NULL) {
#else
     if (str == NULL) {
          return(-1);
     }
     if (table == NULL) {
#endif
          return(-1);
     }
     /* try each entry until the NULL end (or the 1000-entry guard) */
     while (table[i] != NULL && cnt < 1000) {
          cnt++;
          if (exact) {
               if (sameas(str,table[i])) {
                    return(i);
               }
          }
          else if (ljnsame(str,table[i])) {
               return(i);
          }
          i++;
     }
     return(-1);
}

/*
The pronoun for a player as the subject of a sentence, capitalised:
"She", "He", or "It" for a character whose sex is neither 'F' nor 'M'.
Used by the player description (display_user_desc, LJNDISP).  Returns
"He" when there is no such player.
*/
char *
get_subject_pronoun_cap(           /* "She", "He" or "It"                  */
int usrnum)                        /*   the player                         */
{
     struct player *plr;           /* the player                           */

     plr=get_player(usrnum);
     return((plr != NULL) ? ((plr->sex == 'F') ? "She"
                           : (plr->sex == 'M') ? "He" : "It") : "He");
}

/*
The pronoun for a player as the subject of a sentence: "she", "he" or
"it".  Used in combat and description messages.  Returns "He", with a
capital, when there is no such player (sic: the same fallback as the
capitalised version).
*/
char *
get_subject_pronoun(               /* "she", "he" or "it"                  */
int usrnum)                        /*   the player                         */
{
     struct player *plr;           /* the player                           */

     plr=get_player(usrnum);
     return((plr != NULL) ? ((plr->sex == 'F') ? "she"
                           : (plr->sex == 'M') ? "he" : "it") : "He");
}

/*
The pronoun for a player as the object of a sentence: "her", "him" or
"it".  Returns "He" when there is no such player (sic, as above).  Used
in the robbery messages of rob_user(), the FORGIVE and INVITE commands
(LJNCMDA), the player description (LJNDISP) and the prompt text
substitution (LJNPRMPT).
*/
char *
get_object_pronoun(                /* "her", "him" or "it"                 */
int usrnum)                        /*   the player                         */
{
     struct player *plr;           /* the player                           */

     plr=get_player(usrnum);
     return((plr != NULL) ? ((plr->sex == 'F') ? "her"
                           : (plr->sex == 'M') ? "him" : "it") : "He");
}

/*
The possessive pronoun for a player: "her", "his" or "its".  Used in
combat messages ("... swings his sword ...").  Returns "He" when there is
no such player (sic, as above).
*/
char *
get_possessive_pronoun(            /* "her", "his" or "its"                */
int usrnum)                        /*   the player                         */
{
     struct player *plr;           /* the player                           */

     plr=get_player(usrnum);
     return((plr != NULL) ? ((plr->sex == 'F') ? "her"
                           : (plr->sex == 'M') ? "his" : "its") : "He");
}

/*
Which way did a player leave a given room?  Every character remembers the
last NTRAIL (20) rooms he passed through, newest first (trailrooms[] and
trailmaps[]; [0] is the room he is in, inferred from the code below, which
starts at [1] and takes [i-1] as the next room).  If the given room is one
of them, the room he went to next is looked up among that room's exits.
The background code calls it for monsters (fast_update_monster, LJNBKGND;
inferred: a monster following the player's trail).

Returns the direction (DIR_xxx, the index of room.exits[]) of the exit he
took, or -1 when the player does not exist, is still in that room (only
the room number is compared here, not the map), never passed through it,
or no exit leads to where he went.
*/
int EXPORT
dir_player_travelling_coord(       /* way a player left a given room       */
int usrnum,                        /*   player whose trail is followed     */
long room,                         /*   room number to look for            */
long map)                          /*   its map number                     */
{
     int i,j;                      /* trail entry, exit direction          */
     struct player *plr;           /* the player                           */
     struct room *rm;              /* the room looked for                  */
#ifdef GCWINNT
     room=room;
     room=room;
     room=room;
#else

#endif
     plr=get_player(usrnum);
     if (plr == NULL) {
          return(-1);
     }
     /* still there: he has not left it */
#ifdef GCWINNT
     if (room == plr->room) {
#else
     if (plr->room == room) {
#endif
          return(-1);
     }
     /* look for the room in the trail, from the second newest entry on */
     for (i=1 ; i < NTRAIL ; i++) {
#ifdef GCWINNT
          if (room == plr->trailrooms[i] && plr->trailmaps[i] == map) {
#else
          if (plr->trailrooms[i] == room && plr->trailmaps[i] == map) {
#endif
               rm=get_room_data(room,map);
               if (rm != NULL) {
                    /* the exit that leads to the next room on his trail */
                    for (j=0 ; j < NDIRS ; j++) {
                         if (rm->exits[j] != 0L
                          && rm->exits[j] == plr->trailrooms[i-1]) {
                              return(j);
                         }
                    }
               }
          }
     }
     return(-1);
}

/*
Which way did one player go from the room another player is standing in?
The same search as dir_player_travelling_coord(), with the viewer's room
as the room to look for, except that remote-action exits (EXIT_REMOTE)
are not counted as the way he went.  Used by the background code for the
messages a character sees about players passing through
(fast_update_character, LJNBKGND).  Returns the direction (DIR_xxx), or
-1 when either player does not exist, both are in the same room, or the
traveller's trail does not lead out of the viewer's room.
*/
int EXPORT
direction_player_travelling(       /* way a player left the viewer's room  */
int traveller,                     /*   player whose trail is followed     */
int viewer)                        /*   player whose room is looked for    */
{
     int i,j;                      /* trail entry, exit direction          */
     struct player *plr;           /* the traveller                        */
     struct player *vplr;          /* the viewer                           */
     struct room *rm;              /* the viewer's room                    */
#ifdef GCWINNT
     plr=NULL;
     plr=NULL;
     vplr=NULL;
     vplr=NULL;
#else

#endif
     /* both players must exist */
     plr=get_player(traveller);
     vplr=get_player(viewer);
#ifdef GCWINNT
     if (plr == NULL || vplr == NULL) {
#else
     if (plr == NULL) {
#endif
          return(-1);
     }
#ifdef GCWINNT
     {
          /* in the same room: the traveller has not left it */
          if (plr->room == vplr->room) {
               return(-1);
          }
          /* look for the viewer's room in the traveller's trail */
          for (i=1 ; i < NTRAIL ; i++) {
               if (plr->trailrooms[i] == vplr->room
                && plr->trailmaps[i] == vplr->map) {
                    /* found: look at the exits of the viewer's room */
                    rm=get_room_data(vplr->room,vplr->map);
                    if (rm != NULL) {
                         /* the exit to his next room (trail entry i-1) ... */
                         for (j=0 ; j < NDIRS ; j++) {
                              if (rm->exits[j] != 0L
                               && rm->exits[j] == plr->trailrooms[i-1]) {
                                   /*
                                   ... unless it is a remote-action exit, which
                                   is not a way out of this room.  (Written as a
                                   switch: the compiled test loads the exit type
                                   into a register first, which an if statement
                                   does not do.)
                                   */
                                   switch (rm->exittypes[j]) {
                                   case EXIT_REMOTE:
                                        break;
                                   default:
                                        return(j);
                                   }
#else
     if (vplr == NULL) {
          return(-1);
     }
     /* in the same room: the traveller has not left it */
     if (plr->room == vplr->room) {
          return(-1);
     }
     /* look for the viewer's room in the traveller's trail */
     for (i=1 ; i < NTRAIL ; i++) {
          if (plr->trailrooms[i] == vplr->room
           && plr->trailmaps[i] == vplr->map) {
               /* found: look at the exits of the viewer's room */
               rm=get_room_data(vplr->room,vplr->map);
               if (rm != NULL) {
                    /* the exit to his next room (trail entry i-1) ... */
                    for (j=0 ; j < NDIRS ; j++) {
                         if (rm->exits[j] != 0L
                          && rm->exits[j] == plr->trailrooms[i-1]) {
                              /*
                              ... unless it is a remote-action exit, which
                              is not a way out of this room.  (Written as a
                              switch: the compiled test loads the exit type
                              into a register first, which an if statement
                              does not do.)
                              */
                              switch (rm->exittypes[j]) {
                              case EXIT_REMOTE:
                                   break;
                              default:
                                   return(j);
#endif
                              }
                         }
                    }
               }
          }
     }
     return(-1);
}

/*
The track command used on a player (cmd_track, LJNCMDA).  If the target
passed through the tracker's room recently (it is in the target's trail of
the last NTRAIL rooms), each exit of the room that leads to the room he
went to next gets a roll: with a chance of the tracker's tracking skill
in 100 the tracker sees "<name> went <direction> from here.".  When the
target was never there, or every roll fails, or either player does not
exist, the tracker is told that his tracking skills fail him.
*/
void EXPORT
track_player(                      /* track a player from this room        */
int target,                        /*   player being tracked               */
int usrnum)                        /*   player doing the tracking          */
{
     int i,j;                      /* trail entry, exit direction          */
     struct player *tplr;          /* the player tracked                   */
     struct player *plr;           /* the tracker                          */
     struct room *rm;              /* the tracker's room                   */
     char found;                   /* 1 = a direction was shown            */
#ifndef GCWINNT

#endif
     tplr=get_player(target);
     plr=get_player(usrnum);
     found=0;                      /* no direction shown yet               */
     /*
     No such player: the same refusal as below.  (It is written twice
     because the original's string order says the text came first at this
     spot; the compiler folds the two copies into one.)
     */
     if (tplr == NULL || plr == NULL) {
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("Your tracking skills fail you this time.\r");
          tell_user(usrnum);
          return;
     }
     /* look for the tracker's room in the target's trail */
     for (i=1 ; i < NTRAIL ; i++) {
#ifdef GCWINNT
          if (tplr->trailrooms[i] != plr->room) {
               continue;
          }
          if (tplr->trailmaps[i] == plr->map) {
#else
          if (tplr->trailrooms[i] == plr->room
           && tplr->trailmaps[i] == plr->map) {
#endif
               /* found: look at the exits of the tracker's room */
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL) {
                    /* every exit to the target's next room ... */
                    for (j=0 ; j < NDIRS ; j++) {
                         if (rm->exits[j] != 0L
                          && rm->exits[j] == tplr->trailrooms[i-1]
                          && genrdn(0,100) < plr->tracking) {
                              /* ... is found with a skill roll */
                              found=1;
                              prf("%s went %s from here.\r",
                                  tplr->firstname,dirnames[j]);
                              tell_user(usrnum);
                         }
                    }
               }
          }
     }
     /* at least one direction was found: done */
     if (found) {
          return;
     }
     /* none of the rolls succeeded: the tracking failed */
     prf(ANSI_CLRLINE ANSI_LTRED);
     prf("Your tracking skills fail you this time.\r");
     tell_user(usrnum);
}

/*
Which way did an active monster leave a given room?  The monster version
of dir_player_travelling_coord(): a monster remembers the last NAMTRAIL
(10) rooms it passed through (trail[], [0] = where it is now; room numbers
only, no maps).  Used by the background code for monsters that hunt other
monsters or follow a trail (medium_update_monster, do_monster_combat,
LJNBKGND).  Returns the direction (DIR_xxx) of the exit it took, or -1
when the monster does not exist, is still in that room, never passed
through it, or no exit leads on to its next room.
*/
int EXPORT
dir_monster_travelling_coord(      /* way a monster left a given room      */
long monster,                      /*   active monster number              */
long room,                         /*   room number to look for            */
long map)                          /*   its map number                     */
{
     int i,j;                      /* trail entry, exit direction          */
     struct actmon *mon;           /* the monster                          */
     struct room *rm;              /* the room looked for                  */

     mon=get_monster_data(monster);
     if (mon == NULL) {
          return(-1);
     }
     /* still there: it has not left it */
     if (mon->room == room) {
          return(-1);
     }
     /* look for the room in the trail (the room number only) */
     for (i=1 ; i < NAMTRAIL ; i++) {
          if (mon->trail[i] == room) {
               rm=get_room_data(room,map);
               if (rm != NULL) {
                    /* the exit that leads to its next room */
                    for (j=0 ; j < NDIRS ; j++) {
                         if (rm->exits[j] != 0L
                          && rm->exits[j] == mon->trail[i-1]) {
                              return(j);
                         }
                    }
               }
          }
     }
     return(-1);
}

/*
The track command used on a monster (cmd_track, LJNCMDA): the same as
track_player() with the monster's trail of NAMTRAIL (10) rooms, in which
only room numbers are compared (the map is not).  Each exit to the room
the monster went to next gets a roll against the tracking skill; on a
success the player sees "<monster> went <direction> from here.".
Otherwise he is told that his tracking skills fail him.
*/
void EXPORT
track_monster(                     /* track a monster from this room       */
unsigned monster,                  /*   active monster number              */
int usrnum)                        /*   player doing the tracking          */
{
     int i,j;                      /* trail entry, exit direction          */
     struct actmon *mon;           /* the monster tracked                  */
     struct player *plr;           /* the tracker                          */
     struct room *rm;              /* the tracker's room                   */
     char found;                   /* 1 = a direction was shown            */

     mon=get_monster_data(monster);
     plr=get_player(usrnum);
     found=0;
     /* no such monster or player: the refusal is written twice, as in
        track_player() */
     if (mon == NULL || plr == NULL) {
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("Your tracking skills fail you this time.\r");
          tell_user(usrnum);
          return;
     }
     /* look for the player's room in the monster's trail */
     for (i=1 ; i < NAMTRAIL ; i++) {
          if (mon->trail[i] == plr->room) {
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL) {
                    /* every exit to its next room ... */
                    for (j=0 ; j < NDIRS ; j++) {
                         if (rm->exits[j] != 0L
                          && rm->exits[j] == mon->trail[i-1]
                          && genrdn(0,100) < plr->tracking) {
                              /* ... is found with a skill roll */
                              found=1;
                              prf("%s went %s from here.\r",
                                  mon->name,dirnames[j]);
                              tell_user(usrnum);
                         }
                    }
               }
          }
     }
     if (found) {
          return;
     }
     prf(ANSI_CLRLINE ANSI_LTRED);
     prf("Your tracking skills fail you this time.\r");
     tell_user(usrnum);
}

/*
Takes a player out of his party.  His own member list is emptied and his
rank reset to 0; he is crossed off the member list of everyone he had
listed, and a member whose list becomes empty that way gets rank 0 too.
Finally every player in the game is checked once more and the player is
crossed off any member list that still names him.  Called when a player
leaves his group, for example by walking away from it (cmd_move, LJNCMDB),
and by stop_following().
*/
void EXPORT
remove_from_group(                 /* take a player out of his party       */
int usrnum)                        /*   the player leaving                 */
{
     struct player *plr,*mplr;     /* the leaver, a member                 */
     int i,j;                      /* member, list entry                   */
     char others;                  /* 1 = the member lists someone else    */

     plr=get_player(usrnum);
     if (plr == NULL) {
          return;
     }
     plr->rank=RANK_MIDDLE;
     /* go through his own member list */
     for (i=0 ; i < NGROUP ; i++) {
          if (plr->group[i] != -1) {
               mplr=get_player(plr->group[i]);
               if (mplr != NULL) {
                    /* cross him off this member's list, and see whether */
                    /* the member still has anyone else listed           */
                    others=0;
                    for (j=0 ; j < NGROUP ; j++) {
                         if (mplr->group[j] == usrnum) {
                              mplr->group[j]=-1;
                         }
                         else if (mplr->group[j] != -1) {
                              others=1;
                         }
                    }
                    /* a member left alone is no longer in a party */
                    if (!others) {
                         mplr->rank=RANK_MIDDLE;
                    }
               }
               plr->group[i]=-1;
          }
     }
     /* make sure no one else in the game still lists him */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               plr=get_player(i);
               if (plr != NULL) {
                    for (j=0 ; j < NGROUP ; j++) {
                         if (plr->group[j] == usrnum) {
                              plr->group[j]=-1;
                         }
                    }
               }
          }
     }
}

/*
Ends following.  With a follower given, that player stops following the
leader (if he really was following him): he leaves the party and is told
"You are no longer following <leader>.".  With follower -1 the leader
loses all his followers: everyone in the game who follows him leaves the
party and is told so (except the leader himself, if he was listed as his
own follower), and finally the leader is taken out of the party as well.
Called by the follow and lose commands, when a player dies or leaves, and
by spells that break a party up (LJNCMDA, LJNSPELL, LJNMONST).
*/
void EXPORT
stop_following(                    /* stop following a party leader        */
int leader,                        /*   player being followed              */
int follower)                      /*   player who stops, -1 = all of them */
{
     int i;                        /* channel number                       */
     struct player *plr;           /* the follower                         */

     if (follower != -1) {
          plr=get_player(follower);
          if (plr == NULL) {
               return;
          }
          /* he must actually be following this leader */
          if (plr->leader != leader) {
               return;
          }
          remove_from_group(follower);
          plr->leader=-1;              /* no longer following anyone       */
          prf(ANSI_CLRLINE ANSI_LTBLUE);
          prf("You are no longer following %s.\r",get_user_name(leader));
          prf_prompt(follower);
          tell_user(follower);
     }
     else {
          /* every player in the game who follows the leader */
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)) {
                    plr=get_player(i);
                    if (plr != NULL && plr->leader == leader) {
                         plr->leader=-1;
                         remove_from_group(i);
                         if (i != leader) {
                              prf(ANSI_CLRLINE ANSI_LTBLUE);
                              prf("You are no longer following %s.\r",
                                  get_user_name(leader));
                              prf_prompt(i);
                              tell_user(i);
                              clrprf();
                         }
                    }
               }
          }
          /* and the leader's party is gone */
          remove_from_group(leader);
     }
}

/*
Finds a player in the game by name.  With exact 0 the name may be an
abbreviation of the player's name (ljnsame()); every player it fits is
also offered to the "which one did you mean?" list
(add_multiple_option()), and a name that equals a player's name in full
ends the search at once.  With exact set only a full match (sameas())
counts.  Used wherever a command names another player (combat, gangs,
tell, give and many more).

Returns the player's user number, -1 when nobody matches (or name is
NULL), or -2 when the abbreviation fits more than one player and none
exactly; the caller then shows the list of choices.
*/
int EXPORT
get_user_number(                   /* find a player in the game by name    */
char *name,                        /*   name typed                         */
char exact)                        /*   1 = full name only                 */
{
     int i,found,cnt;              /* channel, result, candidates          */

     found=-1;
     cnt=0;
     if (name == NULL) {
#ifdef GCWINNT
          return(found);
#else
          return(-1);
#endif
     }
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               if ((!exact && ljnsame(name,get_user_name(i)))
                || sameas(name,get_user_name(i))) {
                    /* a candidate: offer it, remember it */
                    add_multiple_option(get_user_name(i));
                    cnt++;
                    found=i;
                    /* the full name: this is the one */
                    if (sameas(name,get_user_name(i))) {
                         clrprf();
                         return(found);
                    }
               }
          }
     }
     /* several abbreviations fit: ambiguous */
     if (cnt > 1) {
          found=-2;
     }
     else {
          clrprf();
     }
     return(found);
}

/*
Finds the player in the game whose BBS user-id is userid (whole id, case
not counting).  Used by the background polling code that cross-checks
item ownership (LJNUPDT).  Returns his user number, or -1 when he is not
in the game or userid is NULL.
*/
int EXPORT
get_user_number_from_id(           /* find a player in the game by user-id */
char *userid)                      /*   BBS user-id                        */
{
     int i,found;                  /* channel, result                      */
     struct player *plr;           /* the player on that channel           */

     found=-1;
     if (userid == NULL) {
#ifdef GCWINNT
          return(found);
#else
          return(-1);
#endif
     }
     for (i=0 ; i < nterms && found == -1 ; i++) {
          if (user_is_in_game(i)) {
               plr=get_player(i);
               if (plr != NULL && sameas(userid,plr->userid)) {
                    found=i;
               }
          }
     }
     return(found);
}

/*
Puts a player into another player's member list (the follow and invite
commands, cmd_follow and cmd_invite in LJNCMDA).

When member is not yet in the list and link_all is 0, he is written into
the first free slot.  When member is already in the list and link_all is
set, the whole party is linked together: every member gets this player
and every other member into his own list (recursive calls with link_all
0).  In that case the kernel's current user (usrnum, normally the one who
typed the command) is sent his pending output before each member is
handled.

Returns 1 after linking the party, otherwise 1 when member was added and
0 when he was not (the list is full, he was already in it, link_all was
set for a new member, the player does not exist, or a player was asked
to join himself).
*/
char EXPORT
add_to_group(                      /* add a member to a player's party     */
int unum,                          /*   player whose list is changed       */
int member,                        /*   player to add                      */
char link_all)                     /*   1 = link the whole party           */
{
     struct player *plr;           /* the player whose list changes        */
     int i,j;                      /* member list entries                  */
     char added,already;           /* 1 = added, 1 = was listed            */

     plr=get_player(unum);
     added=0;
     already=0;
#ifdef GCWINNT
     if (member == unum) {
          return(0);
     }
     if (plr == NULL) {
#else
     if (member == unum || plr == NULL) {
#endif
          return(0);
     }
     /* is he in the list already? */
     for (i=0 ; !already && i < NGROUP ; i++) {
          if (plr->group[i] == member) {
               already=1;
          }
     }
     /* a new member: put him in the first free slot */
     if (!already && !link_all) {
          for (i=0 ; !added && i < NGROUP ; i++) {
               if (plr->group[i] == -1) {
                    plr->group[i]=member;
                    added=1;
               }
          }
     }
     /* link the whole party: each member lists everyone else */
     if (already && link_all) {
          for (i=0 ; i < NGROUP ; i++) {
               tell_user(usrnum);      /* kernel's current user, not unum  */
               if (plr->group[i] != -1) {
                    add_to_group(plr->group[i],unum,0);
                    for (j=0 ; j < NGROUP ; j++) {
                         if (plr->group[j] != -1) {
                              add_to_group(plr->group[i],plr->group[j],0);
                         }
                    }
               }
          }
          return(1);
     }
     return(added);
}

/*
Moves a player to another rank of his party (the front, back and middle
commands, handle_commands in LJNCMDS).  Rank 1 is the front rank, 2 the
back rank and any other value the middle (stored as 0).

First the member list is tidied: members who have left the game are
crossed off, and the members still there are counted, with how many of
them stand in the front and in the back rank.  A player with no members
left is not in a party: he is told so and his rank is reset.

The front rank is always open.  The back rank is refused to a party
leader (a player who follows no one), to the last member of the front
rank, and when it would leave fewer members in the front than in the
back.  The middle is refused to the last member of the front or back rank
and to a party leader.  On success the other members (those of the same
party, judged by whom they follow) are told about the move, then the
player himself.
*/
void EXPORT
change_user_rank(                  /* move a player to another party rank  */
int usrnum,                        /*   the player                         */
int rank)                          /*   1 front, 2 back, other = middle    */
{
     struct player *plr,*mplr;     /* the player, a member                 */
     int cnt,front,back,i;         /* members, front, back, counter        */
#ifndef GCWINNT

#endif
     plr=get_player(usrnum);
     cnt=1;                        /* the player himself                   */
     front=0;
     back=0;
     if (plr == NULL) {
          return;
     }
     /* count the members still in the game, by rank; drop the others */
     for (i=0 ; i < NGROUP ; i++) {
          if (plr->group[i] != -1) {
               mplr=get_player(plr->group[i]);
               if (mplr != NULL && user_is_in_game(plr->group[i])) {
                    cnt++;
                    if (mplr->rank == RANK_FRONT) {
                         front++;
                    }
                    else if (mplr->rank == RANK_BACK) {
                         back++;
                    }
               }
               else {
                    plr->group[i]=-1;
               }
          }
     }
     /* nobody else left: not in a party */
     if (cnt < 2) {
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("You are not in a party at the present time.\r");
          tell_user(usrnum);
          plr->rank=RANK_MIDDLE;
          return;
     }
     if (rank == RANK_FRONT) {
          /* the front rank: always allowed */
          plr->rank=RANK_FRONT;
          prf(ANSI_CLRLINE);
          prf("%s just moved to the front rank in your group.\r",
              plr->firstname);
          /* tell the members of the same party (the test is explained at
             the back rank below) */
          for (i=0 ; i < NGROUP ; i++) {
               if (plr->group[i] != -1) {
                    mplr=get_player(plr->group[i]);
                    if (mplr == NULL
                     || ((mplr->leader == plr->leader
                       || mplr->leader == usrnum
                       || plr->leader == plr->group[i])
                      && (plr->leader != -1 || mplr->leader != -1))) {
                         tell_user(plr->group[i]);
                    }
               }
          }
          prf("You have moved to the front ranks of your group.\r");
#ifdef GCWINNT
          /* send the player his own message */
          tell_user(usrnum);
#endif
     }
     else if (rank == RANK_BACK) {
          /* the back rank */
          if (plr->leader == -1) {
               /* the leader (he follows no one) leads from the front */
               prf(ANSI_CLRLINE);
               prf("You may not enter the backrank of your own party.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (front == 0 && plr->rank == RANK_FRONT) {
               /* the front rank may not be left empty */
               prf(ANSI_CLRLINE);
               prf("You are the only one in the front rank.  You may not "
                   "leave.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (front < back) {
               /* at least as many in the front as in the back */
               prf(ANSI_CLRLINE);
               prf("There would not be enough people left in the frontrank "
                   "if you did that.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               plr->rank=RANK_BACK;
               prf(ANSI_CLRLINE);
               prf("%s just moved to the back rank in your group.\r",
                   plr->firstname);
               /*
               Tell each member of the same party: one who follows the
               same leader, follows this player, or is the player's
               leader, as long as one of the two follows someone.  A
               member whose record cannot be found is told as well.
               */
               for (i=0 ; i < NGROUP ; i++) {
                    if (plr->group[i] != -1) {
                         mplr=get_player(plr->group[i]);
                         if (mplr == NULL
                          || ((mplr->leader == plr->leader
                            || mplr->leader == usrnum
                            || plr->leader == plr->group[i])
                           && (plr->leader != -1 || mplr->leader != -1))) {
                              tell_user(plr->group[i]);
                         }
                    }
               }
               prf("You have moved to the back ranks of your group.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
     else {
          /* the middle */
          if (front == 0 && plr->rank == RANK_FRONT) {
               /* the front rank may not be left empty */
               prf(ANSI_CLRLINE);
               prf("You are the only one in the front rank.  You may not "
                   "leave.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (back == 0 && plr->rank == RANK_BACK) {
               /* nor the back rank */
               prf(ANSI_CLRLINE);
               prf("You are the only one in the back rank.  You may not "
                   "leave.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (plr->leader == -1) {
               /* the leader keeps his place */
               prf(ANSI_CLRLINE);
               prf("You may not leave your current rank in your own "
                   "party.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               plr->rank=RANK_MIDDLE;
               prf(ANSI_CLRLINE);
               prf("%s just moved to the middle of your group.\r",
                   plr->firstname);
               /* tell the members of the same party, as for the back rank */
               for (i=0 ; i < NGROUP ; i++) {
                    if (plr->group[i] != -1) {
                         mplr=get_player(plr->group[i]);
                         if (mplr == NULL
                          || ((mplr->leader == plr->leader
                            || mplr->leader == usrnum
                            || plr->leader == plr->group[i])
                           && (plr->leader != -1 || mplr->leader != -1))) {
                              tell_user(plr->group[i]);
                         }
                    }
               }
               prf("You have moved to the middle ranks of your group.\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
#ifndef GCWINNT
     /* send the player his own message */
     tell_user(usrnum);
#endif
}

/*
Makes a player wait before his next command: adds delay ticks to his
command delay (the command handlers check it with delay_done()).  The
kernel's input echo for his channel is switched off while he waits
(btuech(usrnum,0)).  Used after bashing, tracking, robbing, sneaking and
other commands that take time (LJNCMDA, LJNCMDB).
*/
void EXPORT
add_delay(                         /* make a player wait before acting     */
int usrnum,                        /*   the player                         */
char delay)                        /*   ticks to add                       */
{
     struct player *plr;           /* the player                           */

     plr=get_player(usrnum);
     if (plr != NULL) {
          btuech(usrnum,0);            /* no input echo while he waits     */
          plr->delay+=delay;
     }
}

/*
Has a player's command delay (add_delay()) run out?  Returns 1 when it has
(the delay is 0), 0 while he must still wait or when the player does not
exist.  Used by commands that may not be repeated while a delay runs
(bash, sneak, drag, hide).
*/
char EXPORT
delay_done(                        /* has the command delay run out?       */
int usrnum)                        /*   the player                         */
{
     struct player *plr;           /* the player                           */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(!plr->delay);
     }
     return(0);
}

/*
Builds the kai power cache at start-up (init__wccmmud, LJNGAME): the
numbers of all spells whose magery is Kai, in spell number order, so that
update_kai_powers() need not search the whole spell file.  The cache has
NKAICACHE (60) slots.  (sic) As soon as the last slot has been filled
an internal error "kai power cache too small" is reported, even when no
further Kai spell follows, and every later Kai spell overwrites that last
slot and reports the error again, so with more than 60 Kai spells only
the first 59 and the last one found are kept.
*/
void EXPORT
build_kai_power_cache(void)        /* list all Kai spells at start-up      */
{
     unsigned last,i;              /* last spell number, spell number      */
     int cnt;                      /* next free cache slot                 */
     struct spell *spl;            /* spell being checked                  */

     last=get_last_spell_number();
     cnt=0;
     /* empty the cache (the compiler makes this loop a rep stosw) */
     for (i=0 ; i < NKAICACHE ; i++) {
          kaicache[i]=0;
     }
     /* collect every Kai spell */
     for (i=0 ; i <= last ; i++) {
          spl=get_spell_data(i);
#ifdef GCWINNT
                    if (spl == NULL) {
                         continue;
                    }
                    if (spl->magery == MAGERY_KAI) {
#else
          if (spl != NULL && spl->magery == MAGERY_KAI) {
#endif
               kaicache[cnt]=i;
               cnt++;
               if (cnt >= NKAICACHE) {
                    /* full: stay on the last slot and report it */
                    cnt=NKAICACHE-1;
                    internal_error("kai power cache too small",-1);
               }
          }
     }
}

/*
Teaches a character every Kai power he has reached the level for: each
spell of the kai power cache whose level is at or below his is put into
his spell book (add_spell_to_spellbook()), and each one that was new to
him is announced under "You learn the following Kai abilities:".  Called
by train_level() for a character of a Kai class, before and after the
level is gained, so that powers reached by the new level are learned at
once.
*/
void EXPORT
update_kai_powers(                 /* teach a character his Kai powers     */
int usrnum)                        /*   the player                         */
{
     unsigned i;                   /* cache slot                           */
     struct spell *spl;            /* the Kai spell                        */
     char first;                   /* 1 = heading not shown yet            */
     struct player *plr;           /* the player                           */
#ifdef GCWINNT
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
     plr=NULL;
#else

#endif
     first=1;                      /* the heading is still to be shown     */
     plr=get_player(usrnum);
#ifdef GCWINNT
     if (plr != NULL) {
          for (i=0 ; i < NKAICACHE ; i++) {
               spl=get_spell_data(kaicache[i]);
               /* a Kai power of his level or below, new to his spell book */
               if (spl != NULL && spl->magery == MAGERY_KAI
                && spl->level <= plr->level
                && add_spell_to_spellbook(usrnum,spl->number)) {
                    /* the heading before the first one */
                    if (first) {
                         first=0;
                         prf(ANSI_CLRLINE ANSI_MAGENTA);
                         prf("You learn the following Kai abilities:\r");
                    }
                    prf(ANSI_FGCYAN);
                    prf("%s\r",spl->name);
                    tell_user(usrnum);
#else
     if (plr == NULL) {
          return;
     }
     for (i=0 ; i < NKAICACHE ; i++) {
          spl=get_spell_data(kaicache[i]);
          /* a Kai power of his level or below, new to his spell book */
          if (spl != NULL && spl->magery == MAGERY_KAI
           && spl->level <= plr->level
           && add_spell_to_spellbook(usrnum,spl->number)) {
               /* the heading before the first one */
               if (first) {
                    first=0;
                    prf(ANSI_CLRLINE ANSI_MAGENTA);
                    prf("You learn the following Kai abilities:\r");
#endif
               }
#ifndef GCWINNT
               prf(ANSI_FGCYAN);
               prf("%s\r",spl->name);
               tell_user(usrnum);
#endif
          }
     }
}

/*
Trains a character to his next level: the TRAIN command (cmd_train,
LJNCMDA 19:69C1).  The player must stand in a room that is a shop of the
"Training" type, the trainer must accept his class (or any class) and his
next level must lie within the trainer's level range.  A character at or
above the sysop's DEMOLVL option also needs the NODMOKEY key (inferred
purpose: sysops use this to make unregistered users pay before they can
go further).

When all of that holds, the experience the next level needs is worked out
with new_calc_exp_needed(); it is kept as two numbers, billions and the
remainder below a billion.  If the player has enough, he pays the fee
(level x 5 silver, plus the shop's markup) and gains the level: a new
title, character points (10 up to level 10, 15 up to level 20, then 5 more
for every further 10 levels), a few random hit points from his class's
hit-point dice, extra lives (trainlives, set to 5 at start-up; at most 9
in all), recalculated secondary stats and, for Kai classes, his new kai
powers.  A sysop with debugging turned on sees how the experience check
went.  Returns 1 when the character trained, 0 otherwise (the reason has
already been shown to the player).  buy_item() calls it too, for the
BUY command typed in a training hall with the word "training".
*/
char EXPORT
train_level(                       /* TRAIN: gain the next level           */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the trainee's character record       */
     struct class *cls;            /* his class                            */
     struct race *rac;             /* his race                             */
     struct room *rm;              /* the room he stands in                */
     struct shop *shp;             /* the trainer (a "Training" shop)      */
     unsigned long cost;           /* training fee, in silver              */
     struct bigexp *need;          /* experience the next level needs      */
     char ok;                      /* 1 = he has the experience            */
     char hpgain;                  /* random hit points gained             */
#ifndef GCWINNT

#endif
     plr=get_player(usrnum);
#ifdef GCWINNT
     if (plr != NULL) {
          cls=get_class_data(plr->class);
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL) {
               /*
               Training happens only in a shop room whose shop is a trainer.  The
               same refusal is written twice below; the compiler keeps one copy of
               the code and of the text.
               */
               if (rm->type != ROOM_SHOP) {
                    prf("You must be in an appropriate training room to train!\r");
                    /* every refusal ends here: send the message */
                    tell_user(usrnum);
#else
     if (plr == NULL) {
          return(0);
     }
     cls=get_class_data(plr->class);
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return(0);
     }
     /*
     Training happens only in a shop room whose shop is a trainer.  The
     same refusal is written twice below; the compiler keeps one copy of
     the code and of the text.
     */
     if (rm->type != ROOM_SHOP) {
          prf("You must be in an appropriate training room to train!\r");
     }
     else {
          shp=get_shop_data(rm->shopnum);
          if (shp == NULL) {
               return(0);
          }
          if (shp->type != SHOP_TRAINING) {
               prf("You must be in an appropriate training room to "
                   "train!\r");
          }
          /* a trainer may teach one class only (0 = every class) */
          else if (shp->trainclass > 0 && shp->trainclass != plr->class) {
               prf("This shop is not suitable for your training.\r");
          }
          else {
               /* bring a Kai class's powers up to date first */
               if (cls != NULL && cls->magery == MAGERY_KAI) {
                    update_kai_powers(usrnum);
               }
               /* the next level must lie in the trainer's level range */
               if (shp->minlevel > plr->level+1) {
                    prf("You have not progressed far enough to use the "
                        "training provided here.\r");
               }
               else if (shp->maxlevel < plr->level+1) {
                    prf("You have progressed too far to use the training "
                        "provided here.\r");
               }
               /*
               The sysop's level cap: from level DEMOLVL on, only users
               holding the NODMOKEY key may train further.
               */
               else if (plr->level >= demolvl && !haskey(nodmokey)) {
                    prf("You may not train any further.  Please contact "
                        "your sysop\r");
                    prf("for appropriate access so that you may continue "
                        "your training.\r");
#endif
               }
               else {
#ifdef GCWINNT
                    shp=get_shop_data(rm->shopnum);
                    if (shp != NULL) {
                         if (shp->type != SHOP_TRAINING) {
                              prf("You must be in an appropriate training room to "
                                  "train!\r");
                              tell_user(usrnum);
#else
                    rac=get_race_data(plr->race);
                    if (cls == NULL) {
                         return(0);
                    }
                    if (rac == NULL) {
                         return(0);
                    }
                    /*
                    Experience needed for the next level, scaled by the
                    class and race experience percentages.  The result is
                    an allocated pair (billions, remainder) that is freed
                    below.
                    */
                    need=new_calc_exp_needed(plr->level,cls->exp+rac->exp);
                    if (plr->expbil > need->expbil) {
                         /* more billions than needed: certainly enough */
                         if (uflags[usrnum].debug) {
                              prf(ANSI_NORMAL);
                              prf("NEW EXP : Player has required. More "
                                  "billions\r");
#endif
                         }
#ifdef GCWINNT
                         /* a trainer may teach one class only (0 = every class) */
                         else if (shp->trainclass > 0 && shp->trainclass != plr->class) {
                              prf("This shop is not suitable for your training.\r");
#else
                         ok=1;
                    }
                    else if (plr->exprem >= need->exprem
                          && plr->expbil == need->expbil) {
                         /* the same billions and at least the remainder */
                         if (uflags[usrnum].debug) {
                              prf(ANSI_NORMAL);
                              prf("NEW EXP : Player has required. More "
                                  "remainder\r");
                         }
                         ok=1;
                    }
                    else {
                         if (uflags[usrnum].debug) {
                              prf(ANSI_NORMAL);
                              prf("NEW EXP : Player does NOT have required "
                                  "exp.\r");
                         }
                         ok=0;
                    }
                    if (ok) {
                         int cp;           /* character points gained      */
                         int oldlives;     /* lives before the training    */

                         /*
                         The fee: level x 5 silver, plus the shop's
                         markup percentage.
                         */
                         cost=plr->level*5;
                         cost=cost*(shp->markup+100L)/100;
                         if (!check_currency(usrnum,0L,0L,0L,cost,0L)) {
                              prf("You do not have the money required for "
                                  "your training.\r");
#endif
                              tell_user(usrnum);
#ifndef GCWINNT
                              galfree(need);
                              return(0);
                         }
                         oldlives=plr->lives;
                         /* take the fee; deduct_currency() lists the coins */
                         prf("You hand over");
                         deduct_currency(usrnum,0L,0L,0L,cost,0L,1);
                         /* the new level and the title that goes with it */
                         plr->level++;
                         prf(" and you receive training to attain level "
                             "%d.\r",plr->level);
                         strcpy(plr->title,get_class_title(plr->class,
                                plr->level,plr->sex));
                         prf("You receive the following:\r");
                         /*
                         Character points: 10 up to level 10, 15 up to
                         level 20, then 5 more for every further 10 levels
                         (20 for levels 21-30, 25 for 31-40, ...).
                         */
                         if (plr->level <= 10) {
                              cp=10;
                         }
                         else if (plr->level <= 20) {
                              cp=15;
#endif
                         }
                         else {
#ifdef GCWINNT
                              /* bring a Kai class's powers up to date first */
                              if (cls != NULL && cls->magery == MAGERY_KAI) {
                                   update_kai_powers(usrnum);
                              }
                              /* the next level must lie in the trainer's level range */
                              if (shp->minlevel > plr->level+1) {
                                   prf("You have not progressed far enough to use the "
                                       "training provided here.\r");
                                   tell_user(usrnum);
                              }
                              else if (shp->maxlevel < plr->level+1) {
                                   prf("You have progressed too far to use the training "
                                       "provided here.\r");
                                   tell_user(usrnum);
                              }
                              /*
                              The sysop's level cap: from level DEMOLVL on, only users
                              holding the NODMOKEY key may train further.
                              */
                              else if (plr->level >= demolvl && !haskey(nodmokey)) {
                                   prf("You may not train any further.  Please contact "
                                       "your sysop\r");
                                   prf("for appropriate access so that you may continue "
                                       "your training.\r");
                                   tell_user(usrnum);
                              }
                              else {
                                   rac=get_race_data(plr->race);
                                   if (cls != NULL && rac != NULL) {
                                        /*
                                        Experience needed for the next level, scaled by the
                                        class and race experience percentages.  The result is
                                        an allocated pair (billions, remainder) that is freed
                                        below.
                                        */
                                        need=new_calc_exp_needed(plr->level,cls->exp+rac->exp);
                                        if (plr->expbil > need->expbil) {
                                             /* more billions than needed: certainly enough */
                                             if (uflags[usrnum].debug) {
                                                  prf(ANSI_NORMAL);
                                                  prf("NEW EXP : Player has required. More "
                                                      "billions\r");
                                             }
                                             ok=1;
                                        }
                                        else if (plr->exprem >= need->exprem
                               && plr->expbil == need->expbil) {
                                             /* the same billions and at least the remainder */
                                             if (uflags[usrnum].debug) {
                                                  prf(ANSI_NORMAL);
                                                  prf("NEW EXP : Player has required. More "
                                                      "remainder\r");
                                             }
                                             ok=1;
                                        }
                                        else {
                                             if (uflags[usrnum].debug) {
                                                  prf(ANSI_NORMAL);
                                                  prf("NEW EXP : Player does NOT have required "
                                                      "exp.\r");
                                             }
                                             ok=0;
                                        }
                                        if (ok) {
                                             int cp;           /* character points gained      */
                                             int oldlives;     /* lives before the training    */
                                             /*
                                             The fee: level x 5 silver, plus the shop's
                                             markup percentage.
                                             */
                                             cost=plr->level*5;
                                             cost=cost*(shp->markup+100L)/100;
                                             if (!check_currency(usrnum,0L,0L,0L,cost,0L)) {
                                                  prf("You do not have the money required for "
                                                      "your training.\r");
                                                  tell_user(usrnum);
                                                                                                    galfree(need);
                                                                                               }
                                                                                               else {
                                             oldlives=plr->lives;
                                             /* take the fee; deduct_currency() lists the coins */
                                             prf("You hand over");
                                             deduct_currency(usrnum,0L,0L,0L,cost,0L,1);
                                             /* the new level and the title that goes with it */
                                             plr->level++;
                                             prf(" and you receive training to attain level "
                                                 "%d.\r",plr->level);
                                             strcpy(plr->title,get_class_title(plr->class,
                                                    plr->level,plr->sex));
                                             prf("You receive the following:\r");
                                             /*
                                             Character points: 10 up to level 10, 15 up to
                                             level 20, then 5 more for every further 10 levels
                                             (20 for levels 21-30, 25 for 31-40, ...).
                                             */
                                             if (plr->level <= 10) {
                                                  cp=10;
                                             }
                                             else if (plr->level <= 20) {
                                                  cp=15;
                                             }
                                             else {
                                                  cp=((plr->level-1)/10-2)*5+20;
                                             }
                                             prf("%d additional character points\r",cp);
                                             plr->cp+=cp;
                                             plr->totalcp+=cp;
                                             /*
                                             Random hit points: 0 up to the class's hit points
                                             per level plus 1 (0 if that is negative), kept
                                             apart in randomhp, which calculate_secondary_
                                             stats() adds to the maximum.
                                             */
                                             hpgain=genrdn(0,cls->hplevel+1 < 0 ? 0
                                                             : cls->hplevel+1);
                                             if (hpgain > 0) {
                                                  plr->randomhp+=hpgain;
                                             }
                                             /* extra lives (trainlives, 5), up to MAXLIVES */
                                             plr->lives+=trainlives;
                                             if (plr->lives > MAXLIVES) {
                                                  plr->lives=MAXLIVES;
                                             }
                                             if (plr->lives != oldlives) {
                                                  prf("%d additional lives\r",
                                                      plr->lives-oldlives);
                                             }
                                             /*
                                             Recompute the stats that depend on the level
                                             (maximum hit points, mana, ...); mode 2 keeps his
                                             current hit points and mana instead of refilling
                                             them.  The title is set again afterwards.
                                             */
                                             calculate_secondary_stats(usrnum,2);
                                             strcpy(plr->title,get_class_title(plr->class,
                                                    plr->level,plr->sex));
                                             if (cls->magery == MAGERY_KAI) {
                                                  update_kai_powers(usrnum);
                                             }
                                             galfree(need);
                                                                                          return(1);
                                                                                          }
                                        }
                                        else {
                                             /*
                                             (sic) not enough experience: need is not freed on this
                                             path, so every failed TRAIN leaks its 8 bytes of heap.
                                             */
                                             prf(ANSI_CLRLINE);
                                             prf("You do not have the required experience to train "
                                                 "yet!\r");
                                                                                         tell_user(usrnum);
                                                                                         }
                                   }
                              }
#else
                              cp=((plr->level-1)/10-2)*5+20;
#endif
                         }
#ifndef GCWINNT
                         prf("%d additional character points\r",cp);
                         plr->cp+=cp;
                         plr->totalcp+=cp;
                         /*
                         Random hit points: 0 up to the class's hit points
                         per level plus 1 (0 if that is negative), kept
                         apart in randomhp, which calculate_secondary_
                         stats() adds to the maximum.
                         */
                         hpgain=genrdn(0,cls->hplevel+1 < 0 ? 0
                                         : cls->hplevel+1);
                         if (hpgain > 0) {
                              plr->randomhp+=hpgain;
                         }
                         /* extra lives (trainlives, 5), up to MAXLIVES */
                         plr->lives+=trainlives;
                         if (plr->lives > MAXLIVES) {
                              plr->lives=MAXLIVES;
                         }
                         if (plr->lives != oldlives) {
                              prf("%d additional lives\r",
                                  plr->lives-oldlives);
                         }
                         /*
                         Recompute the stats that depend on the level
                         (maximum hit points, mana, ...); mode 2 keeps his
                         current hit points and mana instead of refilling
                         them.  The title is set again afterwards.
                         */
                         calculate_secondary_stats(usrnum,2);
                         strcpy(plr->title,get_class_title(plr->class,
                                plr->level,plr->sex));
                         if (cls->magery == MAGERY_KAI) {
                              update_kai_powers(usrnum);
                         }
                         galfree(need);
                         return(1);
#endif
                    }
#ifndef GCWINNT
                    /*
                    (sic) not enough experience: need is not freed on this
                    path, so every failed TRAIN leaks its 8 bytes of heap.
                    */
                    prf(ANSI_CLRLINE);
                    prf("You do not have the required experience to train "
                        "yet!\r");
#endif
               }
          }
     }
#ifndef GCWINNT
     /* every refusal ends here: send the message */
     tell_user(usrnum);
#endif
     return(0);
}

/*
Returns the total value of the coins a character carries, in copper
farthings (the smallest coin), using the game's exchange rates.  Used by
the inventory and money displays (LJNDISP), the prompt's money field
(LJNPRMPT) and check_currency().  Returns 0 when the channel has no
character.
*/
long EXPORT
get_user_currency(                 /* all coins carried, in copper         */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usrnum);
     if (plr != NULL) {
          return(convert_currency(plr->runic,plr->platinum,plr->gold,
                                  plr->silver,plr->copper));
     }
     return(0L);
}

/*
Changes a character's small coins into larger ones wherever possible:
copper into runic coins, then platinum, gold and silver, then silver into
gold, gold into platinum and platinum into runic coins, so that he carries
the fewest coins for the same value.  Each step converts at most 5000
coins (a safety limit, inferred).  Called after money has changed
hands: by sell_item(), deposit_gold(), withdraw_gold(), borrow_gold() and
repay_gold().
*/
void EXPORT
cleanup_currency(                  /* change coins up into larger ones     */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the character                        */
#ifdef GCWINNT
     unsigned long cprunic;                 /* copper in one runic coin             */
#else
     long cprunic;                 /* copper in one runic coin             */
#endif
     long cpplat;                  /* copper in one platinum piece         */
     long cpgold;                  /* copper in one gold crown             */
     int i;                        /* coins converted in this step         */
#ifndef GCWINNT

#endif
     plr=get_player(usrnum);
     /* the value of each coin in copper, from the exchange rates */
     cpgold=silvpergold*copperpersilv;
#ifdef GCWINNT
     cpplat=goldperplat*cpgold;
     cprunic=platperrunic*cpplat;
#else
     cpplat=cpgold*goldperplat;
     cprunic=cpplat*platperrunic;
#endif
     if (plr == NULL) {
          return;
     }
     /* copper into runic coins, platinum, gold and silver, largest first */
     i=0;
#ifdef GCWINNT
     while (i < 5000 && cprunic <= plr->copper) {
#else
     while (i < 5000 && plr->copper >= cprunic) {
#endif
          i++;
          plr->copper-=cprunic;
          plr->runic++;
     }
     i=0;
#ifdef GCWINNT
     while (i < 5000 && cpplat <= plr->copper) {
#else
     while (i < 5000 && plr->copper >= cpplat) {
#endif
          i++;
          plr->copper-=cpplat;
          plr->platinum++;
     }
     i=0;
#ifdef GCWINNT
     while (i < 5000 && cpgold <= plr->copper) {
#else
     while (i < 5000 && plr->copper >= cpgold) {
#endif
          i++;
          plr->copper-=cpgold;
          plr->gold++;
     }
     i=0;
     while (i < 5000 && plr->copper >= copperpersilv) {
          i++;
          plr->copper-=copperpersilv;
          plr->silver++;
     }
     /* then each coin into the next larger one, step by step */
     i=0;
     while (i < 5000 && plr->silver >= silvpergold) {
          i++;
          plr->silver-=silvpergold;
          plr->gold++;
     }
     i=0;
     while (i < 5000 && plr->gold >= goldperplat) {
          i++;
          plr->gold-=goldperplat;
          plr->platinum++;
     }
     i=0;
     while (i < 5000 && plr->platinum >= platperrunic) {
          i++;
          plr->platinum-=platperrunic;
          plr->runic++;
     }
}

/*
Adds up an amount given in the five coin types and returns its value in
copper farthings, using the game's exchange rates (platperrunic,
goldperplat, silvpergold, copperpersilv: 100, 100, 10 and 10, set at
start-up by LJNGAME 3:1947-1977).  The coins are carried down one
type at a time: runic coins into platinum, platinum into gold, gold into
silver and silver into copper.

Each step guards against overflow of the 32-bit total: if a product came
out smaller than the coins it was made from it is replaced by that count,
and a sum that would wrap around is not added at all.  The result can
therefore be too small for absurdly large amounts, but never wraps to a
small number.  Used by check_currency(), deduct_currency(), buy_item(),
sell_item() and get_user_currency() here, and by the add-on interface
(retrieve_public_userinfo, LJNADDON).
*/
long EXPORT
convert_currency(                  /* value of an amount, in copper        */
unsigned long runic,               /*   runic (sysop-named) coins          */
unsigned long platinum,            /*   platinum pieces                    */
unsigned long gold,                /*   gold crowns                        */
unsigned long silver,              /*   silver nobles                      */
unsigned long copper)              /*   copper farthings                   */
{
     unsigned long tmp;            /* coins of one type, in the next one   */

     /* runic coins into platinum */
     tmp=runic*platperrunic;
     if (tmp < runic) {
          tmp=runic;
     }
     if (platinum+tmp >= platinum) {
          platinum+=tmp;
     }
     /* platinum into gold */
     tmp=platinum*goldperplat;
     if (tmp < platinum) {
          tmp=platinum;
     }
     if (gold+tmp >= gold) {
          gold+=tmp;
     }
     /* gold into silver */
     tmp=gold*silvpergold;
     if (tmp < gold) {
          tmp=gold;
     }
     if (silver+tmp >= silver) {
          silver+=tmp;
     }
     /* silver into copper */
     tmp=silver*copperpersilv;
     if (tmp < silver) {
          tmp=silver;
     }
     if (copper+tmp >= copper) {
          copper+=tmp;
     }
     return(copper);
}

/*
Can the character pay a price?  The price is given in the five coin
types; both it and the coins he carries are turned into copper
(convert_currency(), get_user_currency()), so any mix of coins can pay.
Returns 1 if he has at least that much, 0 if not (or if the channel has
no character).  Called before every purchase, training fee and other
charge; deduct_currency() then takes the money.
*/
char EXPORT
check_currency(                    /* can the character pay this price?    */
int usrnum,                        /*   user (channel) number              */
long runic,                        /*   price: runic coins                 */
long platinum,                     /*     platinum pieces                  */
long gold,                         /*     gold crowns                      */
long silver,                       /*     silver nobles                    */
long copper)                       /*     copper farthings                 */
{
     struct player *plr;           /* the character                        */
     unsigned long have;           /* his coins, in copper                 */
     unsigned long price;          /* the price, in copper                 */

     plr=get_player(usrnum);
     if (plr != NULL) {
          have=get_user_currency(usrnum);
          price=convert_currency(runic,platinum,gold,silver,copper);
          if (price <= have) {
               return(1);
          }
     }
     return(0);
}

/*
Takes a price from the coins a character carries.  The price is given in
the five coin types but is paid by value: it is turned into copper, then
paid with the largest coins first (runic, platinum, gold, silver, copper)
as long as a whole coin still fits into what is owed.  When something is
still owed but no coin he has left fits, one coin is broken into the next
smaller type: a silver noble into copper if he has one, otherwise a gold
crown into silver, a platinum piece into gold or a runic coin into
platinum.  Paying then goes on until nothing is owed.

With show set, the coins handed over are listed after whatever the caller
has already written ("You hand over" in train_level()), for example
" 2 gold crowns, 5 silver nobles", or " nothing".  Returns 1 when the
price was paid, 0 when the channel has no character or he cannot afford
it (check_currency()), in which case nothing is taken.  Called for every
payment: tolls in move_user(), BUY, training and bank deposits and
loan repayments here, and the SET command (LJNCMDA), price actions
(do_action_price, LJNSPEC) and the add-on interface (LJNADDON).
*/
char EXPORT
deduct_currency(                   /* pay a price from the coins carried   */
int usrnum,                        /*   user (channel) number              */
long runic,                        /*   price: runic coins                 */
long platinum,                     /*     platinum pieces                  */
long gold,                         /*     gold crowns                      */
long silver,                       /*     silver nobles                    */
long copper,                       /*     copper farthings                 */
char show)                         /*   1 = list the coins paid            */
{
     struct player *plr;           /* the payer                            */
     unsigned long amount;         /* still owed, in copper                */
#ifdef GCWINNT
     unsigned long cprunic;                 /* copper in one runic coin             */
     unsigned long cpplat;                  /* copper in one platinum piece         */
     unsigned cpgold;                  /* copper in one gold crown             */
#else
     long cprunic;                 /* copper in one runic coin             */
     long cpplat;                  /* copper in one platinum piece         */
     long cpgold;                  /* copper in one gold crown             */
#endif
     long nrunic;                  /* runic coins handed over              */
     long nplat;                   /* platinum pieces handed over          */
     long ngold;                   /* gold crowns handed over              */
     long nsilver;                 /* silver nobles handed over            */
     long ncopper;                 /* copper farthings handed over         */
     char any;                     /* 1 = a coin type is already listed    */
#ifndef GCWINNT

#endif
     plr=get_player(usrnum);
     nrunic=0L;
     nplat=0L;
     ngold=0L;
     nsilver=0L;
     ncopper=0L;
     if (plr != NULL && check_currency(usrnum,runic,platinum,gold,silver,
                                       copper) == 1) {
          /* what is owed, and the value of each coin, in copper */
          amount=convert_currency(runic,platinum,gold,silver,copper);
          cpgold=silvpergold*copperpersilv;
#ifdef GCWINNT
          cpplat=goldperplat*cpgold;
          cprunic=platperrunic*cpplat;
#else
          cpplat=cpgold*goldperplat;
          cprunic=cpplat*platperrunic;
#endif
          do {
               /* pay with whole coins, the largest first */
               while (amount >= cprunic && plr->runic > 0) {
                    amount-=cprunic;
                    plr->runic--;
                    nrunic++;
               }
               while (amount >= cpplat && plr->platinum > 0) {
                    amount-=cpplat;
                    plr->platinum--;
                    nplat++;
               }
               while (amount >= cpgold && plr->gold > 0) {
                    amount-=cpgold;
                    plr->gold--;
                    ngold++;
               }
               while (amount >= copperpersilv && plr->silver > 0) {
                    amount-=copperpersilv;
                    plr->silver--;
                    nsilver++;
               }
               while (amount >= 1 && plr->copper > 0) {
                    amount--;
                    plr->copper--;
                    ncopper++;
               }
               /*
               Still something owed, but no coin he has is small enough:
               break the smallest larger coin into the next type down and
               go round again.
               */
               if (amount > 0) {
                    if (plr->silver > 0) {
                         plr->copper+=copperpersilv;
                         plr->silver--;
                    }
                    else if (plr->gold > 0) {
                         plr->silver+=silvpergold;
                         plr->gold--;
                    }
                    else if (plr->platinum > 0) {
                         plr->gold+=goldperplat;
                         plr->platinum--;
                    }
                    else if (plr->runic > 0) {
                         plr->platinum+=platperrunic;
                         plr->runic--;
                    }
                    else {
                         /* nothing left at all (cannot happen after the
                            check above): give up rather than loop */
                         amount=0;
                    }
               }
          } while (amount > 0);
          /* list the coins handed over, separated by commas */
          if (show) {
               any=0;
               if (nrunic != 0) {
                    /* the fifth currency's name is the sysop's USRCURNM */
                    prf(" %s %s",l2as(nrunic),usrcurnm);
                    any=1;
               }
               if (nplat != 0) {
                    if (any) {
                         prf(",");
                    }
                    any=1;
                    prf(" %s %s",l2as(nplat),
                        proper_currency_name(nplat,CUR_PLATINUM));
               }
               if (ngold != 0) {
                    if (any) {
                         prf(",");
                    }
                    any=1;
                    prf(" %s %s",l2as(ngold),
                        proper_currency_name(ngold,CUR_GOLD));
               }
               if (nsilver != 0) {
                    if (any) {
                         prf(",");
                    }
                    any=1;
                    prf(" %s %s",l2as(nsilver),
                        proper_currency_name(nsilver,CUR_SILVER));
               }
               if (ncopper != 0) {
                    if (any) {
                         prf(",");
                    }
                    any=1;
                    prf(" %s %s",l2as(ncopper),
                        proper_currency_name(ncopper,CUR_COPPER));
               }
               if (!any) {
                    prf(" nothing");
               }
          }
          return(1);
     }
     return(0);
}

/*
Works out how much light there is where a character stands, and picks the
words that describe it.  The total is the room's own light level, plus
the "Alter User Light" ability of the character himself (light he gives
off, from items or spells), plus the personal light and the "Alter Room
Light" total of every player in the game who stands in the same room
(the character included).  That sum is capped at 900; any "Blinding
Light" the character is under is added after the cap, which is the only
way to reach the "You are blind!" level.

The description is one of lightdescs[]: below -200 "pitch black", below
-150 "very dark", below -100 "barely visible", below 0 "dimly lit", below
200 "Regular Light", below 900 "Daylight", otherwise "You are blind!".
Pass the user number, or -1 together with a character record (p).
Returns the light level, or 0 (leaving description alone) when there is
no character or his room cannot be loaded.  Called by can_see()
(LJNSUPP), the LIGHT command and combat (LJNCOMBT).
*/
int EXPORT
get_light_level(                   /* light level where a character stands */
int usrnum,                        /*   user number, or -1 to use p        */
struct player *p,                  /*   the character when usrnum is -1    */
char **description)                /*   receives the light's description   */
{
     /*
     Descriptions of the light levels (seg35:0212).  A static array, so
     its seven pointers lie among the initialised variables and its
     strings come at this function's place in the string section.
     */
     static char *lightdescs[7]={
          "pitch black","very dark","barely visible","dimly lit",
          "Regular Light","Daylight","You are blind!"
     };
     struct room *rm;              /* the character's room                 */
     int light;                    /* light level being added up           */
     int blinding;                 /* Blinding Light, added after the cap  */
     int i;                        /* channel being looked at              */
     struct player *vplr;          /* the player on that channel           */
     int blindval;                 /* Blinding Light value, from abilities */
     long roomnum;                 /* the character's room number          */
     long mapnum;                  /* and map                              */

     blinding=0;
     if (usrnum != -1) {
          p=get_player(usrnum);
     }
     if (p == NULL) {
          return(0);
     }
     roomnum=p->room;
     mapnum=p->map;
     rm=get_room_data(roomnum,mapnum);
     if (rm == NULL) {
          return(0);
     }
     /*
     The room's own light, plus the character's "Alter User Light"; the
     same call fetches his "Blinding Light" value into blindval.
     */
     light=rm->light;
     light+=get_user_ability_value(ABL_USERLIGHT,-1,p,ABL_BLINDINGLIGHT,
                                   &blindval);
     blinding+=blindval;
     /* every player in the same room adds his own light */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               vplr=get_player(i);
               if (vplr != NULL && vplr->room == roomnum
                && vplr->map == mapnum) {
                    light+=vplr->light+vplr->roomlight;
               }
          }
     }
     /* ordinary light stops at 900; blinding light goes beyond it */
     if (light >= 900) {
          light=900;
     }
     light+=blinding;
     /* the words for the result */
     if (light < -200) {
          *description=lightdescs[0];
     }
     else if (light < -150) {
          *description=lightdescs[1];
     }
     else if (light < -100) {
          *description=lightdescs[2];
     }
     else if (light < 0) {
          *description=lightdescs[3];
     }
     else if (light < 200) {
          *description=lightdescs[4];
     }
     else if (light < 900) {
          *description=lightdescs[5];
     }
     else {
          *description=lightdescs[6];
     }
     return(light);
}

/*
Works out a character's armour class and damage resistance for the status
display (show_status, LJNDISP).  The armour class adds up the "ac" of the
wielded weapon and of every worn item of the armour type, plus 10 times
the character's "Protective Shield" ability and 10 times his "Alter
Defence Value" ability; it never goes below 0.  The damage resistance
(stored through absorb) adds up the "dr" of the worn armour and his
"Alter Damage Resistance Value" ability.

A protective shield works less well over heavy armour: its value is
divided by 4 when any platemail is worn, by 3 for chainmail or scalemail,
and by 2 for leather armour.  Worn slots whose item no longer exists are
cleared on the way.  Returns the armour class, or 0 when p or absorb is
NULL.
*/
int EXPORT
get_armour_rating(                 /* armour class and damage resistance   */
struct player *p,                  /*   the character                      */
int *absorb)                       /*   receives the damage resistance     */
{
     struct item *itm;             /* weapon or worn item                  */
     int ac;                       /* armour class being added up          */
     int i;                        /* worn slot                            */
     char leather;                 /* 1 = wears leather armour             */
     char chain;                   /* 1 = wears chainmail                  */
     char scale;                   /* 1 = wears scalemail                  */
     char plate;                   /* 1 = wears platemail                  */
     int defval;                   /* Alter Defence Value, from abilities  */
     int shield;                   /* Protective Shield value              */

     leather=0;
     chain=0;
     scale=0;
     plate=0;
     /* (sic) absorb is written before it is checked for NULL below */
     *absorb=0;
     if (p == NULL || absorb == NULL) {
          return(0);
     }
     /* the wielded weapon's armour class counts too */
     ac=0;
     if (p->weapon != 0L) {
          itm=get_item_data(p->weapon);
          if (itm != NULL) {
               ac=itm->ac+ac;
          }
     }
     /* every worn item of the armour type */
     for (i=0 ; i < NWORN ; i++) {
          if (p->worn[i] != 0L) {
               itm=get_item_data(p->worn[i]);
               if (itm != NULL && itm->type == ITEM_ARMOUR) {
                    ac=itm->ac+ac;
                    *absorb=itm->dr+*absorb;
                    /* note the heavy armour types, for the shield below */
                    switch (itm->armtype) {
                    /*
                    default comes first in the original: the compiler
                    lays the cases out in source order, and this order
                    gives the original's code.
                    */
                    default:
                         break;
                    case ARM_SOFTLEATHER:
                    case ARM_SOFTSTUDDED:
                    case ARM_RIGIDLEATHER:
                    case ARM_RIGIDSTUDDED:
                         leather=1;
                         break;
                    case ARM_CHAINMAIL:
                         chain=1;
                         break;
                    case ARM_SCALEMAIL:
                         scale=1;
                         break;
                    case ARM_PLATEMAIL:
                         plate=1;
                         break;
                    }
               }
               else if (itm == NULL) {
                    /* the item no longer exists: clear the slot */
                    p->worn[i]=0L;
               }
          }
     }
     /* Protective Shield, weakened by heavy armour, 10 AC per point */
     shield=get_user_ability_value(ABL_SHIELD,-1,p,0,NULL);
     if (shield != 0) {
          if (plate) {
               shield/=4;
          }
          else if (chain || scale) {
               shield/=3;
          }
          else if (leather) {
               shield/=2;
          }
          ac+=shield*10;
     }
     /*
     "Alter Damage Resistance Value" adds to the damage resistance; the
     same call fetches "Alter Defence Value", worth 10 AC per point.
     */
     *absorb+=get_user_ability_value(ABL_DAMAGERESIST,-1,p,ABL_DEFENCE,
                                     &defval);
     ac+=defval*10;
     if (ac < 0) {
          ac=0;
     }
     return(ac);
}

/*
Returns the weight of the coins a character carries: three coins of any
type weigh one unit (each type is counted separately, so up to two coins
of each type weigh nothing).  Pass the user number, or -1 together with a
character record.  Returns 0 when there is no character.  Used wherever
the carried weight matters (GET, GIVE, the inventory display, and
get_encumbrance_percent()).
*/
long EXPORT
get_coin_weight(                   /* weight of the coins carried          */
int usrnum,                        /*   user number, or -1 to use p        */
struct player *p)                  /*   the character when usrnum is -1    */
{
     if (usrnum != -1) {
          p=get_player(usrnum);
     }
     if (p != NULL) {
          return(p->runic/3+p->platinum/3+p->gold/3+p->silver/3+p->copper/3);
     }
     return(0L);
}

/*
Returns the most weight a character can carry: his carrying capacity
(maxwgt, set from his strength by calculate_secondary_stats()), raised
or lowered by his "Alter Encumbrance" ability as a percentage.  Pass the
user number, or -1 together with a character record.  Without a
character the default is 800.  Never returns 0 (it returns 1 instead),
because callers divide by it.
*/
long EXPORT
get_max_weight(                    /* most weight a character can carry    */
int usrnum,                        /*   user number, or -1 to use p        */
struct player *p)                  /*   the character when usrnum is -1    */
{
     long pct;                     /* Alter Encumbrance, in percent        */
     long maxw;                    /* the carrying capacity                */

     maxw=800L;
     if (usrnum != -1) {
          p=get_player(usrnum);
     }
     if (p != NULL) {
          pct=get_user_ability_value(ABL_ENCUMBRANCE,-1,p,0,NULL);
          maxw=(unsigned)p->maxwgt;               /* zero-extended, 2:DB54 */
          if (pct != 0) {
               maxw=maxw*(pct+100)/100;
          }
     }
     if (maxw != 0) {
          return(maxw);
     }
     return(1L);
}

/*
Works out how heavily a character is loaded: the weight of what he carries
plus his coins, as a percentage of what he can carry.  The result is also
stored in the character's record (encumpct), where combat and the
inventory display read it.  Pass the user number, or -1 together with a
character record.  Returns 100 when there is no character.  Called by
move_user() (a player over 100% cannot move) and by the commands that
change what a player carries or fights (GET, DROP, MOVE, attacks,
LJNCMDA, LJNCMDB, LJNCOMBT), the inventory display (LJNDISP) and
update_weight_carried() (LJNMISC5).
*/
int EXPORT
get_encumbrance_percent(           /* load carried, percent of the maximum */
int usrnum,                        /*   user number, or -1 to use p        */
struct player *p)                  /*   the character when usrnum is -1    */
{
     if (usrnum != -1) {
          p=get_player(usrnum);
     }
     if (p != NULL) {
          p->encumpct=(int)((p->wgt+get_coin_weight(-1,p))*100
                            /get_max_weight(-1,p));
          return(p->encumpct);
     }
     return(100);
}

/*
The ROB command against another player (cmd_rob, LJNCMDA 19:1B50).  The
robber is the current player (usrnum); target is the victim's channel
and what is what the robber typed after the name: a currency ("gold"),
an item, or nothing for a random grab.

Robbing is refused for a character bound to the lawful way of life, for
robbing oneself, outside the player-versus-player level range (sysops in
debug mode excepted), in a protected room and in a Colliseum when arena
fights are safe.  Otherwise a d100 roll is set against the robber's
thievery skill:
  - roll above thievery+10: the victim notices ("You bump ..."), both
    are told, and evil points are charged;
  - roll above thievery: the attempt simply fails;
  - otherwise the robber takes coins of one currency (up to all the
    victim carries of it) or one item, if the item may be stolen and is
    not the victim's last copy of something worn or wielded.
Each attempt charges evil points through add_evil_points(), which can
stop the robbery itself (it then has told the player why).
*/
void EXPORT
rob_user(                          /* the ROB command against a player     */
int target,                        /*   channel of the victim              */
char *what)                        /*   currency or item named, or NULL    */
{
     struct player *plr,*tplr;     /* the robber, the victim               */
     struct room *rm;              /* the robber's room                    */
     struct item *itm;             /* the item picked                      */
     char found,iscash,slot;       /* item picked, coins picked, slot      */
     int charges,i,words,count,curtype;
     unsigned long amount;         /* coins taken                          */
     int cnt;                      /* copies of the item he carries        */

     /* the robber and the victim */
     plr=get_player(usrnum);
     tplr=get_player(target);
     found=0;                      /* an item was picked to steal          */
     iscash=0;                     /* coins were picked to steal           */
     if (plr == NULL) {
          return;
     }
     if (tplr == NULL) {
          return;
     }
     /*
     A character forced lawful (lawful == LAWFUL_FORCED, while the sysop
     has the lawful option enabled), or one with the evil-act warning
     turned on, may not rob anyone.
     */
     if ((plr->lawful == LAWFUL_FORCED && enablawf)
      || (plr->settings&PS_EVILWARN)) {
          prf("You have chosen a way of life which prevents this action.\r");
          tell_user(usrnum);
          return;
     }
     if (usrnum == target) {
          prf("Why would you want to rob yourself?\r");
          tell_user(usrnum);
          return;
     }
     /* the room the robber is standing in */
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return;
     }
     /* outside the player-versus-player level range only a debugging sysop
        may rob */
     if (!pvp_level_range_ok(plr,tplr,usrnum,target)
      && uflags[usrnum].debug == 0) {
          prf("Such an action would result in a very unbalanced game.\r");
          tell_user(usrnum);
          return;
     }
     /* no robbing in a protected room, or in the Colliseum while arena
        fights are safe */
     if ((rm->flags&RF_PROTECTED)
      || (rm->type == ROOM_COLLISEUM && arenasafe)) {
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("You are overcome with a feeling of guilt and return your hands "
              "to your own pockets\r");
          tell_user(usrnum);
          return;
     }
     /* the skill roll: i holds a d100 result here */
     i=genrdn(1,100);
     if (plr->thievery+10 < i) {
          /* a clumsy attempt: the victim feels it.  Evil points first; they
             may stop everything */
          if (add_evil_points(usrnum,target,1,11,KIND_ROBBERY)) {
               return;
          }
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("You bump %s as you try to rob %s.\r",tplr->firstname,
              get_object_pronoun(target));
          tell_user(usrnum);
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("%s bumps you as %s tries to rob you!\r",plr->firstname,
              get_subject_pronoun(usrnum));
          prf_prompt(target);
          tell_user(target);
          return;
     }
     if (plr->thievery < i) {
          /* a plain failure, unnoticed by the victim */
          if (add_evil_points(usrnum,target,1,11,KIND_NOSTAR)) {
               return;
          }
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("Your skills fail as you try to rob %s.\r",tplr->firstname);
          tell_user(usrnum);
          return;
     }
     /* the roll succeeded; it still costs evil points */
     if (add_evil_points(usrnum,target,1,11,KIND_NOSTAR)) {
          return;
     }
     if (what != NULL) {
          /* the robber named something: a currency, or else an item */
          curtype=match_string(what,currnames,0);
          if (curtype != -1) {
               iscash=1;
          }
          else {
               /* look the name up among the victim's unused items only */
               count=0;
               itm=find_item_in_inventory(target,what,&charges,&words,&slot,
                                          &count,SRCH_UNWORN);
               terminate_multiple_matches(1);    /* drop the extra matches */
               if (itm != NULL) {
                    found=1;
               }
          }
     }
     else {
          /* nothing named: half the time coins of a random currency ... */
          if (genrdn(1,100) < 50) {
               iscash=1;
               curtype=genrdn(CUR_COPPER,CUR_RUNIC);
          }
          else {
               /*
               ... otherwise an item.  Each filled inventory slot is picked
               with a 50% chance, so the last slot picked wins.  (sic) The
               pick only stands when the item HAS the "Loyal Item" ability;
               the reverse (loyal items cannot be stolen) was probably meant
               (inferred).
               */
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (tplr->items[i] != 0L && genrdn(1,100) < 50) {
                         itm=get_item_data(tplr->items[i]);
                         found=1;
                         if (!item_has_ability(ABL_LOYALITEM,0L,itm)) {
                              found=0;
                         }
                    }
               }
               /* no item picked: try the key ring the same way */
               if (!found) {
                    for (i=0 ; i < NKEYS ; i++) {
                         if (tplr->keys[i] != 0L && genrdn(1,100) < 50) {
                              itm=get_item_data(tplr->keys[i]);
                              found=1;
                         }
                    }
               }
          }
     }
     if (iscash) {
          /*
          Coins: take a random amount, from none to all the victim carries
          of that currency (genrdn() takes ints, so the low word of the
          purse is used, and a negative one counts as 0).  Taking none is
          a failure.
          */
          switch (curtype) {
          case CUR_COPPER:                             /* copper farthings */
               amount=genrdn(0,(int)tplr->copper < 0 ? 0 : (int)tplr->copper);
               /* nothing taken: the attempt fails */
               if (amount == 0L) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your skills fail as you try to rob %s.\r",
                        tplr->firstname);
                    tell_user(usrnum);
               }
               else {
                    /* move the coins from victim to robber */
                    tplr->copper-=amount;
                    plr->copper+=amount;
               }
               break;
          case CUR_SILVER:                                /* silver nobles */
               amount=genrdn(0,(int)tplr->silver < 0 ? 0 : (int)tplr->silver);
               /* nothing taken: the attempt fails */
               if (amount == 0L) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your skills fail as you try to rob %s.\r",
                        tplr->firstname);
                    tell_user(usrnum);
               }
               else {
                    /* move the coins from victim to robber */
                    tplr->silver-=amount;
                    plr->silver+=amount;
               }
               break;
          case CUR_GOLD:                                    /* gold crowns */
               amount=genrdn(0,(int)tplr->gold < 0 ? 0 : (int)tplr->gold);
               /* nothing taken: the attempt fails */
               if (amount == 0L) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your skills fail as you try to rob %s.\r",
                        tplr->firstname);
                    tell_user(usrnum);
               }
               else {
                    /* move the coins from victim to robber */
                    tplr->gold-=amount;
                    plr->gold+=amount;
               }
               break;
          case CUR_PLATINUM:                            /* platinum pieces */
               amount=genrdn(0,(int)tplr->platinum < 0 ? 0
                                                      : (int)tplr->platinum);
               /* nothing taken: the attempt fails */
               if (amount == 0L) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your skills fail as you try to rob %s.\r",
                        tplr->firstname);
                    tell_user(usrnum);
               }
               else {
                    /* move the coins from victim to robber */
                    tplr->platinum-=amount;
                    plr->platinum+=amount;
               }
               break;
          case CUR_RUNIC:                            /* the fifth currency */
               amount=genrdn(0,(int)tplr->runic < 0 ? 0 : (int)tplr->runic);
               /* nothing taken: the attempt fails */
               if (amount == 0L) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your skills fail as you try to rob %s.\r",
                        tplr->firstname);
                    tell_user(usrnum);
               }
               else {
                    /* move the coins from victim to robber */
                    tplr->runic-=amount;
                    plr->runic+=amount;
               }
               break;
          default:                                     /* no such currency */
               amount=0L;
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("Your skills fail as you try to rob %s.\r",tplr->firstname);
               tell_user(usrnum);
               break;
          }
          /* tell the robber what he got */
          if (amount > 0L) {
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("You stole %s %s from %s.\r",spr("%lu",amount),
                   proper_currency_name(amount,curtype),tplr->firstname);
               tell_user(usrnum);
          }
          return;
     }
     /* an item: only one marked as robable can be taken */
#ifdef GCWINNT
     if (found) {
          if (itm->robable) {
               /* how many of this item does the victim carry (pack and keys)? */
               cnt=0;
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (tplr->items[i] == itm->number) {
                         cnt++;
                    }
               }
               /* and on his key ring */
               for (i=0 ; i < NKEYS ; i++) {
                    if (tplr->keys[i] == itm->number) {
                         cnt++;
                    }
               }
               /* the only copy may not be taken while it is worn or wielded */
               if (cnt == 1) {
                    for (i=0 ; i < NWORN ; i++) {
                         if (tplr->worn[i] == itm->number) {
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("Your skills fail as you try to rob %s.\r",
                              tplr->firstname);
                              tell_user(usrnum);
                              return;
                         }
                    }
                    if (itm->number == tplr->weapon) {
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("Your skills fail as you try to rob %s.\r",
                         tplr->firstname);
                         tell_user(usrnum);
                         return;
                    }
               }
               /* move it over; if the robber cannot carry it, give it back */
               remove_item_from_inventory(target,itm->number,&charges,NULL);
               if (add_item_to_inventory(usrnum,0L,charges,itm)) {
                    prf(ANSI_CLRLINE);
                    prf("You successfully stole %s from %s.\r",itm->name,
                        tplr->firstname);
                    tell_user(usrnum);
               }
               else {
                    add_item_to_inventory(target,0L,charges,itm);
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your skills fail as you try to rob %s.\r",
                    tplr->firstname);
                    tell_user(usrnum);
#else
     if (found && itm->robable) {
          /* how many of this item does the victim carry (pack and keys)? */
          cnt=0;
          for (i=0 ; i < NINVITEMS ; i++) {
               if (tplr->items[i] == itm->number) {
                    cnt++;
#endif
               }
          }
#ifdef GCWINNT
          else {
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("Your skills fail as you try to rob %s.\r",
               tplr->firstname);
               tell_user(usrnum);
#else
          /* and on his key ring */
          for (i=0 ; i < NKEYS ; i++) {
               if (tplr->keys[i] == itm->number) {
                    cnt++;
               }
#endif
          }
#ifndef GCWINNT
          /* the only copy may not be taken while it is worn or wielded */
          if (cnt == 1) {
               for (i=0 ; i < NWORN ; i++) {
                    if (tplr->worn[i] == itm->number) {
                         goto failed;
                    }
               }
               if (itm->number == tplr->weapon) {
                    goto failed;
               }
          }
          /* move it over; if the robber cannot carry it, give it back */
          remove_item_from_inventory(target,itm->number,&charges,NULL);
          if (add_item_to_inventory(usrnum,0L,charges,itm)) {
               prf(ANSI_CLRLINE);
               prf("You successfully stole %s from %s.\r",itm->name,
                   tplr->firstname);
               tell_user(usrnum);
               return;
          }
          /* too heavy for the robber: back to the victim */
          add_item_to_inventory(target,0L,charges,itm);
#endif
     }
#ifdef GCWINNT
     else {
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("Your skills fail as you try to rob %s.\r",tplr->firstname);
          tell_user(usrnum);
     }
#else
/* every failed item attempt ends here */
failed:
     prf(ANSI_CLRLINE ANSI_LTRED);
     prf("Your skills fail as you try to rob %s.\r",tplr->firstname);
     tell_user(usrnum);
#endif
}

/*
The ROB command against a monster (cmd_rob, LJNCMDA 19:1B86).  Robbing
monsters was never implemented: the function only looks up the robber
and the monster, and when both exist and something was named, tells a
character forced lawful that his way of life prevents it.  In every
other case it does nothing at all.
*/
void EXPORT
rob_monster(                       /* the ROB command against a monster    */
unsigned monster,                  /*   active monster number              */
char *what)                        /*   what the robber named              */
{
     struct player *plr;           /* the robber                           */
     struct actmon *mon;           /* the monster                          */

     plr=get_player(usrnum);
     mon=get_monster_data(monster);
     /* the only reaction: refuse a forced-lawful character */
     if (plr != NULL && mon != NULL && what != NULL
      && plr->lawful == LAWFUL_FORCED && enablawf) {
          prf("You have chosen a way of life which prevents this action.\r");
          tell_user(usrnum);
     }
}

/*
Decides whether a character may use (wear, wield, read) an item.  The
shop list (display_shop_items, LJNDISP), OPEN, WEAR, READ and the other
item commands call it.  Returns 1 when he may, 0 when he may not.  The
tests, in order:
  - item type 11 may only be used by classes 1, 2, 3, 4 and 9;
  - the item's alignment abilities against the character's legal level
    (get_legal_level(): 0 Neutral, 1 Seedy, 2-5 Outlaw to FIEND,
    6 Good, 7 Saint): good characters may not use Evil, Not Good or
    Neutral items, neutral and seedy ones Evil or Good items, and evil
    ones Good, Not Evil or Neutral items;
  - the item's class list and race list (all zero means anyone);
  - a character with Anti Magic may not use Magical items;
  - the item's minimum and maximum level abilities.
An item whose class or race list names the character is then allowed
outright.  Otherwise weapons are checked against the class's weapon
types, armour against the class's armour type (and one-handed weapon
classes may not use off-hand items), and "Class Item Inclusion" can
still allow an item.  A scroll is finally only usable when its linked
spell is (user_can_use_spell(), whose verdict decides).
It clears toopowerful, which user_can_use_spell() sets.
*/
char EXPORT
user_can_use(                      /* may this character use this item?    */
struct player *p,                  /*   the character                      */
struct item *item)                 /*   the item                           */
{
#ifdef GCWINNT
     int classes[]={1,2,3,4,9};   /* classes allowed items of type 11     */
#else
     int classes[5]={1,2,3,4,9};   /* classes allowed items of type 11     */
#endif
     struct class *cls;            /* his class                            */
     char ok;                      /* verdict for weapons and armour       */
     int i,classok;                /* counter, 1 = class may use type 11   */
     char restricted,match,named;  /* list in use, hit, named in a list    */
     long itemnum;                 /* item number, to reload the record    */
     struct spell *spl;            /* the scroll's spell                   */
#ifndef GCWINNT

#endif
     classok=0;
     named=0;                      /* class or race list names him         */
     toopowerful=0;
#ifdef GCWINNT
     if (p == NULL || item == NULL) {
#else
     if (p == NULL) {
          return(0);
     }
     if (item == NULL) {
#endif
          return(0);
     }
     /* the character's class record */
     cls=get_class_data(p->class);
     if (cls == NULL) {
          return(0);
     }
     itemnum=item->number;                    /* kept to reload the record */
     /* item type 11 is for a fixed set of classes only */
     if (item->type == 11) {
          for (i=0 ; i < 5 ; i++) {
               if (classes[i] == p->class) {
                    classok=1;
               }
          }
     }
     if (item->type == 11 && classok == 0) {
          return(0);
     }
     /* alignment restrictions, by the character's legal level */
     switch (get_legal_level(p->evil)) {
     case LEGAL_GOOD:
     case LEGAL_SAINT:
#ifdef GCWINNT
          if (item_has_ability(ABL_EVIL,0L,item)
           || item_has_ability(ABL_NOTGOOD,0L,item)
           || item_has_ability(ABL_NEUTRAL,0L,item)) {
#else
          /* good characters: no Evil, Not Good or Neutral items */
          if (item_has_ability(ABL_EVIL,0L,item)) {
               return(0);
          }
          if (item_has_ability(ABL_NOTGOOD,0L,item)) {
               return(0);
          }
          if (item_has_ability(ABL_NEUTRAL,0L,item)) {
#endif
               return(0);
          }
          break;
     case LEGAL_NEUTRAL:
     case LEGAL_SEEDY:
#ifdef GCWINNT
          if (item_has_ability(ABL_EVIL,0L,item)
           || item_has_ability(ABL_GOOD,0L,item)) {
#else
          /* neutral and seedy characters: no Evil or Good items */
          if (item_has_ability(ABL_EVIL,0L,item)) {
               return(0);
          }
          if (item_has_ability(ABL_GOOD,0L,item)) {
#endif
               return(0);
          }
          break;
     case LEGAL_OUTLAW:
     case LEGAL_CRIMINAL:
     case LEGAL_VILLAIN:
     case LEGAL_FIEND:
#ifdef GCWINNT
          if (item_has_ability(ABL_GOOD,0L,item)
           || item_has_ability(ABL_NOTEVIL,0L,item)
           || item_has_ability(ABL_NEUTRAL,0L,item)) {
#else
          /* evil characters: no Good, Not Evil or Neutral items */
          if (item_has_ability(ABL_GOOD,0L,item)) {
               return(0);
          }
          if (item_has_ability(ABL_NOTEVIL,0L,item)) {
               return(0);
          }
          if (item_has_ability(ABL_NEUTRAL,0L,item)) {
#endif
               return(0);
          }
          break;
     }
#ifdef GCWINNT

#else
     /* the class list: if it names any class, it must name his */
#endif
     restricted=0;
     match=0;
     for (i=0 ; i < 10 ; i++) {
          if (item->classes[i] != 0) {
               restricted=1;
               if (item->classes[i] == p->class) {
                    match=1;
                    named=1;
               }
          }
     }
     if (restricted && !match) {
          return(0);
     }
     /* the race list, the same way */
     restricted=0;
     match=0;
     for (i=0 ; i < 10 ; i++) {
          if (item->races[i] != 0L) {
               restricted=1;
               if (p->race == item->races[i]) {
                    match=1;
                    named=1;
               }
          }
     }
     if (restricted && !match) {
          return(0);
     }
     /* Anti Magic characters cannot use Magical items */
     if (user_has_ability(ABL_ANTIMAGIC,-1,p)) {
          item=get_item_data(itemnum);           /* fetch the record again */
          for (i=0 ; i < NITEMABILS ; i++) {
               if (item->abilities[i] != 0
                && item->abilities[i] == ABL_MAGICAL) {
                    return(0);
               }
          }
     }
     /* minimum and maximum level abilities */
     item=get_item_data(itemnum);                /* fetch the record again */
     for (i=0 ; i < NITEMABILS ; i++) {
          if (item->abilities[i] != 0) {
               if (item->abilities[i] == ABL_MINLEVEL) {
                    if (p->level < item->abilvals[i]) {
                         return(0);
                    }
               }
               else if (item->abilities[i] == ABL_MAXLEVEL) {
                    if (p->level > item->abilvals[i]) {
                         return(0);
                    }
               }
          }
     }
     /* named in the class or race list: allowed whatever the type */
     if (named) {
          return(1);
     }
     switch (item->type) {
     case ITEM_WEAPON:                          /* weapons, by weapon type */
          /* each weapon type against the class's weapon skill; "Limited"
             classes may only use the three exempt items */
          switch (item->wpntype) {
          case WPN_1HBLUNT:                     /* one-handed blunt weapon */
               switch (cls->weapon) {
               case WCLS_1HBLUNT:
               case WCLS_ANY1H:
               case WCLS_ANYBLUNT:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
                    break;
               case WCLS_2HBLUNT:
               case WCLS_1HSHARP:
               case WCLS_2HSHARP:
               case WCLS_ANY2H:
               case WCLS_ANYSHARP:
                    ok=0;                                   /* not allowed */
                    break;
               case WCLS_LIMITED:          /* "Limited": exempt items only */
                    if (item->number == exemptitem1
                     || item->number == exemptitem2
                     || item->number == exemptitem3) {
                         ok=1;                                  /* allowed */
                    }
                    else {
                         ok=0;                              /* not allowed */
                    }
                    break;
               default:                                 /* any other value */
                    ok=0;                                   /* not allowed */
                    break;
               }
               break;
          case WPN_1HSHARP:                     /* one-handed sharp weapon */
               switch (cls->weapon) {
#ifndef GCWINNT
               case WCLS_1HSHARP:
               case WCLS_ANY1H:
               case WCLS_ANYSHARP:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
                    break;
#endif
               case WCLS_1HBLUNT:
               case WCLS_2HBLUNT:
               case WCLS_2HSHARP:
               case WCLS_ANY2H:
               case WCLS_ANYBLUNT:
                    ok=0;                                   /* not allowed */
#ifdef GCWINNT
                    break;
               case WCLS_1HSHARP:
               case WCLS_ANY1H:
               case WCLS_ANYSHARP:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
#endif
                    break;
               case WCLS_LIMITED:          /* "Limited": exempt items only */
                    if (item->number == exemptitem1
                     || item->number == exemptitem2
                     || item->number == exemptitem3) {
                         ok=1;                                  /* allowed */
                    }
                    else {
                         ok=0;                              /* not allowed */
                    }
                    break;
               default:                                 /* any other value */
                    ok=0;                                   /* not allowed */
                    break;
               }
               break;
          case WPN_2HBLUNT:                     /* two-handed blunt weapon */
               switch (cls->weapon) {
#ifndef GCWINNT
               case WCLS_2HBLUNT:
               case WCLS_ANY2H:
               case WCLS_ANYBLUNT:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
                    break;
#endif
               case WCLS_1HBLUNT:
               case WCLS_1HSHARP:
               case WCLS_2HSHARP:
               case WCLS_ANY1H:
               case WCLS_ANYSHARP:
                    ok=0;                                   /* not allowed */
#ifdef GCWINNT
                    break;
               case WCLS_2HBLUNT:
               case WCLS_ANY2H:
               case WCLS_ANYBLUNT:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
#endif
                    break;
               case WCLS_LIMITED:          /* "Limited": exempt items only */
                    if (item->number == exemptitem1
                     || item->number == exemptitem2
                     || item->number == exemptitem3) {
                         ok=1;                                  /* allowed */
                    }
                    else {
                         ok=0;                              /* not allowed */
                    }
                    break;
               default:                                 /* any other value */
                    ok=0;                                   /* not allowed */
                    break;
               }
               break;
          case WPN_2HSHARP:                     /* two-handed sharp weapon */
               switch (cls->weapon) {
#ifndef GCWINNT
               case WCLS_2HSHARP:
               case WCLS_ANY2H:
               case WCLS_ANYSHARP:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
                    break;
#endif
               case WCLS_1HBLUNT:
               case WCLS_2HBLUNT:
               case WCLS_1HSHARP:
               case WCLS_ANY1H:
               case WCLS_ANYBLUNT:
                    ok=0;                                   /* not allowed */
#ifdef GCWINNT
                    break;
               case WCLS_2HSHARP:
               case WCLS_ANY2H:
               case WCLS_ANYSHARP:
               case WCLS_ALL:
                    ok=1;                                       /* allowed */
#endif
                    break;
               case WCLS_LIMITED:          /* "Limited": exempt items only */
                    if (item->number == exemptitem1
                     || item->number == exemptitem2
                     || item->number == exemptitem3) {
                         ok=1;                                  /* allowed */
                    }
                    else {
                         ok=0;                              /* not allowed */
                    }
                    break;
               default:                                 /* any other value */
                    ok=0;                                   /* not allowed */
                    break;
               }
               break;
          default:                                      /* any other value */
               ok=0;                                        /* not allowed */
               break;
          }
          break;
     case ITEM_ARMOUR:                                           /* armour */
          /* armour heavier than the class may wear */
          if (item->armtype > cls->armour) {
               ok=0;                                        /* not allowed */
               break;
          }
          /* classes of one-handed weapons may not use off-hand items */
          switch (cls->weapon) {
          case WCLS_1HBLUNT:
          case WCLS_1HSHARP:
          case WCLS_ANY1H:
               if (item->worn == WORN_OFFHAND) {
                    ok=0;                                   /* not allowed */
               }
               else {
                    ok=1;                                       /* allowed */
               }
               break;
          case WCLS_2HBLUNT:
          case WCLS_2HSHARP:
          case WCLS_ANY2H:
          case WCLS_ANYSHARP:
          case WCLS_ANYBLUNT:
          case WCLS_ALL:
#ifndef GCWINNT
          /* "Limited": only the exempt items */
#endif
          case WCLS_LIMITED:
#ifdef GCWINNT
          default:
               ok=1;
#else
               ok=1;                                            /* allowed */
               break;
          default:                                      /* any other value */
               ok=1;                                            /* allowed */
#endif
               break;
          }
          break;
     default:                                           /* any other value */
          ok=1;                                                 /* allowed */
          break;
     }
     /* "Class Item Inclusion" names a class that may use it anyway */
     if (ok == 0) {
          for (i=0 ; i < NITEMABILS && ok == 0 ; i++) {
               if (item->abilities[i] == ABL_CLASSITEM
                && p->class == item->abilvals[i]) {
                    ok=1;                                       /* allowed */
               }
          }
     }
     /* a scroll is only usable when its linked spell is */
     if (ok == 1 && item->type == ITEM_SCROLL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               if (item->abilities[i] == ABL_LINKSPELL) {
                    spl=get_spell_data(item->abilvals[i]);
                    ok=user_can_use_spell(p,spl);     /* the spell decides */
                    clrprf();      /* drop whatever the check prepared     */
               }
          }
     }
     return(ok);
}

/*
Decides whether a character may cast (or use through an item) a spell.
The USE code (LJNUSE) and user_can_use() for scrolls call it.  Returns 1
when he may, 0 when he may not.  A spell of a magery (Mage, Priest, ...)
needs the character's class to have that magery at the spell's magery
level or above; any spell needs the character to have reached its level
(otherwise "This spell is too powerful for you - " is prepared for the
caller to finish, and toopowerful is set for the shop list); and the
spell's alignment abilities must suit the character's legal level, by
the same rules as for items in user_can_use().
*/
char EXPORT
user_can_use_spell(                /* may this character cast this spell?  */
struct player *p,                  /*   the character                      */
struct spell *spell)               /*   the spell                          */
{
     struct class *cls;            /* his class                            */
#ifdef GCWINNT
     if (p == NULL || spell == NULL) {
#else

     if (p == NULL) {
          return(0);
     }
     if (spell == NULL) {
#endif
          return(0);
     }
     cls=get_class_data(p->class);
     if (cls == NULL) {
          return(0);
     }
     /* a magery spell needs the same magery, at a high enough level */
     if (spell->magery != MAGERY_NONE) {
#ifdef GCWINNT
          if (spell->magery != cls->magery || spell->magelvl > cls->magelvl) {
#else
          if (spell->magery != cls->magery) {
               return(0);
          }
          if (spell->magelvl > cls->magelvl) {
#endif
               return(0);
          }
     }
     /* too high a level: the caller completes the sentence */
     if (spell->level > p->level) {
          toopowerful=1;
          prf("This spell is too powerful for you - ");
          return(0);
     }
     /* alignment restrictions, by the character's legal level */
     switch (get_legal_level(p->evil)) {
     case LEGAL_GOOD:
     case LEGAL_SAINT:
          /* good characters: no Evil, Not Good or Neutral spells */
          if (spell_has_ability(ABL_EVIL,0,spell)
           || spell_has_ability(ABL_NOTGOOD,0,spell)
           || spell_has_ability(ABL_NEUTRAL,0,spell)) {
               return(0);
          }
          break;
     case LEGAL_NEUTRAL:
     case LEGAL_SEEDY:
          /* neutral and seedy characters: no Evil or Good spells */
          if (spell_has_ability(ABL_EVIL,0,spell)
           || spell_has_ability(ABL_GOOD,0,spell)) {
               return(0);
          }
          break;
     case LEGAL_OUTLAW:
     case LEGAL_CRIMINAL:
     case LEGAL_VILLAIN:
     case LEGAL_FIEND:
          /* evil characters: no Good, Not Evil or Neutral spells */
          if (spell_has_ability(ABL_GOOD,0,spell)
           || spell_has_ability(ABL_NOTEVIL,0,spell)
           || spell_has_ability(ABL_NEUTRAL,0,spell)) {
               return(0);
          }
          break;
     }
     return(1);
}

/*
Sends away the angels that serve a character who has turned evil: when
the character's legal level is Villain or FIEND, every active monster of
type Angel that follows him by name (and is not merely a 'friend') is
removed from the game.  Called by cleanup_when_user_leaves(), so it acts
when such a character leaves the game or dies.  Always returns 0.
*/
char EXPORT
dismiss_users_angels(              /* remove angels serving an evil player */
int unum)                          /*   the player's channel               */
{
     struct player *plr;           /* the player                           */
     int i;                        /* monster cache slot                   */
     struct actmon *mon;           /* monster in that slot                 */
     int lvl;                      /* his legal level                      */

     plr=get_player(unum);
     if (plr == NULL) {
          return(0);
     }
     /* only Villains and FIENDs lose their angels */
     lvl=get_legal_level(plr->evil);
#ifdef GCWINNT
     if (lvl != LEGAL_FIEND && lvl != LEGAL_VILLAIN) {
          return(0);
     }
     /* go through every slot of the active monster cache */
     for (i=0 ; i < monsbuf ; i++) {
          mon=mem_get_monster(i);
          /* (sic) 0xFFFF: the "no monster" mark -1L was probably meant
             (inferred); as written the slot test compares with 65535 */
          if (mon != NULL && mon->number != 0L && mon->number != 0xFFFF
           && !mon->friendly && mon->montype == MTYPE_ANGEL
           && sameas(mon->following,plr->firstname)) {
               remove_active_monster(mon,1);
#else
     if (lvl == LEGAL_FIEND || lvl == LEGAL_VILLAIN) {
          /* go through every slot of the active monster cache */
          for (i=0 ; i < monsbuf ; i++) {
               mon=mem_get_monster(i);
               /* (sic) 0xFFFF: the "no monster" mark -1L was probably meant
                  (inferred); as written the slot test compares with 65535 */
               if (mon != NULL && mon->number != 0L && mon->number != 0xFFFF
                && !mon->friendly && mon->montype == MTYPE_ANGEL
                && sameas(mon->following,plr->firstname)) {
                    remove_active_monster(mon,1);
               }
#endif
          }
     }
     return(0);
}

/*
Is this player being dragged?  Only a player who is down (no hit points
left) can be dragged; then every player in the game is checked for one
who is dragging (ST_DRAGGING) this channel.  Called by DRAG (cmd_drag,
LJNCMDA 19:59D2).  Returns 1 when someone drags him, 0 otherwise.
*/
char EXPORT
user_being_dragged(                /* is someone dragging this player?     */
int unum)                          /*   the player's channel               */
{
     struct player *plr,*vplr;     /* the dragged one, a possible dragger  */
     int i;                        /* channel number                       */

     plr=get_player(unum);
#ifdef GCWINNT
     if (plr == NULL) {
          return(0);
     }
     if (plr->hp > 0) {
          return(0);
     }
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               vplr=get_player(i);
               if (vplr != NULL && (vplr->status&ST_DRAGGING)
               && vplr->dragging == unum) {
                    return(1);
#else
     if (plr != NULL && plr->hp <= 0) {
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)) {
                    vplr=get_player(i);
                    if (vplr != NULL && (vplr->status&ST_DRAGGING)
                     && vplr->dragging == unum) {
                         return(1);
                    }
#endif
               }
          }
     }
     return(0);
}

/*
Makes everyone who drags this (downed) player let go: clears the
dragging state of every player in the game who is dragging this channel.
The same search as user_being_dragged().  Called by
cleanup_when_user_leaves(), so that nobody keeps dragging a player who has
left the game or died.
*/
void EXPORT
stop_dragging_user(                /* release a dragged player             */
int unum)                          /*   the dragged player's channel       */
{
     struct player *plr,*vplr;     /* the dragged one, a possible dragger  */
     int i;                        /* channel number                       */

     plr=get_player(unum);
     if (plr != NULL && plr->hp <= 0) {
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)) {
                    vplr=get_player(i);
                    if (vplr != NULL && (vplr->status&ST_DRAGGING)
                     && vplr->dragging == unum) {
                         vplr->status&=~ST_DRAGGING;
                         vplr->dragging=-1;          /* nobody dragged now */
                    }
               }
          }
     }
}

/*
Cancels a pending exit from the game.  A player who types X does not
leave at once (ST_EXITING); when he is attacked or a spell hits him in
the meantime (monster_cast in LJNMONST, attack_user_user in LJNCOMBT and
others), this stops the exit, clears his command delay and tells him.
*/
void EXPORT
stop_users_exit(                   /* cancel a player's pending exit       */
int unum)                          /*   the player's channel               */
{
     struct player *plr;           /* the player                           */

     plr=get_player(unum);
     if (plr != NULL && (plr->status&ST_EXITING)) {
          call_fu_unpause_vars();
          plr->status&=~ST_EXITING;
          plr->delay=0;            /* no command delay any more            */
          prf("Your meditation has been interrupted - "
              "you may not exit now!\r");
          prf_prompt(unum);
          tell_user(unum);
     }
}

/*
The SEARCH command in one direction (cmd_search, LJNCMDA 19:4704).  The
room is told that the player searches.  A hidden exit that must be found
by searching is found when d100 (0-100) comes under the player's
perception less 15 (at least 3): it is then marked found in the room
(EXF_VISSEARCHED, the room record to be saved) and listed as a
temporary exit with add_exit_to_list().  A trap exit is found when d100
comes under the player's traps skill (it is only reported).  In every
other case "You notice nothing different ..." is shown.
*/
void EXPORT
search_for_hidden_exits(           /* the SEARCH command in one direction  */
int unum,                          /*   the player's channel               */
int attempt)                       /*   direction searched (DIR_)          */
{
     struct player *plr;           /* the searcher                         */
     struct room *rm;              /* the room                             */
     int dir;                      /* direction searched                   */

     plr=get_player(unum);
     if (plr == NULL) {
          return;
     }
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return;
     }
     /* the others in the room see the search */
     prf(ANSI_CLRLINE ANSI_CYAN);
     prf("%s is searching for exits.\r",plr->firstname);
     tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
               TELL_NOCOLOR);
     prf(ANSI_CLRLINE);
     /* the direction searched */
     dir=attempt;
     if (rm->exittypes[dir] == EXIT_HIDDEN) {
          if (rm->exitpar1s[dir]&EXF_NEEDSEARCH) {
               /* perception roll for a hidden exit */
               if (genrdn(0,100) < max(3,plr->perception-15)) {
                    rm->changed=1;         /* save the room record later   */
                    rm->exitpar1s[dir]=EXF_VISSEARCHED;
                    if (dir == DIR_UP) {                    /* straight up */
                         prf("You found an exit upwards!\r");
                    }
                    else if (dir == DIR_DOWN) {           /* straight down */
                         prf("You found an exit downwards!\r");
                    }
                    else {
                         prf("You found an exit to the %s!\r",dirnames[dir]);
                    }
                    /* list it as a newly opened exit (ticks 1) */
                    add_exit_to_list(rm->roomnum,rm->mapnum,dir,1);
               }
               else {
                    if (dir == DIR_UP) {                    /* straight up */
                         prf("You notice nothing different above you.\r");
                    }
                    else if (dir == DIR_DOWN) {           /* straight down */
                         prf("You notice nothing different below you.\r");
                    }
                    else {
                         prf("You notice nothing different to the %s.\r",
                             dirnames[dir]);
                    }
               }
          }
          else {
               if (dir == DIR_UP) {                         /* straight up */
                    prf("You notice nothing different above you.\r");
               }
               else if (dir == DIR_DOWN) {                /* straight down */
                    prf("You notice nothing different below you.\r");
               }
               else {
                    prf("You notice nothing different to the %s.\r",
                        dirnames[dir]);
               }
          }
     }
     else if (rm->exittypes[dir] == EXIT_TRAP) {
          /* a trap exit: a roll against the traps skill finds it */
          if (genrdn(0,100) < plr->traps) {
               if (dir == DIR_UP) {                         /* straight up */
                    prf("You found a trap above you!\r");
               }
               else if (dir == DIR_DOWN) {                /* straight down */
                    prf("You found a trap below you!\r");
               }
               else {
                    prf("You found a trap to the %s!\r",dirnames[dir]);
               }
          }
          else {
               if (dir == DIR_UP) {                         /* straight up */
                    prf("You notice nothing different above you.\r");
               }
               else if (dir == DIR_DOWN) {                /* straight down */
                    prf("You notice nothing different below you.\r");
               }
               else {
                    prf("You notice nothing different to the %s.\r",
                        dirnames[dir]);
               }
          }
     }
     else {
          if (dir == DIR_UP) {                              /* straight up */
               prf("You notice nothing different above you.\r");
          }
          else if (dir == DIR_DOWN) {                     /* straight down */
               prf("You notice nothing different below you.\r");
          }
          else {
               prf("You notice nothing different to the %s.\r",dirnames[dir]);
          }
     }
     /* send the result to the searcher */
     tell_user(unum);
}

#ifdef GCWINNT
/*
Answers a question a player asks a monster: the ASK and GREET commands
(cmd_ask 19:7C47 and cmd_greet 19:7D0A in LJNCMDA) call it for the monster
they found in the room, with the question typed (GREET passes NULL).

A monster that can talk has a "talk" text block (struct monster
talktext).  Its text is a list of lines of the form

     KEYWORDS:textnumber

The question is upper-cased, and so is each line's keyword part, and the
first line whose keywords appear somewhere in the question
(strstr) wins: the text block named after its colon is shown to the player
with display_LONG_text() (the monster's name fills its %s), and if that
text links on to a special command block, the command is carried out for
the player (perform_text_block_as_special_command()).  A GREET (no question)
shows the block that the talk block links to instead, or "<monster>
doesn't understand you." when there is none.  When no line matches, or
the monster has no talk text, the player reads "<monster> has nothing to
tell you!".  A sysop with debugging turned on sees each comparison as
"->question<-->keywords<-".

The answer goes to the current channel (the kernel's usrnum).  Note that
the question is upper-cased in place, so the caller's buffer changes.
*/
#else
/*
Answers a question a player asks a monster: the ASK and GREET commands
(cmd_ask 19:7C47 and cmd_greet 19:7D0A in LJNCMDA) call it for the monster
they found in the room, with the question typed (GREET passes NULL).

A monster that can talk has a "talk" text block (struct monster
talktext).  Its text is a list of lines of the form

     KEYWORDS:textnumber

The question is upper-cased, and so is each line's keyword part, and the
first line whose keywords appear somewhere in the question
(strstr) wins: the text block named after its colon is shown to the player
with display_long_text() (the monster's name fills its %s), and if that
text links on to a special command block, the command is carried out for
the player (perform_text_block_as_special_co()).  A GREET (no question)
shows the block that the talk block links to instead, or "<monster>
doesn't understand you." when there is none.  When no line matches, or
the monster has no talk text, the player reads "<monster> has nothing to
tell you!".  A sysop with debugging turned on sees each comparison as
"->question<-->keywords<-".

The answer goes to the current channel (the kernel's usrnum).  Note that
the question is upper-cased in place, so the caller's buffer changes.
*/
#endif
void EXPORT
ask_monster_a_question(            /* ASK/GREET: a monster's answer        */
long monster,                      /*   active monster number (low word)   */
char *question)                    /*   question typed, NULL for GREET     */
{
     struct actmon *mon;           /* the monster asked                    */
     struct monster *kmon;         /* its known-monster (master) record    */
     struct textblk *blk;          /* work buffer for the talk text block  */
     long textnum;                 /* text block number of the answer      */
     char *cp;                     /* cursor for upper-casing              */
     long rc;                      /* block linked from the answer         */
     char *kw;                     /* keyword part of the current line     */
     char *match;                  /* keywords found in the question       */
     char done;                    /* 1 = stop looking at further lines    */
     char *ans;                    /* text after the line's colon          */
#ifndef GCWINNT

#endif
     blk=allocate_text_block();
     cp=question;
     /*
     Only the low word of the monster number is used (the callers pass a
     long, but it is widened back as unsigned here).
     */
     mon=get_monster_data((unsigned)monster);
     if (mon == NULL) {
          free_text_block(blk);
          return;
     }
     /* compare without regard to case: upper-case the question */
     while (cp != NULL && *cp != '\0') {
          *cp=toupper(*cp);
          cp++;
     }
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          free_text_block(blk);
          return;
     }
     /*
     No talk text: the monster has nothing to say.  The same reply is
     written twice more below (no work buffer: the else branch at the
     end; no line matched: the last test).  The three copies are one
     block of code in the DLL.  The order of the string literals shows
     that this spelling came first in the original, and this three-way
     if / else if / else is the form that keeps the code identical.
     */
     if (kmon->talktext == 0L) {
          prf(ANSI_CLRLINE);
          prf("%s has nothing to tell you!\r",mon->name);
          tell_user(usrnum);
     }
     else if (blk != NULL) {
          /*
          Read the first part of the monster's talk block.  A block that
          cannot be read, or that comes back with another number, is
          ignored without a word.
          */
#ifdef GCWINNT
          if (get_text_block(kmon->talktext,0,blk) && blk->number == kmon->talktext) {
               if (question == NULL) {
                    /* a greeting: show the text the talk block links to */
                    if (blk->link == 0L) {
                         prf(ANSI_CLRLINE);
                         prf("%s doesn't understand you.\r",mon->name);
                         tell_user(usrnum);
                    }
                    else {
                         display_LONG_text(blk->link,mon->name);
                    }
#else
          if (!get_text_block(kmon->talktext,0,blk)) {
               free_text_block(blk);
               return;
          }
          if (blk->number != kmon->talktext) {
               free_text_block(blk);
               return;
          }
          if (question == NULL) {
               /* a greeting: show the text the talk block links to */
               if (blk->link == 0L) {
                    prf(ANSI_CLRLINE);
                    prf("%s doesn't understand you.\r",mon->name);
                    tell_user(usrnum);
#endif
               }
               else {
#ifdef GCWINNT
                    /*
                    A question: try the lines of the talk text
                    ("KEYWORDS:textnumber") one after another.  First split off
                    and upper-case the first line's keywords.
                    */
                    kw=blk->text;
                    match=NULL;
                    done=0;
                    ans=strchr(kw,':');
                    if (ans != NULL && *ans != '\0') {
                         *ans='\0';
                         ans++;
                         cp=kw;
                         while (cp != NULL && *cp != '\0') {
                              *cp=toupper(*cp);
                              cp++;
                         }
                         match=strstr(question,kw);
#else
                    display_long_text(blk->link,mon->name);
               }
          }
          else {
               /*
               A question: try the lines of the talk text
               ("KEYWORDS:textnumber") one after another.  First split off
               and upper-case the first line's keywords.
               */
               kw=blk->text;
               match=NULL;
               done=0;
               ans=strchr(kw,':');
               if (ans != NULL && *ans != '\0') {
                    *ans='\0';
                    ans++;
                    cp=kw;
                    while (cp != NULL && *cp != '\0') {
                         *cp=toupper(*cp);
                         cp++;
#endif
                    }
#ifdef GCWINNT
                    else {
                         done=1;
                    }
                    while (!done) {
                         /* sysop debugging: show what is being compared */
                         if (uflags[usrnum].debug) {
                              prf(ANSI_CLRLINE);
                              prf("->%s<-->%s<-\r",skpwht(question),
                                  match != NULL ? skpwht(match)
                                  : kw != NULL ? kw : "No text");
                              tell_user(usrnum);
                         }
                         if (match != NULL) {
                              /*
                              The keywords are in the question: show the answer
                              block named after the colon, and carry out the
                              special command block it links to, if any.
                              */
                              textnum=atol(ans);
                              rc=display_LONG_text(textnum,mon->name);
                              if (rc != 0L) {
                                   perform_text_block_as_special_command(usrnum,rc);
                              }
                              done=1;
                         }
                         else {
                              /*
                              No match: move on to the start of the next line
                              (after the line feed) and split it the same way.
                              */
                              kw=ans;
                              while (*kw != '\0' && *kw != '\n') {
                                   kw++;
                              }
                              if (*kw != '\0') {
                                   kw++;
                              }
                              ans=strchr(kw,':');
                              if (ans != NULL && *ans != '\0') {
                                   *ans='\0';
                                   ans++;
                                   cp=kw;
                                   while (cp != NULL && *cp != '\0') {
                                        *cp=toupper(*cp);
                                        cp++;
                                   }
                                   match=strstr(question,kw);
                              }
                              else {
                                   /* no more lines: give up */
                                   match=NULL;
                                   done=1;
                              }
                         }
                    }
                    /*
                    Nothing matched: the monster has no answer.  (done is always
                    1 here; the original tests it anyway.)
                    */
                    if (!done || match == NULL || ans == NULL) {
#else
                    match=strstr(question,kw);
               }
               else {
                    done=1;
               }
               while (!done) {
                    /* sysop debugging: show what is being compared */
                    if (uflags[usrnum].debug) {
#endif
                         prf(ANSI_CLRLINE);
#ifdef GCWINNT
                         prf("%s has nothing to tell you!\r",mon->name);
#else
                         prf("->%s<-->%s<-\r",skpwht(question),
                             match != NULL ? skpwht(match)
                             : kw != NULL ? kw : "No text");
#endif
                         tell_user(usrnum);
                    }
#ifndef GCWINNT
                    if (match != NULL) {
                         /*
                         The keywords are in the question: show the answer
                         block named after the colon, and carry out the
                         special command block it links to, if any.
                         */
                         textnum=atol(ans);
                         rc=display_long_text(textnum,mon->name);
                         if (rc != 0L) {
                              perform_text_block_as_special_co(usrnum,rc);
                         }
                         done=1;
                    }
                    else {
                         /*
                         No match: move on to the start of the next line
                         (after the line feed) and split it the same way.
                         */
                         kw=ans;
                         while (*kw != '\0' && *kw != '\n') {
                              kw++;
                         }
                         if (*kw != '\0') {
                              kw++;
                         }
                         ans=strchr(kw,':');
                         if (ans != NULL && *ans != '\0') {
                              *ans='\0';
                              ans++;
                              cp=kw;
                              while (cp != NULL && *cp != '\0') {
                                   *cp=toupper(*cp);
                                   cp++;
                              }
                              match=strstr(question,kw);
                         }
                         else {
                              /* no more lines: give up */
                              match=NULL;
                              done=1;
                         }
                    }
               }
               /*
               Nothing matched: the monster has no answer.  (done is always
               1 here; the original tests it anyway.)
               */
               if (!done || match == NULL || ans == NULL) {
                    prf(ANSI_CLRLINE);
                    prf("%s has nothing to tell you!\r",mon->name);
                    tell_user(usrnum);
#endif
               }
          }
     }
     else {
          /* the work buffer could not be allocated: same reply */
          prf(ANSI_CLRLINE);
          prf("%s has nothing to tell you!\r",mon->name);
          tell_user(usrnum);
     }
     free_text_block(blk);
}

/*
Checks whether any monster in a player's room would attack him, so that
actions that need a quiet room can be refused: CLOSE and LOCK
(cmd_close 19:52C4, cmd_lock 19:6FA6), HIDE (cmd_hide 23:69AA) and
sneaking (can_sneak 25:0720).  usrnum is the player's channel, or -1 to
use the record p instead.

A player who is sneaking and has only just come into the room is never
attacked.  Otherwise every monster slot of the room is looked at: charmed
monsters following this player and friendly monsters leave him alone.  A
monster with the ability "Do not Attack if Item Nmbr" holds back when the
player carries that item (inventory or keys); when the value equals the
player's lastmon field, lastmoncnt is counted down and the monster counts
as hostile.  Any other monster counts as hostile.  Empty slots met on the
way are cleared and the room is marked changed.  Returns 1 when a monster
would attack, 0 when the room is safe.  Two original quirks are kept (see
the (sic) notes): a monster record is used before it is checked for NULL,
and after the first item check the remaining monsters are not looked at.
*/
char EXPORT
monster_could_attack(              /* would a monster here attack him?     */
int usrnum,                        /*   user (channel) number, or -1       */
struct player *p)                  /*   his record, used when usrnum is -1 */
{
     int i;                        /* room slot, then item slot (sic)      */
     struct actmon *mon;           /* monster in the slot                  */
     struct monster *kmon;         /* its known-monster record             */
     struct room *rm;              /* the player's room                    */
     int itemnum;                  /* item that keeps the monster back     */
#ifndef GCWINNT

#endif
     if (usrnum != -1) {
          p=get_player(usrnum);
     }
     if (p == NULL) {
          return(0);
     }
     /* sneaking in this very round: no monster notices him */
     if ((p->status&ST_SNEAKING) && (p->status&ST_JUSTARRIVED)) {
          return(0);
     }
     rm=get_room_data(p->room,p->map);
     if (rm == NULL) {
          return(0);
     }
     for (i=0 ; i < NROOMMONS ; i++) {
          if (rm->monsters[i] != 0L) {
               mon=get_monster_data(rm->monsters[i]);
               /* (sic) mon is used here before it is checked for NULL */
               kmon=get_known_monster_data(mon->knownnum);
               if (mon == NULL) {
                    continue;
               }
               /* a charmed monster does not attack the player it follows */
               if ((mon->flags&AMF_CHARMED)
                && sameas(p->firstname,mon->following)) {
                    continue;
               }
               /* friendly monsters never attack */
               if (mon->friendly != 0) {
                    continue;
               }
               /*
               A monster with the "Do not Attack if Item Nmbr" ability
               holds back from a player who carries that item.
               */
               if (monster_has_ability(ABL_NOATTACKITEM,0,mon,kmon)) {
                    itemnum=get_monster_ability_value(ABL_NOATTACKITEM,0L,
                                                      mon,kmon);
#ifdef GCWINNT
                    if ((int)p->lastmon == (unsigned)itemnum) {
#else
                    if (itemnum == p->lastmon) {
#endif
                         /*
                         The value matches the player's lastmon field:
                         count lastmoncnt down and treat the monster as
                         hostile (purpose unclear).
                         */
                         p->lastmoncnt--;
                         return(1);
                    }
                    /*
                    Does the player carry the item, in his inventory or
                    among his keys?  If so, this monster holds back.
                    (sic) The loop reuses the room-slot counter i: when it
                    ends without a find, i is 100, so the room loop stops
                    as well and the function returns 0 without looking at
                    the remaining monsters.  It also reads 100 key slots
                    although there are only NKEYS (50), so the last 50
                    compares read the fields that follow the key list.
                    */
                    for (i=0 ; i < NINVITEMS ; i++) {
#ifdef GCWINNT
                         if ((int)p->items[i] == (unsigned)itemnum) {
#else
                         if (itemnum == p->items[i]) {
#endif
                              return(0);
                         }
#ifdef GCWINNT
                         if ((int)p->keys[i] == (unsigned)itemnum) {
#else
                         if (itemnum == p->keys[i]) {
#endif
                              return(0);
                         }
                    }
               }
               else {
                    /* nothing holds this monster back: it would attack */
                    return(1);
               }
          }
          else {
               /* an empty slot: clear it fully and mark the room changed */
               rm->changed=1;
               rm->monsters[i]=0L;
          }
     }
     return(0);
}

/*
Makes a confused player waste his action.  Attacks, spell casts and
commands taken from the pending queue (attack_user_user, attack_user_monster
in LJNCOMBT; the cast_ functions in LJNSPELL; execute_input in LJNPEND)
call it first.

Only a player with the Confusion status (ST_CONFUSED) is affected.  His
abilities are brought up to date, and the strength of his Confusion
ability is the chance in percent that he loses this action.  When he
does, he and the room are told: with the texts of the WCCMSG message
named by his "Confuse Message" ability, or with the standard "You look
around stupidly..." texts.  He is then given a delay of 1.  Returns 1 when
the action is lost, 0 when he may go on.
*/
char EXPORT
check_confusion(                   /* does confusion spoil this action?    */
int usrnum,                        /*   user (channel) number              */
struct player *p)                  /*   his character record               */
{
     int chance;                   /* percent chance of being confused     */
     int msgnum;                   /* WCCMSG message for the texts, 0=none */
     struct mudmsg *msg;           /* that message                         */
#ifndef GCWINNT

#endif
     /* only a player under the Confusion status can be confused */
#ifdef GCWINNT
     if (p == NULL || !(p->status&ST_CONFUSED)) {
          return(0);
     }
     /*
     The Confusion ability gives the chance; the Confuse Message
     ability (asked for in the same call) names the texts to show.
     */
     update_dynamic_stats(p);
     chance=get_user_ability_value(ABL_CONFUSION,-1,p,ABL_CONFUSEMSG,
                                   &msgnum);
     /*
     Roll a random number from 0 to 100 (genrdn); below the chance,
     the action is lost.
     */
     if (chance > 0 && genrdn(0,100) < chance) {
          /*
          Tell him and the room.  A Confuse Message ability names a
          WCCMSG message whose first text goes to him and whose second
          (with his name for its %s) goes to the room; without one, or
          when it cannot be read, the standard texts are used.  The
          standard texts are written twice here; the compiler keeps
          only one copy, which is what the original's code shows.
          */
          chance=msgnum;
          if (chance != 0) {
               msg=get_message_data(chance);
               if (msg != NULL) {
                    prf("%s\r",msg->msgs[0]);
                    tell_user(usrnum);
                    prf(msg->msgs[1],p->firstname);
                    prf("\r");
                    tell_room(p->map,p->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
                    add_delay(usrnum,1);
                    return(1);
#else
     if (p != NULL && (p->status&ST_CONFUSED)) {
          /*
          The Confusion ability gives the chance; the Confuse Message
          ability (asked for in the same call) names the texts to show.
          */
          update_dynamic_stats(p);
          chance=get_user_ability_value(ABL_CONFUSION,-1,p,ABL_CONFUSEMSG,
                                        &msgnum);
          /*
          Roll a random number from 0 to 100 (genrdn); below the chance,
          the action is lost.
          */
          if (chance > 0 && genrdn(0,100) < chance) {
               /*
               Tell him and the room.  A Confuse Message ability names a
               WCCMSG message whose first text goes to him and whose second
               (with his name for its %s) goes to the room; without one, or
               when it cannot be read, the standard texts are used.  The
               standard texts are written twice here; the compiler keeps
               only one copy, which is what the original's code shows.
               */
               if (msgnum != 0) {
                    msg=get_message_data(msgnum);
                    if (msg != NULL) {
                         prf("%s\r",msg->msgs[0]);
                         tell_user(usrnum);
                         prf(msg->msgs[1],p->firstname);
                         prf("\r");
                    }
                    else {
                         prf("You look around stupidly and do nothing!\r");
                         tell_user(usrnum);
                         prf("%s looks around stupidly and foams at the "
                             "mouth!\r",p->firstname);
                    }
#endif
               }
#ifndef GCWINNT
               else {
                    prf("You look around stupidly and do nothing!\r");
                    tell_user(usrnum);
                    prf("%s looks around stupidly and foams at the "
                        "mouth!\r",p->firstname);
               }
               /* the room text goes to everyone else there, blind or not */
               tell_room(p->map,p->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
               /* the lost action still costs him a round's delay */
               add_delay(usrnum,1);
               return(1);
#endif
          }
#ifdef GCWINNT
          prf("You look around stupidly and do nothing!\r");
          tell_user(usrnum);
          prf("%s looks around stupidly and foams at the "
          "mouth!\r",p->firstname);
          tell_room(p->map,p->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
          add_delay(usrnum,1);
          return(1);
#endif
     }
     return(0);
}

/*
Tidies up the game state a player leaves behind when he quits the game,
hangs up, logs off, is updated in a hurry or commits suicide (callers in
LJNGAME, LJNBKGND and LJNMISC5).  Nothing is done for an empty channel,
for a character that is still being created (its strength is still the
starting 5 that create_player() gives; inferred from create_player) or
for one whose name has not been validated (PS_VALIDATED).

Otherwise everyone fighting him stops, he stops dragging anyone and
following anyone, his gang invitations are dropped, the angels he called
are dismissed, his pending commands are thrown away and his own combat
ends.
*/
void EXPORT
cleanup_when_user_leaves(          /* clear a leaving player's game state  */
int usrnum)                        /*   user (channel) number              */
{
     struct player *plr;           /* the leaving player's record          */

     /*
     Only a real, fully created character has anything to clean up: the
     channel holds a record, its strength is no longer create_player()'s
     starting 5, and its name has been validated.
     */
     plr=get_player(usrnum);
#ifdef GCWINNT
     if (plr != NULL && plr->userid[0] != '\0' && plr->str != STARTSTAT
      && !!(plr->settings&PS_VALIDATED)) {
#else
     if (plr != NULL && plr->userid[0] != '\0' && plr->str != STARTSTAT
      && (plr->settings&PS_VALIDATED)) {
#endif
          kill_autocombat_against(usrnum);
          stop_dragging_user(usrnum);
          stop_following(usrnum,-1);
          clear_gang_invitations(usrnum,NULL);
          dismiss_users_angels(usrnum);
          cleanup_pending_commands(usrnum);
          kill_autocombat(usrnum,1);
     }
}

/*
Tells the MOVE command (cmd_move, LJNCMDB 23:8B21) whether the room a
player stands in has a usable exit in a direction; when it has not, the
player reads "There is no exit in that direction!".

The direction must lead somewhere (exits[] not 0).  Spell, Text and
Remote Action exits do not count, nor do Hidden exits whose first
parameter has none of the flags EXF_PASSABLE, EXF_VISSEARCHED and
EXF_VISBLOCKED (such exits are used other ways or must be found first;
inferred from the exit type and flag names).  A Trap exit counts unless
its second parameter is 2 (a trap of that kind seems to be no exit unless
walked into on purpose, see move_user()).  Every other exit type counts.
Returns 1 for an exit, 0 for none.
*/
char
exit_is_available(                 /* is there an exit this way?           */
struct player *p,                  /*   the player                         */
int exit)                          /*   direction, 0..NDIRS-1              */
{
     struct room *rm;              /* the room he stands in                */

     if (p == NULL) {
          return(0);
     }
     rm=get_room_data(p->room,p->map);
     if (rm == NULL) {
          return(0);
     }
     /* the direction must lead somewhere */
     if (rm->exits[exit] != 0L) {
          switch (rm->exittypes[exit]) {
          case EXIT_SPELL:
          case EXIT_TEXT:
          case EXIT_REMOTE:
#ifdef GCWINNT
               return(0);
#else
               /* used only by a spell, a text command or a remote action */
               break;
#endif
          case EXIT_HIDDEN:
               /*
               A hidden exit counts once it is passable, has been found by
               a search, or is visible but blocked.
               */
               if ((rm->exitpar1s[exit]&EXF_PASSABLE)
                || (rm->exitpar1s[exit]&EXF_VISSEARCHED)
                || (rm->exitpar1s[exit]&EXF_VISBLOCKED)) {
                    return(1);
#ifdef GCWINNT
                                   }
                                   return(0);
                              case EXIT_TRAP:
#else
               }
               break;
          case EXIT_TRAP:
#endif
               /*
               A trap exit counts for second parameters 0, 1, 3 and 4.  With
               2 it does not: such a trap only springs when walked into on
               purpose (see move_user()).  Both branches return, so
               nothing falls through to the default below.
               */
               switch (rm->exitpar2s[exit]) {
               case 0:
               case 1:
               case 3:
               case 4:
                    return(1);
               case 2:
               default:
                    return(0);
               }
          default:
               /* every other exit type is a plain way out */
               return(1);
          }
     }
     return(0);
}
