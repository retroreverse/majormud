/***************************************************************************
 *                                                                         *
 *   LJNCOMBT.C                                                            *
 *                                                                         *
 *   Melee combat: one blow of a fight, for every pairing of players and   *
 *   monsters.  Before each blow both sides are copied into a struct       *
 *   fighter (move_player_to_fighter() works out a player's attack and     *
 *   defence values, damage range, energy cost and critical chance from    *
 *   race, class, stats, weapon and abilities; move_monster_to_fighter()   *
 *   takes them from the monster's attack slot and abilities).             *
 *   calculate_attack() then rolls the blow (miss, dodge, hit, critical    *
 *   hit, or a hit the armour stops) into a struct atkres.  The four       *
 *   attack functions, attack_user_user(), attack_user_monster(),          *
 *   attack_monster_user() and attack_monster_monster(), run a whole       *
 *   attack round: they check that the attack is allowed, charge the       *
 *   energy, apply the damage, show the hit, miss and dodge messages to    *
 *   the attacker, the victim and the room, and handle knock-downs, kills  *
 *   and experience.  They are called by the attack command (LJNCMDA.C),   *
 *   the auto-combat round (LJNACMB.C), the monster background cycle       *
 *   (LJNBKGND.C) and LJNMONST.C.  The file also holds the energy cost     *
 *   formula (compute_energy_used()) and the sysop's AV/DV display.        *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/* struct atkres.kind: how one blow came out (set by calculate_attack())  */
#define ATK_MISS        0          /* the blow missed                      */
#define ATK_NODAMAGE    1          /* hit, but the armour took it all      */
#define ATK_HIT         2          /* a normal hit                         */
#define ATK_DODGED      3          /* the defender dodged it               */
#define ATK_CRITICAL    4          /* a critical hit                       */

/*
Alignment groups of the opponent, as get_user_align_group() and
get_monster_align_group() return them and as move_player_to_fighter()
and move_monster_to_fighter() take them in their "style" parameter.
They decide which "defence against" ability applies: against a good
foe ABL_DEFVSGOOD, against an evil one ABL_DEFVSEVIL.  A player's group
comes from the legal level (get_legal_level(): Good and Saint are good,
Neutral and Seedy are neutral, Outlaw to FIEND are evil; jump table at
9:011C); a monster's from its alignment code (jump table at 9:0153).
attack_user_user() passes 0xFF (9:28B4, pushed as 68 FF 00) for "no
group" (meaning inferred).
*/
#define AGRP_GOOD       0          /* foe is good                          */
#define AGRP_NEUTRAL    1          /* foe is neutral                       */
#define AGRP_EVIL       2          /* foe is evil                          */
#define AGRP_NONE       0xFF       /* no alignment check (inferred)        */

/*
atkmove and atktype (LJNACMB): the kind of blow being struck.  The attack
commands of LJNCMDA.C store these values (cmd_punch 1, cmd_kick 2,
cmd_jumpkick 3, cmd_backstab 4, cmd_attack 5, cmd_bash 6, cmd_smash 7;
the same names are defined there), and LJNACMB.C calls 4 and 5
ATK_BACKSTAB and ATK_NORMAL.  move_player_to_fighter() picks the
weapon, verbs, energy cost and bonuses by them.  Both globals normally
hold the same number; they differ when a backstab is tried with a
weapon that is not made for backstabbing (atktype stays 4, atkmove
becomes 5), and most of this file reads atkmove.  calculate_attack()
also has a case for 8 (switch at 9:1D58), hardest to hit (-75) and
hardest hitting (+125%); no command found stores 8, so its meaning is
unknown.  Values: ds49:0000 atktype, ds49:0002 atkmove.
*/
#define MOVE_PUNCH      1          /* punch: "fists of fury"               */
#define MOVE_KICK       2          /* kick: "lightning feet"               */
#define MOVE_JUMPKICK   3          /* jumpkick: "flying feet"              */
#define MOVE_BACKSTAB   4          /* backstab: "surprise" verbs           */
#define MOVE_NORMAL     5          /* plain attack, no special move        */
#define MOVE_BASH       6          /* bash: double energy cost             */
#define MOVE_SMASH      7          /* smash: costs a whole round's energy  */
#define MOVE_UNUSED8    8          /* no command sets it (see above)       */

/* tournament (LJNLOG, seg76:0009): TOURNAMENT_PLAY option, as in LJNLOG.C */
#define TOURN_ON        2          /* tournament play is on                */

/* experience is shared out with "no monster" as the dead one (LJNACMB.C) */
#define NOMONSTER       0xFFFF     /* no monster involved                  */

/* kind argument of add_evil_points() (LJNEVIL.C) */
#define KIND_ATTACK     0          /* evil points for starting a fight     */

/* helpers used only inside this file, in code order */
STATIC char get_user_align_group(struct player *plr);
STATIC char get_monster_align_group(struct monster *km);
STATIC void pick_random_attack_move(void);
STATIC void set_damage_msg_formats(void);
STATIC void set_hit_msg_formats(void);
STATIC void set_dodge_msg_formats(void);

#ifdef GCWINNT
/*
The file's variables, in data-segment order (ds41:0000-062F; the string
literals follow from ds41:0633).  The order, the sizes and the two
initial values are fixed by the bytes: do not reorder, resize or
initialise them differently.  No other object refers to any of them,
so all are static.  None of them can be a function static: each one up
to ds41:026C lies before atkftr, which display_attack_values() (9:1683)
already uses, and each later one is used by more than one function
(except sparefmt, see there).
*/
#else
/*
The file's variables, in data-segment order (ds41:0000-062F; the string
literals follow from ds41:0633).  The order, the sizes and the two
initial values are fixed by the bytes: do not reorder, resize or
initialise them differently.  No other object refers to any of them,
so all are static.  None of them can be a function static: each one up
to ds41:026C lies before atkftr, which display_attack_values() (9:1683)
already uses, and each later one is used by more than one function
(except unused_0630, see there).
*/
#endif

/*
The "random attack move" (ds41:0000, ds41:0002).  pick_random_attack_move()
rolls genrdn(0,100) and sets randmove to a move number from 9 to 17
(0x11) and randpct to a percentage from 75 to 125 that goes with it;
set_damage_msg_formats() switches on randmove, but every case 0-17
copies the same three formats, so the move never changes what the
players see.  No code reads randpct.  Both are int: they are
written and read as words (9:21E1-2275, 9:2287).  Initial values 10
and 100 are the words 0x000A, 0x0064 in the DLL's data.
*/
static int randmove=10;            /* ds41:0000 attack move, 9..17         */
static int randpct=100;            /* ds41:0002 its percentage, never read */

/*
The result of the last calculate_attack() call (ds41:0004-0011).
calculate_attack() clears every field (9:1D12-1D36), fills it in and
returns its address (9:2184 mov dx,ds / mov ax,4); the four attack
functions keep that pointer in a local and read the result through it.
*/
static struct atkres atkresult;    /* ds41:0004 outcome of the last blow   */

/*
get_damage_descriptor() formats a damage number with "%d" into this
buffer and returns it (9:21A9-21BE), for the spell success messages of
LJNMONST.C and LJNSPELL.C.  10 bytes are enough for any int.
*/
static char dmgdesc[10];           /* ds41:0012 damage number as text      */

/*
attack_user_monster() copies the name of the monster the player attacks
into protname (strcpy at 9:3B7F) before another monster steps in to
guard it, and then shows "%s moves to protect %s" with the guard's
name and protname (9:3C80).
*/
static char protname[30];          /* ds41:001C name of the guarded monster */

/*
The two sides of the blow being worked out.  Every attack function
fills atkftr with the attacker and defftr with the defender (through
move_player_to_fighter() or move_monster_to_fighter()) and calls
calculate_attack(&atkftr,&defftr) (pushes of ds:026C, then ds:003A, at
9:2AD3, 9:4180, 9:5546, 9:653D).  The attack functions then read the
fighters' numbers and verb texts directly (for example atkftr.av at
ds41:003A, atkftr.crit at ds41:0268, defftr.crit at ds41:049A).
display_attack_values() fills atkftr for the sysop's AV/DV display.
The original may have declared them as one array of two; the bytes
are the same.
*/
static struct fighter atkftr;      /* ds41:003A the attacker               */
static struct fighter defftr;      /* ds41:026C the defender               */

/*
Set to 0 by is_weapon_too_fast_for_user() (9:1633) before it calls
move_player_to_fighter() for a throw-away fighter, and set to 1 by
move_player_to_fighter() (9:14C4) when the player's attack costs fewer
than 200 energy and the player is not over-encumbered (encumbrance at
most 66%) nor too weak for the weapon: the step that adds a speed bonus
to the critical chance.  is_weapon_too_fast_for_user() returns it
(9:1671).  A byte: written and compared with byte instructions.
*/
static char fastweapon;            /* ds41:049E 1 = fast attack bonus      */

/*
Message work buffer of attack_user_monster(), attack_monster_user() and
attack_monster_monster(): a line is built here with sprintf() (e.g.
9:4D74, 9:4DCD), its first letter is upper-cased with toupper() in place
(e.g. 9:5A90-5A9C), and it is shown with prf("%s",...).  155 bytes, up
to the next variable; no code reaches past its start, so the declared
size is taken from the layout (it could have been smaller with unused
bytes behind it; the bytes are the same).
*/
static char combatbuf[155];        /* ds41:049F one message line           */

/*
The three printf formats of the current hit, miss or dodge message, one
for each point of view.  set_damage_msg_formats(), set_hit_msg_formats()
and set_dodge_msg_formats() strcpy the matching three texts into them
(9:227F-2367); the attack functions then pass them to prf() and spr()
(e.g. 9:30E6, 9:3143, 9:31D7).  Example (damage): "You %s %s for %d
damage!\r", "%s %s you for %d damage!\r", "%s %s %s for %s damage!\r".
82 bytes each (0x52 apart), the length of one WCCMSG text.
*/
static char youfmt[82];            /* ds41:053A seen by the attacker       */
static char victimfmt[82];         /* ds41:058C seen by the victim         */
static char roomfmt[82];           /* ds41:05DE seen by the others there   */

/*
Three zero bytes between roomfmt and the first string literal
("MajorMUD - Debug" at ds41:0633).  No code refers to ds41:0630-0632,
so what the original declared here is unknown: it may have been
roomfmt[85], unused variables, or a static of one of the last
functions.  Declared so that the layout stays right.
*/
#ifdef GCWINNT
static char sparefmt[3];           /* ds41:0630 never referenced           */
#else
static char unused_0630[3];        /* ds41:0630 never referenced           */
#endif

/*
Works out how much energy one attack costs.  A character has a pool of
energy per round (player.maxenergy) and every blow spends some of it,
so the cheaper the blow, the more blows land in a round.  The cost
falls with the character's fighting skill (level times the class's
combat value) and agility, and rises with the weapon's speed figure
(a bigger figure means a slower, more tiring weapon):

     skill   = level*combat + 45
     quick   = agility + 150
     divisor = skill*quick*1500/9000            (= skill*quick/6)
     cost    = extra + speed*1000/divisor

"extra" is a fixed amount added on top (the weapon's own energy
figure, or 0 for bare hands and martial-arts moves).  The first
parameter, the character's energy per round, is passed by every caller
but never read.  If any of the three intermediate numbers is 0 the
division is skipped, a debug notice goes to the sysop console and the
cost is 50.  Called only by move_player_to_fighter().
*/
long EXPORT
compute_energy_used(               /* energy one attack costs              */
int maxenergy,                     /*   energy per round; never read       */
int combat,                        /*   the class's combat value           */
int level,                         /*   the character's level              */
int speed,                         /*   weapon speed figure                */
int agility,                       /*   the character's agility            */
int extra)                         /*   fixed cost added on top            */
{
     long cost;                    /* the result                           */
     unsigned long skill;          /* level and combat value               */
     unsigned long quick;          /* agility term                         */
     unsigned long product;        /* skill*quick*1500                     */
     unsigned long divisor;        /* product/9000                         */

     /* the character's skill and quickness terms */
     skill=(long)level*combat+45;
     quick=(long)agility+150;
     product=skill*quick*1500;
     divisor=product/9000;
     if (skill != 0 && quick != 0 && divisor != 0) {
          /* the weapon's speed, scaled down by skill and quickness */
          cost=extra+speed*1000L/divisor;
     }
     else {
          /* cannot happen with sane records; warn and use a default */
          shocst("MajorMUD - Debug",
                 "Avoided divide by zero in CEU...continuing");
          cost=50;
     }
     return(cost);
}

/*
Sorts a player into an alignment group by his legal level (the
reputation get_legal_level() makes of his evil points): Good and Saint
count as good, Neutral and Seedy as neutral, Outlaw to FIEND as evil.
The group of the opponent decides which "defence against" ability
applies in move_player_to_fighter() and move_monster_to_fighter().
*/
STATIC char                        /*   returns AGRP_GOOD/NEUTRAL/EVIL     */
get_user_align_group(              /* alignment group of a player          */
struct player *plr)                /*   the player                         */
{
     switch (get_legal_level(plr->evil)) {
     case 6:                       /* Good                                 */
     case 7:                       /* Saint                                */
          return(AGRP_GOOD);
     case 0:                       /* Neutral                              */
     case 1:                       /* Seedy                                */
     default:
          return(AGRP_NEUTRAL);
     case 2:                       /* Outlaw                               */
     case 3:                       /* Criminal                             */
     case 4:                       /* Villain                              */
     case 5:                       /* FIEND                                */
          return(AGRP_EVIL);
     }
}

/*
Sorts a monster into an alignment group by its alignment code: Good
and Lawful Good are good; Evil, Chaotic Evil and Lawful Evil are evil;
Neutral, Neutral Evil and any unknown code count as neutral.  (Neutral
Evil counting as neutral is what the original does.)
*/
STATIC char                        /*   returns AGRP_GOOD/NEUTRAL/EVIL     */
get_monster_align_group(           /* alignment group of a monster         */
struct monster *km)                /*   the known-monster record           */
{
     switch (km->alignment) {
     case ALIGN_EVIL:
     case ALIGN_CHAOTICEVIL:
     case ALIGN_LAWFULEVIL:
          return(AGRP_EVIL);
     case ALIGN_NEUTRAL:
     case ALIGN_NEUTRALEVIL:
     default:
          return(AGRP_NEUTRAL);
     case ALIGN_GOOD:
     case ALIGN_LAWFULGOOD:
          return(AGRP_GOOD);
     }
}

/*
Fills a struct fighter with a player's combat numbers for one blow:
attack value (AV), defence value (DV), defence against the foe's
alignment, damage resistance (DR), dodge chance, critical hit chance,
damage range, energy cost and the hit and miss verbs.  It is called
before every blow a player strikes or receives (the four attack
functions of this file), and by display_attack_values() and
is_weapon_too_fast_for_user().

What goes in, in order:
  - the defence against good or evil foes ("style" is the opponent's
    alignment group), Shadow Stealth, critical chance, dodge;
  - the weapon: a martial-arts move (punch, kick, jumpkick, picked by
    the global atkmove) with damage from the move's ability, or the
    wielded weapon with its damage, speed, armour, accuracy, verbs and
    strength requirement, or bare fists;
  - strength bonuses to damage, the worn armour (its armour class, DR
    and accuracy, and its type, which weakens Protective Shield);
  - the attack value from class combat, level, accuracy, strength and
    agility (or, for a backstab, from stealth and agility);
  - the "Alter ..." totals of the player record, the backstab damage
    bonuses, group rank, blindness or blinding light, Protective
    Shield, the energy cost adjustments (encumbrance, speed bonus,
    casting in the same round, bash and smash) and the knock-down
    penalty.

As a side effect it sets the file's fastweapon flag when the blow is
fast enough for the speed bonus to the critical chance, and it clears
the player's weapon or worn item numbers whose item record no longer
exists.  Returns 1, or 0 when plr or ftr is NULL or the player's class
does not exist.
*/
char EXPORT
move_player_to_fighter(            /* a player's combat numbers            */
struct player *plr,                /*   the player                         */
struct fighter *ftr,               /*   receives the numbers               */
char style)                        /*   the opponent's AGRP_ group         */
{
     int i;                        /* worn-item slot                       */
     int strdmg;                   /* damage bonus from strength           */
     int val;                      /* second value of an ability           */
     int ac=0;                     /* armour class of weapon and armour    */
     int accuracy=0;               /* accuracy of weapon and armour        */
     int tooweak=0;                /* 1 = too weak for the weapon          */
     struct item *armr;            /* a worn item                          */
     struct item *wpn;             /* the wielded weapon                   */
     struct class *cls;            /* the player's class                   */
     struct mudmsg *hitmsg=NULL;   /* the weapon's hit verbs               */
     struct mudmsg *missmsg=NULL;  /* the weapon's miss verbs              */
     unsigned long av;             /* attack value being worked out        */
     unsigned long skill;          /* combat, level and accuracy term      */
     unsigned long training;       /* combat value times level root        */
     unsigned long eupct;          /* "Alter Energy Usage" percentage      */
     char leather=0;               /* wears leather armour                 */
     char chain=0;                 /* wears chainmail                      */
     char scale=0;                 /* wears scalemail                      */
     char plate=0;                 /* wears platemail                      */
     char *lightdesc;              /* light description (not used)         */
     unsigned char chosen;         /* verb variant picked for the actor    */
     int n;                        /* a bonus being worked out             */
#ifdef GCWINNT
     int root;                /* square root of the level             */
#else
     unsigned root;                /* square root of the level             */
#endif
     int shield;                   /* Protective Shield, after armour      */

     if (plr == NULL || ftr == NULL) {
          return(0);
     }

     /* start from nothing: 5 energy, 1-4 damage */
     ftr->av=0;
     ftr->dv=0;
     ftr->defalign=0;
     ftr->dr=0;
     ftr->expval=0;
     ftr->defmod=0;
     ftr->energy=5;
     ftr->mindmg=1;
     ftr->maxdmg=4;

     /*
     Defence against the opponent's alignment, when the opponent is in
     another group than the player.  (sic) There is no break after the
     AGRP_GOOD case, so against a good foe the "defence against Good"
     value is at once replaced by the "defence against Evil" one.
     */
     if (get_user_align_group(plr) != style) {
          switch (style) {
          case AGRP_GOOD:
               ftr->defalign=get_user_ability_value(ABL_DEFVSGOOD,-1,plr,0,
                                                    NULL);
          case AGRP_EVIL:
               ftr->defalign=get_user_ability_value(ABL_DEFVSEVIL,-1,plr,0,
                                                    NULL);
          }
     }

     /* Shadow Stealth adds 10 to that defence, whatever the foe */
     if (user_has_ability(ABL_SHADOWSTEALTH,-1,plr)) {
          ftr->defalign+=10;
     }

     /* critical hit chance: martial-arts base plus bonuses, at least 1 */
     ftr->crit=max(1,plr->mabase+plr->critbonus);

     /*
     Dodge: the Dodge ability plus a fifth of charm above 50, a fifth of
     the level and a third of agility above 50.  The dead cannot dodge.
     */
     if (plr->hp > 0) {
          ftr->dodge=get_user_ability_value(ABL_DODGE,-1,plr,0,NULL);
          ftr->dodge+=(int)(plr->cha-50)/5+(int)(plr->level/5)
                     +(int)(plr->agi-50)/3;
     }
     else {
          ftr->dodge=-1;
     }

     /* the class gives the combat value */
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          internal_error(spr("Class %d does not exist in moveplayertofighter",
                             plr->class),-1);
          return(0);
     }

     /*
     The weapon.  The martial-arts moves cost a fixed speed figure (more
     when the player is slowed) and take their damage from the move's
     ability and the level; a weapon brings its own figures; without one
     the player fights with his fists.  The speed figures given to
     compute_energy_used() below are, normal / slowed (ST2_SLOWED):
     punch 1150 / 1750, kick 1400 / 2000, jumpkick 1900 / 2650, fists
     1200 / 1800; a weapon uses its own speed, times 3/2 when slowed.
     Below level 20 the damage grows with the level; from level 20 it
     stays at the level-20 figure (the "20" in the formulas).
     */
     if (atkmove == MOVE_PUNCH) {
          ftr->energy=compute_energy_used(plr->maxenergy,cls->combat,
                         plr->level,(plr->status2&ST2_SLOWED) ? 1750 : 1150,
                         plr->agi,0);
          strcpy(ftr->weapon,"fists of fury");
          n=get_user_ability_value(ABL_PUNCH,-1,plr,0,NULL);
          if (plr->level < 20) {
               ftr->mindmg=plr->level*n/8+2;
               ftr->maxdmg=(plr->level+3)*n/4+6;
          }
          else {
               ftr->mindmg=n*20/8+2;
               ftr->maxdmg=n*23/4+6;
          }
          strcpy(ftr->hitverbs[0],get_component_string("punch",0,&chosen));
          strcpy(ftr->hitverbs[1],get_component_string("punches",chosen,NULL));
          strcpy(ftr->hitverbs[2],get_component_string("punches",chosen,NULL));
     }
     else if (atkmove == MOVE_KICK) {
          ftr->energy=compute_energy_used(plr->maxenergy,cls->combat,
                         plr->level,(plr->status2&ST2_SLOWED) ? 2000 : 1400,
                         plr->agi,0);
          strcpy(ftr->weapon,"lightning feet");
          n=get_user_ability_value(ABL_KICK,-1,plr,0,NULL);
          if (plr->level < 20) {
               ftr->mindmg=plr->level*n/8+2;
               ftr->maxdmg=plr->level*n/6+7;
          }
          else {
               ftr->mindmg=n*20/8+2;
               ftr->maxdmg=n*20/6+7;
          }
          strcpy(ftr->hitverbs[0],get_component_string("kick",0,&chosen));
          strcpy(ftr->hitverbs[1],get_component_string("kicks",chosen,NULL));
          strcpy(ftr->hitverbs[2],get_component_string("kicks",chosen,NULL));
     }
     else if (atkmove == MOVE_JUMPKICK) {
          ftr->energy=compute_energy_used(plr->maxenergy,cls->combat,
                         plr->level,(plr->status2&ST2_SLOWED) ? 2650 : 1900,
                         plr->agi,0);
          strcpy(ftr->weapon,"flying feet");
          n=get_user_ability_value(ABL_JUMPKICK,-1,plr,0,NULL);
          if (plr->level < 20) {
               ftr->mindmg=plr->level*n/8+2;
               ftr->maxdmg=plr->level*n/6+8;
          }
          else {
               ftr->mindmg=n*20/8+2;
               ftr->maxdmg=n*20/6+8;
          }
          strcpy(ftr->hitverbs[0],get_component_string("jumpkick",0,&chosen));
          strcpy(ftr->hitverbs[1],get_component_string("jumpkicks",chosen,
                                                       NULL));
          strcpy(ftr->hitverbs[2],get_component_string("jumpkicks",chosen,
                                                       NULL));
     }
     else if (plr->weapon != 0) {
          wpn=get_item_data(plr->weapon);
          if (wpn != NULL) {
               /* the weapon's armour class, damage and energy cost */
               ac=wpn->ac;
               ftr->mindmg=wpn->mindmg;
               ftr->maxdmg=wpn->maxdmg;
               ftr->energy=compute_energy_used(plr->maxenergy,cls->combat,
                              plr->level,(plr->status2&ST2_SLOWED)
                              ? wpn->speed*3/2 : wpn->speed,plr->agi,
                              wpn->energy);
               /*
               A weapon too heavy for the player's strength costs more:
               1.5% more energy for each point of strength missing
               (cost*(missing*3+200)/200).  It also rules out the speed
               bonus to the critical chance further down.
               */
               if (wpn->strreq > plr->str) {
                    ftr->energy=ftr->energy*(((long)wpn->strreq-plr->str)*3
                                +200)/200;
                    tooweak=1;
               }
               accuracy=wpn->accuracy;
               strcpy(ftr->weapon,wpn->name);
               /*
               The weapon's hit verbs, from its WCCMSG record.  (sic) The
               three assignments store a terminator where the string
               already ends, so they change nothing.
               */
               if (wpn->hitmsg != 0) {
                    hitmsg=get_message_data(wpn->hitmsg);
                    if (hitmsg != NULL) {
                         hitmsg->msgs[0][strlen(hitmsg->msgs[0])]='\0';
                         hitmsg->msgs[1][strlen(hitmsg->msgs[1])]='\0';
                         hitmsg->msgs[2][strlen(hitmsg->msgs[2])]='\0';
                         strcpy(ftr->hitverbs[0],
                                get_component_string(hitmsg->msgs[0],0,
                                                     &chosen));
                         strcpy(ftr->hitverbs[1],
                                get_component_string(hitmsg->msgs[1],chosen,
                                                     NULL));
                         strcpy(ftr->hitverbs[2],
                                get_component_string(hitmsg->msgs[2],chosen,
                                                     NULL));
                    }
               }
               /* no hit verbs of its own: plain "attack" */
               if (hitmsg == NULL) {
                    strcpy(ftr->hitverbs[0],get_component_string("attack",0,
                                                                 &chosen));
                    strcpy(ftr->hitverbs[1],get_component_string("attacks",
                                                         chosen,NULL));
                    strcpy(ftr->hitverbs[2],get_component_string("attacks",
                                                         chosen,NULL));
               }
               /* the weapon's miss verbs, the same way */
               if (wpn->missmsg != 0) {
                    missmsg=get_message_data(wpn->missmsg);
                    if (missmsg != NULL) {
                         missmsg->msgs[0][strlen(missmsg->msgs[0])]='\0';
                         missmsg->msgs[1][strlen(missmsg->msgs[1])]='\0';
                         missmsg->msgs[2][strlen(missmsg->msgs[2])]='\0';
                         strcpy(ftr->missverbs[0],
                                get_component_string(missmsg->msgs[0],0,
                                                     &chosen));
                         strcpy(ftr->missverbs[1],
                                get_component_string(missmsg->msgs[1],chosen,
                                                     NULL));
                         strcpy(ftr->missverbs[2],
                                get_component_string(missmsg->msgs[2],chosen,
                                                     NULL));
                    }
               }
          }
          else {
               /* the weapon's item record is gone: fight bare-handed */
               ftr->energy=compute_energy_used(plr->maxenergy,cls->combat,
                              plr->level,(plr->status2&ST2_SLOWED) ? 1800
                              : 1200,plr->agi,0);
               plr->weapon=0L;
               strcpy(ftr->weapon,"fists");
               strcpy(ftr->hitverbs[0],get_component_string("punch",0,
                                                            &chosen));
               strcpy(ftr->hitverbs[1],get_component_string("punches",chosen,
                                                            NULL));
               strcpy(ftr->hitverbs[2],get_component_string("punches",chosen,
                                                            NULL));
          }
     }
     else {
          /* no weapon wielded: fists */
          ftr->energy=compute_energy_used(plr->maxenergy,cls->combat,
                         plr->level,(plr->status2&ST2_SLOWED) ? 1800 : 1200,
                         plr->agi,0);
          strcpy(ftr->weapon,"fists");
          strcpy(ftr->hitverbs[0],get_component_string("punch",0,&chosen));
          strcpy(ftr->hitverbs[1],get_component_string("punches",chosen,NULL));
          strcpy(ftr->hitverbs[2],get_component_string("punches",chosen,NULL));
     }

     /* a backstab "surprise"s: "surprise stab", "surprise stabs" */
     if (atkmove == MOVE_BACKSTAB) {
          strcpy(ftr->hitverbs[0],spr("surprise %s",ftr->hitverbs[0]));
          strcpy(ftr->hitverbs[1],spr("surprise %s",ftr->hitverbs[1]));
          strcpy(ftr->hitverbs[2],spr("surprise %s",ftr->hitverbs[2]));
     }

     /*
     Miss verbs when the weapon has none of its own: with a weapon the
     hit verbs are used again, bare hands "swing at".
     */
     if (missmsg == NULL) {
          if (plr->weapon != 0) {
               strcpy(ftr->missverbs[0],ftr->hitverbs[0]);
               strcpy(ftr->missverbs[1],ftr->hitverbs[1]);
               strcpy(ftr->missverbs[2],ftr->hitverbs[2]);
          }
          else {
               strcpy(ftr->missverbs[0],get_component_string("swing at",0,
                                                             &chosen));
               strcpy(ftr->missverbs[1],get_component_string("swings at",
                                                             chosen,NULL));
               strcpy(ftr->missverbs[2],get_component_string("swings at",
                                                             chosen,NULL));
          }
     }

     /*
     Strength: every 10 points of strength above 50 add 1 to the most
     damage (below 50 it takes 1 off for every 10 missing), and every 10
     points above 100 add 2 to the least damage.  The least damage never
     exceeds the most, and neither goes below 0.
     */
     strdmg=((int)plr->str-50)/10;
     ftr->maxdmg+=strdmg;
     if ((int)(plr->str-100)/10*2 > 0) {
          ftr->mindmg+=(int)(plr->str-100)/10*2;
     }
     if (ftr->mindmg > ftr->maxdmg) {
          ftr->mindmg=ftr->maxdmg;
     }
     if (ftr->mindmg < 0) {
          ftr->mindmg=0;
     }
     if (ftr->maxdmg < 0) {
          ftr->maxdmg=0;
     }

     /*
     The worn armour: each piece adds its armour class, damage
     resistance and accuracy, and its type is noted for the Protective
     Shield below.  Slots whose item record is gone are cleared.
     */
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] != 0) {
               armr=get_item_data(plr->worn[i]);
               if (armr != NULL && armr->type == ITEM_ARMOUR) {
                    ac=ac+armr->ac;
                    ftr->dr=ftr->dr+armr->dr;
                    accuracy+=armr->accuracy;
                    switch (armr->armtype) {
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
               else if (armr == NULL) {
                    plr->worn[i]=0L;
               }
          }
     }

     /*
     The attack value.  A normal blow:

          skill    = (combat-1)*2 + level/2 + accuracy/2
          training = (combat-1) * whole square root of the level
          AV       = (skill+training)*2 + (str-50)/3 + (agi-50)/6

     where accuracy (at least 1) is that of weapon and armour, plus 12 to
     15 when the player carries less than 33% of his capacity and is
     alive (the lighter the load the bigger the bonus; the same light
     load adds 7 to 10 to the dodge chance).  A backstab counts the
     average of stealth and agility instead, 5 more when the player
     has both race and class stealth, 15 less with race stealth alone,
     plus half the Backstab AV ability, and 10 less when the player has
     been spotted.  The blow type tested here is atkmove.
     */
     if (atkmove != MOVE_BACKSTAB) {
          root=0;                  /* whole square root of the level       */
          if (accuracy == 0) {
               accuracy=1;
          }
          if (plr->encumpct < 33 && plr->hp > 0) {
               accuracy+=15-plr->encumpct/10;
               ftr->dodge+=10-plr->encumpct/10;
          }
          skill=(cls->combat-1)*2+plr->level/2+accuracy/2;
          for (;;) {
               if ((root+1)*(root+1) > plr->level) {
                    training=(cls->combat-1)*root;
                    break;
               }
               root++;
          }
          av=(skill+training)*2+(plr->str-50L)/3+(plr->agi-50L)/6;
          ftr->av=(int)av;
     }
     else {
          av=(plr->stealth+plr->agi)/2;
          if (plr->flags&PF_RACESTEALTH) {
               if (plr->flags&PF_CLASSSTEALTH) {
                    av+=5;
               }
               else {
                    av-=15;
               }
          }
#ifdef GCWINNT
          av+=get_user_ability_value(ABL_BACKSTABAV,-1,plr,0,NULL)/2;
          ftr->av=av;
#else
          ftr->av=get_user_ability_value(ABL_BACKSTABAV,-1,plr,0,NULL)/2
                 +(int)av;
#endif
          if (plr->status&ST_SPOTTED) {
               ftr->av=ftr->av-10;
          }
     }

     /*
     Defence value: a tenth of the armour class; against a backstab the
     average of that and the player's perception instead (a backstab
     goes for the gaps in the armour).
     */
     if (atkmove != MOVE_BACKSTAB) {
          ftr->dv=ac/10;
     }
     else {
          ftr->dv=(ac/10+plr->perception)/2;
     }

     /*
     The "Alter ..." totals kept in the player record: attack value,
     defence value (only a quarter of it counts against a backstab),
     most damage and damage resistance (raised by the DR percentage).
     */
     ftr->av+=plr->avbonus;
     if (atkmove == MOVE_BACKSTAB) {
          ftr->dv+=plr->acbonus/4;
     }
     else {
          ftr->dv+=plr->acbonus;
     }
     ftr->maxdmg+=plr->dmgbonus;
     ftr->dr+=plr->drbonus;
     ftr->dr=(plr->drpct+100L)*ftr->dr/100;

     /* martial-arts moves: their "Alter ... AV" and "... DMG" abilities */
     switch (atkmove) {
     case MOVE_PUNCH:
          ftr->av+=get_user_ability_value(ABL_PUNCHAV,-1,plr,ABL_PUNCHDMG,
                                          &val);
          ftr->mindmg+=val;
          ftr->maxdmg+=val;
          break;
     case MOVE_KICK:
          ftr->av+=get_user_ability_value(ABL_KICKAV,-1,plr,ABL_KICKDMG,&val);
          ftr->mindmg+=val;
          ftr->maxdmg+=val;
          break;
     case MOVE_JUMPKICK:
          ftr->av+=get_user_ability_value(ABL_JUMPKICKAV,-1,plr,
                                          ABL_JUMPKICKDMG,&val);
          ftr->mindmg+=val;
          ftr->maxdmg+=val;
          break;
     }

     /*
     A backstab costs the whole round's energy and does much more damage:
     twice the normal damage plus twice the level plus a tenth of the
     stealth plus the Backstab Min./Max. Damage abilities, cut to 75%
     for a race-only stealth, then raised by level percent.  Any other
     blow has its cost changed by the "Alter Energy Usage" percentage.
     Note that this test reads atktype, while the attack value above
     reads atkmove.  The two normally hold the same number, but
     cmd_backstab() (LJNCMDA.C) sets atktype to backstab and atkmove to
     a normal blow when the wielded weapon is not made for backstabbing:
     then the damage bonus and the whole-round cost still apply but the
     attack and defence values are the ordinary ones.
     */
     if (atktype == MOVE_BACKSTAB) {
          ftr->energy=plr->maxenergy;
          av=plr->level*2;
          av+=plr->stealth/10;
          ftr->mindmg=ftr->mindmg*2+(int)av
                     +get_user_ability_value(ABL_BACKSTABMIN,-1,plr,
                                             ABL_BACKSTABMAX,&val);
#ifdef GCWINNT
          av+=ftr->maxdmg*2;
          av+=val;
          ftr->maxdmg=av;
#else
          ftr->maxdmg=ftr->maxdmg*2+(int)av+val;
#endif
          if ((plr->flags&PF_RACESTEALTH) && !(plr->flags&PF_CLASSSTEALTH)) {
               ftr->mindmg=ftr->mindmg*75/100;
               ftr->maxdmg=ftr->maxdmg*75/100;
          }
          av=plr->level;
          ftr->mindmg=ftr->mindmg*(av+100)/100;
          ftr->maxdmg=ftr->maxdmg*(av+100)/100;
     }
     else {
          /*
          (sic) The int is widened to an unsigned long, so a negative
          "Alter Energy Usage" would pass this test as a huge number and
          give a nonsense cost; only positive percentages are meant.
          */
          eupct=plr->energyuse;
          if (eupct > 0) {
#ifdef GCWINNT
               ftr->energy=eupct*ftr->energy/100;
#else
               ftr->energy=ftr->energy*eupct/100;
#endif
          }
     }

     /*
     Group rank (player.rank: 1 front, 2 back): the front rank attacks
     better (+15 AV) but defends worse (-10 defence against alignment),
     the back rank the other way round (-10 AV, +15).  A jumpkick keeps
     its AV.  Rank 0 (no group) changes nothing.  (sic) There is no
     break after the front-rank case, so a front-rank player also gets
     the back-rank change: +5 AV and +5 defence in all.  Any other rank
     value counts as the front rank.
     */
     switch (plr->rank) {
     case 0:
          break;
     case 1:
     default:
          if (atkmove != MOVE_JUMPKICK) {
               ftr->av+=15;
          }
          ftr->defalign-=10;
     case 2:
          if (atkmove != MOVE_JUMPKICK) {
               ftr->av-=10;
          }
          ftr->defalign+=15;
     }

     /* blind, or standing in a light level above 900: -10 AV and defence */
     if ((plr->status&ST_BLIND) || get_light_level(-1,plr,&lightdesc) > 900) {
          ftr->av-=10;
          ftr->defalign-=10;
     }

     /*
     Protective Shield adds to the defence value, less through metal
     armour: a quarter with platemail, a third with chain or scale, half
     with leather.  Against a backstab only a quarter of what is left
     counts.
     */
     shield=plr->shield;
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
          if (atkmove == MOVE_BACKSTAB) {
               ftr->dv+=shield/4;
          }
          else {
               ftr->dv+=shield;
          }
     }
     ftr->defmod=plr->defmod;

     /* encumbrance: from 75% of the cost unloaded to 125% fully loaded */
     ftr->energy=ftr->energy*(plr->encumpct/2+75)/100;

     /*
     A fast blow (under 200 energy, before the minimum of 200 is applied
     at the end) by a player who is not too heavily loaded and strong
     enough for the weapon raises the critical chance by up to 20 (the
     faster the blow the more; half as much from 33% encumbrance up),
     and is remembered in fastweapon for is_weapon_too_fast_for_user().
     */
     if (ftr->energy < 200 && plr->encumpct <= 66 && !tooweak) {
#ifdef GCWINNT
          n=200-ftr->energy;
          n+=(plr->agi-50)/10;
#else
          n=200-(int)ftr->energy+(int)(plr->agi-50)/10;
#endif
          if (n > 20) {
               n=20;
          }
          if (plr->encumpct < 33) {
               ftr->crit+=n;
          }
          else if (plr->encumpct >= 33) {
               ftr->crit+=n/2;
          }
          fastweapon=1;
     }

     /* attacking after casting in the same round costs 10% more */
     if (atkmove != MOVE_BACKSTAB && !(plr->settings&PS_CANCAST)) {
          ftr->energy=ftr->energy*110/100;
     }

     /* a bash costs double, a smash the whole round */
     if (atkmove == MOVE_BASH) {
          ftr->energy*=2;
     }
     else if (atkmove == MOVE_SMASH) {
          ftr->energy=plr->maxenergy;
     }

     /* knocked down: AV and DV drop by the smash penalty, not below 0 */
     if (plr->status2&ST2_KNOCKEDDOWN) {
          if (ftr->av < smashpenalty) {
               ftr->av=0;
          }
          else {
               ftr->av-=smashpenalty;
          }
          if (ftr->dv < smashpenalty) {
               ftr->dv=0;
          }
          else {
               ftr->dv-=smashpenalty;
          }
     }

     /* every blow costs at least 200 and at most a whole round */
     if (ftr->energy < 200) {
          ftr->energy=200;
     }
     if (plr->maxenergy < ftr->energy) {
          ftr->energy=plr->maxenergy;
     }
     return(1);
}

/*
Tells whether the player's ordinary attack with the weapon he holds
would be fast enough for the speed bonus to the critical chance (see
move_player_to_fighter(); under 200 energy, not too encumbered, not
too weak for the weapon).  It works out a throw-away fighter for a
normal attack and returns the fastweapon flag that leaves behind:
1 or 0.  Note that it sets the globals atkmove and atktype to a normal
attack.  Called by ready_weapon() (LJNSUPP, 25:34FB).
*/
char EXPORT
is_weapon_too_fast_for_user(       /* would the attack be a fast one?      */
struct player *plr)                /*   the player                         */
{
     struct fighter ftr;           /* scratch copy, thrown away            */

     fastweapon=0;
     atktype=atkmove=MOVE_NORMAL;
     move_player_to_fighter(plr,&ftr,get_user_align_group(plr));
     if (fastweapon) {
          return(1);
     }
     return(0);
}

/*
The sysop's view of a player's combat numbers (called from cmd_sysop(),
LJNCMDB, 23:3605): works them out against an opponent of the player's
own alignment group and shows AV, DV, DR, dodge, energy per attack,
damage range and critical chance to the sysop (the current user).  The
kind of blow is whatever atkmove holds at that moment (normally the
last attack that was struck, so the figures can be those of a punch or
a backstab).  Nothing is shown when there is no such player.  Uses
atkftr as its work area.
*/
void EXPORT
display_attack_values(             /* show a player's AV/DV to the sysop   */
int unum)                          /*   channel of the player to show      */
{
     struct player *plr;           /* that player                          */

     plr=get_player(unum);
     if (plr != NULL) {
          move_player_to_fighter(plr,&atkftr,get_user_align_group(plr));
          prf(ANSI_CLRLINE);
          prf(ANSI_BOLD ANSI_FGRED);
          prf("AV %-5d DV %-5d ",atkftr.av,atkftr.dv);
          prf("DR %-5d DG %-4d ",atkftr.dr,atkftr.dodge);
          /* the energy is a long; only its low word is passed */
          prf("EU %-5d D %5d/%-5d CR %3d\r",(int)atkftr.energy,
              atkftr.mindmg,atkftr.maxdmg,atkftr.crit);
          tell_user(usrnum);
     }
}

/*
Fills in a struct fighter for an active monster, as one side of the
blow about to be worked out.  attack picks which of the monster's
attack slots (0..NMONATTACKS-1) it uses this time: the slot gives the
accuracy (the attack value), the damage range and the energy cost.  The
defence value is the monster's armour class (halved and mixed with its
backstab defence when the blow is a backstab), and the monster's
abilities then adjust every number.  The weapon it wields gives the
weapon name and the hit and miss verbs.  style is the opponent's
alignment group (AGRP_xxx), which decides the "defence against good or
evil" bonus.  Called by attack_user_monster() (9:3AC5, 9:4011,
9:4EC3), attack_monster_user() (9:542D) and attack_monster_monster()
(9:6518, 9:6532).  Returns 1 when the fighter was filled in, 0 when a
pointer is NULL or the monster has no known-monster record.
*/
char EXPORT
move_monster_to_fighter(           /* set up a monster for one blow        */
struct actmon *mon,                /*   the active monster                 */
struct fighter *ftr,               /*   fighter to fill in                 */
int attack,                        /*   attack slot to use, 0..4           */
char style)                        /*   opponent's alignment group         */
{
     struct item *itm;             /* the monster's weapon                 */
     struct mudmsg *hitmsg=NULL,*missmsg=NULL; /* its hit and miss verbs   */
     struct monster *kmon;         /* the monster's master record          */
     unsigned long euse;           /* "Alter Energy Usage" percentage      */
     int dmgadj;                   /* "Alter Damage" value                 */
#ifndef GCWINNT

#endif
     /*
     Nothing to do without both records, or without the monster's
     known-monster (master) record: that holds the attack slots.
     */
     if (mon == NULL || ftr == NULL) {
          return(0);
     }
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /*
     Defence against the opponent's alignment.  It only counts when the
     opponent is in a different alignment group from the monster.
     */
     ftr->defalign=0;
     if (get_monster_align_group(kmon) != style) {
          switch (style) {
          case AGRP_GOOD:
               ftr->defalign=get_monster_ability_value(ABL_DEFVSGOOD,0L,
                                                       mon,kmon);
#ifdef GCWINNT
          /* (sic) no break: the value is overwritten at once by the */
          /* "defence against evil" value of the next case, so the   */
          /* good bonus never counts (a missing break, inferred)     */
#else
               /* (sic) no break: the value is overwritten at once by the */
               /* "defence against evil" value of the next case, so the   */
               /* good bonus never counts (a missing break, inferred)     */
#endif
          case AGRP_EVIL:
               ftr->defalign=get_monster_ability_value(ABL_DEFVSEVIL,0L,
                                                       mon,kmon);
          }
     }
#ifndef GCWINNT

#endif
     /* a monster with Shadow Stealth is 10 points harder to hit */
     if (monster_has_ability(ABL_SHADOWSTEALTH,0,mon,kmon)) {
          ftr->defalign+=10;
     }
#ifndef GCWINNT

#endif
     /*
     The weapon: its name, and the three hit and miss verb texts ("you
     slash", "slashes you", "slashes") from the WCCMSG records the item
     names.
     */
     if (mon->weapon != 0L) {
          itm=get_item_data(mon->weapon);
          if (itm != NULL) {
               strcpy(ftr->weapon,itm->name);
               if (itm->hitmsg != 0L) {
                    hitmsg=get_message_data(itm->hitmsg);
                    if (hitmsg != NULL) {
                         strcpy(ftr->hitverbs[0],hitmsg->msgs[0]);
                         strcpy(ftr->hitverbs[1],hitmsg->msgs[1]);
                         strcpy(ftr->hitverbs[2],hitmsg->msgs[2]);
                    }
               }
               /* no hit message: blank hit verbs */
               if (hitmsg == NULL) {
                    ftr->hitverbs[0][0]='\0';
                    ftr->hitverbs[1][0]='\0';
                    ftr->hitverbs[2][0]='\0';
               }
               if (itm->missmsg != 0L) {
                    missmsg=get_message_data(itm->missmsg);
                    if (missmsg != NULL) {
                         strcpy(ftr->missverbs[0],missmsg->msgs[0]);
                         strcpy(ftr->missverbs[1],missmsg->msgs[1]);
                         strcpy(ftr->missverbs[2],missmsg->msgs[2]);
                    }
               }
          }
          else {
               /* the weapon item is not in the item file: as if unarmed */
               ftr->weapon[0]='\0';
               ftr->hitverbs[0][0]='\0';
               ftr->hitverbs[1][0]='\0';
               ftr->hitverbs[2][0]='\0';
          }
     }
     else {
          /* no weapon: no weapon name and no hit verbs (the same as   */
          /* the "item record missing" case above; the compiler keeps  */
          /* only one copy of these four lines)                        */
          ftr->weapon[0]='\0';
          ftr->hitverbs[0][0]='\0';
          ftr->hitverbs[1][0]='\0';
          ftr->hitverbs[2][0]='\0';
     }
#ifndef GCWINNT

#endif
     /* without a miss message the miss verbs are the hit verbs */
     if (missmsg == NULL) {
          strcpy(ftr->missverbs[0],ftr->hitverbs[0]);
          strcpy(ftr->missverbs[1],ftr->hitverbs[1]);
          strcpy(ftr->missverbs[2],ftr->hitverbs[2]);
     }
#ifndef GCWINNT

#endif
     /* attack value: the accuracy of the chosen attack slot */
     ftr->av=kmon->atkaccs[attack];
#ifndef GCWINNT

#endif
     /*
     Defence value: the armour class.  Against a backstab it is the
     average of half the armour class and twice the monster's backstab
     defence.
     */
     if (atkmove == MOVE_BACKSTAB) {
          ftr->dv=(mon->ac/2+kmon->bsdefense*2)/2;
     }
     else {
          ftr->dv=mon->ac;
     }
#ifndef GCWINNT

#endif
     /* damage resistance, kept in tenths */
     ftr->dr=mon->dr*10;
#ifndef GCWINNT

#endif
     /* experience for beating it: its experience times its level */
     ftr->expval=mon->exp*mon->level;
#ifndef GCWINNT

#endif
     /* energy cost and damage range of the chosen attack slot */
     ftr->energy=kmon->atkenergies[attack];
     ftr->mindmg=kmon->atkmins[attack];
     ftr->maxdmg=kmon->atkmaxs[attack];
#ifndef GCWINNT

#endif
     /* monsters dodge only through the Dodge ability, and never land */
     /* a critical hit                                                 */
     ftr->dodge=get_monster_ability_value(ABL_DODGE,0L,mon,kmon);
     ftr->crit=0;
#ifndef GCWINNT

#endif
     /* the three "Alter AV" abilities (bless, curse, third) */
     ftr->av+=get_monster_ability_value(ABL_AVBLESS,0L,mon,kmon);
     ftr->av+=get_monster_ability_value(ABL_AVCURSE,0L,mon,kmon);
     ftr->av+=get_monster_ability_value(ABL_AVTHIRD,0L,mon,kmon);
#ifndef GCWINNT

#endif
     /* "Alter Defence Value" */
     ftr->dv+=get_monster_ability_value(ABL_DEFENCE,0L,mon,kmon);
#ifndef GCWINNT

#endif
     /* "Alter Damage" moves both ends of the damage range */
     dmgadj=get_monster_ability_value(ABL_DAMAGE,0L,mon,kmon);
     ftr->mindmg+=dmgadj;
     ftr->maxdmg+=dmgadj;
#ifndef GCWINNT

#endif
     /* "Alter Damage Resistance", and the "Defence Modifier" that */
     /* calculate_attack() adds to the attacker's hit chance       */
     ftr->dr+=get_monster_ability_value(ABL_DAMAGERESIST,0L,mon,kmon);
     ftr->defmod=get_monster_ability_value(ABL_DEFENCEMOD,0L,mon,kmon);
#ifndef GCWINNT

#endif
     /*
     "Alter Energy Usage" scales the attack's energy cost by a
     percentage, but never above the energy the monster has per round.
     (sic) A negative value becomes a huge unsigned number here and so
     counts as well (the test is unsigned: euse > 0); the cap then
     brings the cost down to the monster's whole energy per round.
     */
     euse=get_monster_ability_value(ABL_ENERGYUSE,0L,mon,kmon);
     if (euse > 0) {
#ifdef GCWINNT
          ftr->energy=euse*ftr->energy/100;
#else
          ftr->energy=ftr->energy*euse/100;
#endif
          if (kmon->energy < ftr->energy) {
               ftr->energy=kmon->energy;
          }
     }
#ifndef GCWINNT

#endif
     /*
     A monster with the attack penalty flag fights worse: the penalty
     (smashpenalty, LJNBUFF) comes off both its attack and its defence
     value, which never drop below 0.
     */
     if (mon->flags&AMF_ATKPEN) {
          if (ftr->av < smashpenalty) {
               ftr->av=0;
          }
          else {
               ftr->av-=smashpenalty;
          }
          if (ftr->dv < smashpenalty) {
               ftr->dv=0;
          }
          else {
               ftr->dv-=smashpenalty;
          }
     }
     return(1);
}

/*
Works out one blow: does the attacker atk hit the defender def, and for
how much?  Both fighters must have been filled in first
(move_player_to_fighter(), move_monster_to_fighter()).  The steps:
  1. The kind of blow (atkmove) gives a modifier to the hit chance and
     a damage bonus in percent; bash, smash, backstab and move 8 can
     never be critical hits.
  2. The hit chance comes from the attacker's attack value and the
     defender's defence value, limited to 10..99%; a backstab simply
     uses AV minus DV.
  3. If the roll (1..100) is under the hit chance the blow lands: it
     may be a critical hit (double to quadruple damage), the damage is
     rolled in the attacker's range less a tenth of the defender's
     damage resistance, and the defender then gets a chance to dodge.
The result goes into atkresult, whose address is returned (NULL when a
fighter pointer is NULL).  Side effects: the attacker's damage range
and critical chance in atk are changed.  Called by the four attack
functions (9:2ADB, 9:4188, 9:554E, 9:6545).
*/
struct atkres * EXPORT
calculate_attack(                  /* roll one blow of a melee round       */
struct fighter *atk,               /*   the attacker                       */
struct fighter *def)               /*   the defender                       */
{
     int hitmod,dmgbonus;          /* the move's hit modifier, damage % */
     long hitchance,dodgechance;   /* percentages, 0..99 or 0..95          */
     int roll;                     /* the hit roll, 1..100                 */
     long atkpower;                /* (AV+hitmod) squared over 140         */
#ifndef GCWINNT

#endif
     /* start from a clean result: a miss for no damage */
     atkresult.damage=0;
     atkresult.rolled=0;
     atkresult.poison=0;
     atkresult.exp=0L;
     atkresult.energy=0;
     atkresult.kind=ATK_MISS;
     if (atk == NULL || def == NULL) {
          return(NULL);
     }
#ifndef GCWINNT

#endif
     /*
     The kind of blow: hitmod is added to the hit calculation, dmgbonus
     is a damage bonus in percent.  Kick and jumpkick hit harder; bash,
     smash and move 8 hit harder (bash and smash also multiply the
     damage further down) but less often.  Backstab, bash, smash and
     move 8 can never be critical hits.  A plain attack (5) and any
     other value get no modifier.
     */
     switch (atkmove) {
#ifdef GCWINNT
     default:
               hitmod=0;
               dmgbonus=0;
               break;
#endif
     case MOVE_PUNCH:
#ifdef GCWINNT
               hitmod=0;
               dmgbonus=0;
               break;
#else
     default:
          hitmod=0;
          dmgbonus=0;
          break;
#endif
     case MOVE_KICK:
          hitmod=0;
          dmgbonus=33;
          break;
     case MOVE_JUMPKICK:
          hitmod=0;
          dmgbonus=66;
          break;
     case MOVE_BASH:
          hitmod=-15;
          dmgbonus=10;
          atk->crit=0;
          break;
     case MOVE_SMASH:
          hitmod=-25;
          dmgbonus=20;
          atk->crit=0;
          break;
     case MOVE_UNUSED8:            /* no command found sets this move      */
          hitmod=-75;
          dmgbonus=125;
          atk->crit=0;
          break;
     case MOVE_BACKSTAB:
          hitmod=0;
          dmgbonus=0;
          atk->crit=0;
          break;
     }
#ifndef GCWINNT

#endif
     /* the defender's "Defence Modifier" ability value is added to   */
     /* the attacker's modifier (a positive value makes it easier to  */
     /* hit, a negative one harder)                                   */
     hitmod+=def->defmod;
#ifndef GCWINNT

#endif
     /* the damage bonus raises both ends of the damage range */
     if (dmgbonus != 0) {
          atk->mindmg=(long)atk->mindmg*((long)dmgbonus+100)/100;
          atk->maxdmg=(long)atk->maxdmg*((long)dmgbonus+100)/100;
     }
#ifndef GCWINNT

#endif
     /* the energy this blow costs (only the low word is kept), and */
     /* the hit roll, 1..100                                        */
     atkresult.energy=atk->energy;
     roll=genrdn(1,100);
#ifndef GCWINNT

#endif
     /*
     The hit chance in percent.  A defender with a negative dodge
     rating (a penalty) is, with a chance of about that many percent,
     caught off guard: then the blow is all but certain (99%).  A
     backstab is the attacker's attack value less the defender's
     defence value.  Otherwise the attack power is (AV+hitmod) squared,
     divided by 140, and the hit chance is 100 less the defence power,
     (DV+defalign) squared, divided by the attack power; without any
     attack power it is 5%.
     */
     if (def->dodge < 0 && genrdn(0,100) > def->dodge+100) {
          hitchance=99;
     }
     else if (atkmove == MOVE_BACKSTAB) {
          hitchance=(long)atk->av-def->dv;
     }
     else {
          atkpower=((long)atk->av+hitmod)*((long)atk->av+hitmod)/14/10;
          if (atkpower != 0) {
               hitchance=100-((long)def->dv+def->defalign)
                             *((long)def->dv+def->defalign)/atkpower;
          }
          else {
               hitchance=5;
          }
     }
#ifndef GCWINNT

#endif
     /* there is always at least a 10% chance to hit, and never 100% */
     if (hitchance < 10) {
          hitchance=10;
     }
     else if (hitchance > 99) {
          hitchance=99;
     }
#ifndef GCWINNT

#endif
     /* critical hit chances over 40% count only a third above 40 */
     if (atk->crit > 40) {
          atk->crit=(atk->crit-40)/3+40;
     }
#ifndef GCWINNT

#endif
     /* the roll decides whether the blow lands at all */
     if (roll < hitchance) {
          /*
          A critical hit makes the damage range run from twice the old
          maximum to four times the old maximum (bash and smash are
          checked again here, though their critical chance was already
          set to 0 above).
          */
          if (genrdn(0,100) < atk->crit && atkmove != MOVE_SMASH
           && atkmove != MOVE_BASH) {
               atkresult.kind=ATK_CRITICAL;
               atk->mindmg=atk->maxdmg*2;
               atk->maxdmg*=4;
          }
          if (atk->mindmg > atk->maxdmg) {
               atk->maxdmg=atk->mindmg;
          }
#ifndef GCWINNT

#endif
          /*
          Roll the damage in the range (genrdn(0,n) gives 0..n), less
          a tenth of the defender's damage resistance (dr is kept in
          tenths).
          */
          atkresult.damage=genrdn(0,atk->maxdmg-atk->mindmg+1);
          atkresult.damage+=atk->mindmg;
          atkresult.damage-=def->dr/10;
#ifndef GCWINNT

#endif
          /*
          The defender's chance to dodge: ten times its dodge rating
          divided by an eighth of the attacker's attack value (0 when
          the attack value is 8 or less), at most 95%, and a fifth of
          that against a backstab.
          */
          if (atk->av > 8) {
               dodgechance=def->dodge*10/(atk->av/8);
          }
          else {
               dodgechance=0;
          }
          if (dodgechance > 95) {
               dodgechance=95;
          }
          if (atkmove == MOVE_BACKSTAB) {
#ifdef GCWINNT
               dodgechance=dodgechance/5;
#else
               dodgechance/=5;
#endif
          }
#ifndef GCWINNT

#endif
          /* bash does triple damage, smash five times the damage */
          if (atkmove == MOVE_BASH) {
               atkresult.damage=atkresult.damage*3;
          }
          else if (atkmove == MOVE_SMASH) {
               atkresult.damage=atkresult.damage*5;
          }
#ifndef GCWINNT

#endif
          /* a dodged blow does no damage at all (rolled stays 0) */
          if (def->dodge > 0 && genrdn(0,100) < dodgechance) {
               atkresult.kind=ATK_DODGED;
               atkresult.damage=0;
               return(&atkresult);
          }
#ifndef GCWINNT

#endif
          /*
          A blow the armour absorbs completely does no damage.  A real
          hit (normal or critical) copies the defender's experience
          value into the result for the attack function to use.
          */
          if (atkresult.damage <= 0) {
               atkresult.damage=0;
               atkresult.kind=ATK_NODAMAGE;
          }
          else {
               if (atkresult.kind != ATK_CRITICAL) {
                    atkresult.kind=ATK_HIT;
               }
               atkresult.exp=def->expval;
          }
     }
#ifndef GCWINNT

#endif
     /* the damage figure the messages show */
     atkresult.rolled=atkresult.damage;
     return(&atkresult);
}

/*
Turns a damage figure into text ("%d") for the spell success messages
(display_spell_success() in LJNSPELL.C, monster_display_spell_success()
in LJNMONST.C).  Returns the static buffer dmgdesc, which the next call
overwrites.
*/
char * EXPORT
get_damage_descriptor(             /* damage figure as text                */
int damage)                        /*   hit points of damage               */
{
     sprintf(dmgdesc,"%d",damage);
     return(dmgdesc);
}

/*
Picks a random "attack move" for the message texts: randmove becomes a
move number from 9 to 17, with the percentage randpct that goes with
it (75 to 125).  It rolls 0..100 and maps the roll like this:

     roll    0-9   10-29  30-39  40-49  50-59  60-69  70-79  80-89  90-100
     move      9     10     11     12     13     14     15     16      17
     pct      75    100    100    100    110    110    115    120     125

attack_user_user() and attack_user_monster() call it before a blow
(9:28A3, 9:3725, 9:3FD8), but set_damage_msg_formats() shows the same
texts for every move and nothing reads randpct, so the choice has no
visible effect (it looks like unfinished work: inferred).
*/
STATIC void
pick_random_attack_move(void)      /* choose a move for the messages       */
{
     int roll;

     /* roll 0..100 (101 outcomes) and map it onto the moves */
     roll=genrdn(0,100);
     if (roll < 10) {                   /* 0-9: the weakest move, 75%      */
          randmove=9;
          randpct=75;
     }
     else if (roll < 30) {              /* 10-29: the plain move, 100%     */
          randmove=10;
          randpct=100;
     }
     else if (roll < 40) {
          randmove=11;
          randpct=100;
     }
     else if (roll < 50) {
          randmove=12;
          randpct=100;
     }
     else if (roll < 60) {              /* from here on stronger moves     */
          randmove=13;
          randpct=110;
     }
     else if (roll < 70) {
          randmove=14;
          randpct=110;
     }
     else if (roll < 80) {
          randmove=15;
          randpct=115;
     }
     else if (roll < 90) {
          randmove=16;
          randpct=120;
     }
     else {                             /* 90-100: the strongest, 125%     */
          randmove=17;
          randpct=125;
     }
}

/*
Loads the three formats of a damaging hit ("You %s %s for %d damage!"
and its victim and room versions) into youfmt, victimfmt and roomfmt.
The switch on randmove lists every move 0..17 with the same texts, so
it looks like a place meant for move-specific texts that were never
written (inferred).  A randmove over 17 would leave the formats as
they were.
*/
STATIC void
set_damage_msg_formats(void)       /* formats for a damaging hit           */
{
     /* every move 0-17 shows the same texts (see above) */
     switch (randmove) {
#ifndef GCWINNT
     case 0:
     case 1:
     case 2:
     case 3:
     case 4:
     case 5:
     case 6:
     case 7:
     case 8:
#endif
     case 9:
#ifndef GCWINNT
     case 10:
#endif
     case 11:
     case 12:
     case 13:
     case 14:
     case 15:
     case 16:
     case 17:
          strcpy(youfmt,"You %s %s for %d damage!\r");
          strcpy(victimfmt,"%s %s you for %d damage!\r");
          strcpy(roomfmt,"%s %s %s for %s damage!\r");
#ifdef GCWINNT
                    break;
               case 0:
               case 1:
               case 2:
               case 3:
               case 4:
               case 5:
               case 6:
               case 7:
               case 8:
               case 10:
                    strcpy(youfmt,"You %s %s for %d damage!\r");
                    strcpy(victimfmt,"%s %s you for %d damage!\r");
                    strcpy(roomfmt,"%s %s %s for %s damage!\r");
                    break;
#else
          break;
#endif
     }
}

/*
Loads the three formats of a hit that does no damage ("You %s %s!")
into youfmt, victimfmt and roomfmt.
*/
STATIC void
set_hit_msg_formats(void)          /* formats for a harmless hit           */
{
     strcpy(youfmt,"You %s %s!\r");
     strcpy(victimfmt,"%s %s you!\r");
     strcpy(roomfmt,"%s %s %s!\r");
}

/*
Loads the three formats of a dodged blow ("You %s %s who dodges your
attack!") into youfmt, victimfmt and roomfmt.
*/
STATIC void
set_dodge_msg_formats(void)        /* formats for a dodged blow            */
{
     strcpy(youfmt,"You %s %s who dodges your attack!\r");
     strcpy(victimfmt,"%s %s at you with %s %s, but you dodge the attack!\r");
     strcpy(roomfmt,"%s %s at %s with %s %s, but %s dodges!\r");
}

/*
One player attacks another player: the whole attack round of a fight
between two characters.  Called by the attack command (cmd_any_attack(),
LJNCMDA.C, which sets atkmove and atktype first), by restart_autocombat()
(LJNACMB.C: the player types the attack command again; it clears
inautocmb first, so this counts as a direct attack) and by
do_autocombat_for_user() (LJNACMB.C: the queued round, with inautocmb
set).

Outside auto-combat a direct attack only starts the fight: the checks
(the victim must be visible and in the same room, the attacker must
be alive and not afraid, a protected room stops it, the two levels
must be close enough and evil points are charged) run, both players
are told "*Combat Engaged*", the victim and the room may be told who
moves to attack whom, and auto-combat is engaged so that the blows
come with the next combat round.

In auto-combat the blows are struck here.  Both players are copied
into the two fighters (atkftr, defftr), and then up to six blows are
rolled with calculate_attack().  Each blow costs energy; when the
attacker has too little left the round ends.  A blow that does damage
is answered by the victim's damage shields (worn items and spells),
shown to all three points of view, can kill the victim (experience is
shared out) or knock the victim out, can drain hit points or auto-use
the attacker's weapon, and a smash can knock the victim to the ground.
Misses, dodges and blows the armour stops get their own messages.

Returns the outcome of the last blow (ATK_xxx), or 0 when the function
stops early: no blow struck, a blow the attacker had no energy left
for, or a fighter that could not be set up.
*/
int EXPORT
attack_user_user(                  /* one player attacks another player    */
int usrnum,                        /*   channel of the attacker            */
long target,                       /*   channel of the victim (low word)   */
char announce)                     /*   tell the victim and the room       */
{
     struct player *plr;           /* the attacker                         */
     struct player *tplr;          /* the victim                           */
     struct atkres *res;           /* outcome of the latest blow           */
     int killed;                   /* the victim has been killed           */
     struct room *rm;              /* the room they fight in               */
     int dmg;                      /* damage a damage shield strikes back  */
     char hurt;                    /* 1 shield hurt attacker, 2 it killed  */
     long msgnum;                  /* WCCMSG number of a shock message     */
     struct mudmsg *msg;           /* that message's three texts           */
     int i;                        /* worn-item or spell slot              */
     char stop;                    /* end the round after this blow        */
     int rounds;                   /* blows struck so far                  */
     char alive;                   /* victim had hit points at the start   */
#ifdef GCWINNT
     USHORT atkwt;
     USHORT defwt;               /* victim's smash weight                */
#else
     unsigned atkwt;               /* attacker's smash weight              */
     unsigned defwt;               /* victim's smash weight                */
#endif
     char name[30];                /* the victim's name, kept for the room */

     /* look up both characters; no blow has been rolled yet */
     plr=get_player(usrnum);
     tplr=get_player(target);
     res=NULL;
     killed=0;
     stop=0;
     if (plr == NULL || tplr == NULL) {
          return(0);
     }
     /* remember whether the victim was still standing before this round */
     alive=(tplr->hp > 0) ? 1 : 0;
     /*
     A hidden victim cannot be attacked directly unless the attacker can
     see hidden things (auto-combat already found the victim).
     */
     if (!inautocmb && tplr->hidden && !(plr->status&ST_SEEHIDDEN)) {
          prf(ANSI_LTREDBLK);
          prf("You do not see %s here!\r",tplr->firstname);
          tell_user(usrnum);
          return(0);
     }
     /* attacking makes the attacker visible and ends resting/meditating */
     plr->status2|=ST2_ATTACKED;
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     /* the victim has to be in the same room */
     if (plr->room != tplr->room) {
          /* a direct attack on someone elsewhere just does nothing */
#ifdef GCWINNT
          if (inautocmb) {
               if (plr->status&ST_TARGETGONE) {
                    plr->pvpcnt++;
                    if (plr->pvpcnt > 1) {
                         kill_autocombat(usrnum,1);
                         display_autocombat_broken(usrnum,0);
                         return(0);
                    }
               }
               engage_autocombat(usrnum,target,NOMONSTER,0,0);
#else
          if (!inautocmb) {
               return(0);
#endif
          }
#ifndef GCWINNT
          /*
          In auto-combat the victim has left the room.  While the attacker
          is flagged ST_TARGETGONE, each such round is counted in pvpcnt;
          after the first one the auto-combat breaks off and the player
          sees "*Combat Off*" (display_autocombat_broken()).  The meaning
          of the counter is inferred from this use.
          */
          if (plr->status&ST_TARGETGONE) {
               plr->pvpcnt++;
               if (plr->pvpcnt > 1) {
                    kill_autocombat(usrnum,1);
                    display_autocombat_broken(usrnum,0);
                    return(0);
               }
          }
          /*
          Otherwise keep the fight queued for the next round: player
          target 'target', no monster target (-1), no spell (0, 0).
          */
          engage_autocombat(usrnum,target,-1,0,0);
#endif
          return(0);
     }
     /*
     In auto-combat the attacker waits until the energy for the round has
     been restored in full before striking.
     */
     if (inautocmb && plr->energy < plr->maxenergy) {
          /* try again next round */
#ifdef GCWINNT
          engage_autocombat(usrnum,target,NOMONSTER,0,0);
#else
          engage_autocombat(usrnum,target,-1,0,0);
#endif
          return(0);
     }
     /* the victim is (still) here */
     plr->status&=~ST_TARGETGONE;
     /* a dead or frightened attacker cannot fight */
     if (plr->hp <= 0 || (plr->status2&ST2_AFRAID)) {
          if (inautocmb) {
               /* "*Combat Off*" for the attacker only (toroom 0) */
               display_autocombat_broken(usrnum,0);
          }
          return(0);
     }
     /* the attacker's room record (no room, no fight) */
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return(0);
     }
     /*
     No fighting in a protected room, except during tournament play or
     for a sysop with debugging switched on.
     */
     if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)
      && uflags[usrnum].debug == DBG_OFF) {
          /* end any auto-combat (reset 1) and say "*Combat Off*" */
          kill_autocombat(usrnum,1);
          display_autocombat_broken(usrnum,0);
          return(0);
     }
     if (!inautocmb) {
          /*
          A direct attack: only starts the fight.  Two checks come first,
          except in a Colliseum room while arenasafe is on (the sysop's
          death-free arena switch; the exemption is inferred from the
          switch's other users): the two levels must be close enough
          (sysops with debugging on are exempt), and the attacker is
          charged evil points: 10 points, a timer of 11 rounds, kind
          KIND_ATTACK.  add_evil_points() returns 1 when the attack is
          refused (it has told the attacker why).
          */
          if (rm->type != ROOM_COLLISEUM || !arenasafe) {
               if (!pvp_level_range_ok(plr,tplr,usrnum,target)
                && uflags[usrnum].debug == DBG_OFF) {
                    prf("Such an attack would result in a very unbalanced "
                        "combat round.\r");
                    tell_user(usrnum);
                    return(0);
               }
               if (add_evil_points(usrnum,target,10,11,KIND_ATTACK)) {
                    return(0);
               }
          }
          /* the victim is spotted and stops sneaking, resting, meditating */
          tplr->status2|=ST2_ATTACKED;
          tplr->status&=~ST_SNEAKING;
          tplr->status&=~ST_RESTING;
          tplr->status2&=~ST2_MEDITATING;
          if (atktype == MOVE_BACKSTAB) {
               /*
               A backstab is silent: only the attacker sees that combat has
               begun.  A victim who is already fighting the attacker cannot
               be backstabbed, so the blow becomes a plain attack.
               */
               prf(ANSI_CLRLINE);
               prf(ANSI_BROWN);
               prf("*Combat Engaged*\r");
               tell_user(usrnum);
               if (is_combatting_user(target,usrnum)) {
                    atktype=MOVE_NORMAL;
                    atkmove=MOVE_NORMAL;
               }
          }
          else {
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("*Combat Engaged*\r");
               tell_user(usrnum);
               if (announce) {
                    if (tplr->settings&PS_ATKINTERRUPT) {
                         /*
                         The victim asked for attacks to interrupt: throw
                         away the output waiting for the victim, inject a
                         "line of input ready" status (CRSTG), send the
                         warning and the prompt at once and clear the
                         input line (purpose of the inject inferred).
                         */
                         btuclo(target);
                         btuinj(target,CRSTG);
                         prf(ANSI_CLRLINE ANSI_BROWN);
                         prf("%s moves to attack you!\r",plr->firstname);
                         prf_prompt(target);
                         btuxmt(target,prfbuf);
                         clrprf();
                         btucli(target);
                    }
                    else {
                         /* the usual way: the message waits its turn */
                         prf(ANSI_CLRLINE ANSI_BROWN);
                         prf("%s moves to attack you!\r",plr->firstname);
                         prf_prompt(target);
                         tell_user(target);
                    }
                    /* and the others in the room see it too */
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("%s moves to attack %s!\r",plr->firstname,
                        tplr->firstname);
                    tell_room(plr->map,plr->room,usrnum,target,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          /*
          Queue the fight in auto-combat with no energy left for this
          round, so the first blow comes with the next combat round, and
          cancel the victim's pending exit from the game (X), if any.
          */
          plr->energy=0;
#ifdef GCWINNT
          engage_autocombat(usrnum,target,NOMONSTER,0,0);
#else
          engage_autocombat(usrnum,target,-1,0,0);
#endif
          stop_users_exit(target);
          return(0);
     }
     /*
     Auto-combat: the blows are struck now.  The victim is spotted, stops
     sneaking, resting and meditating, and a pending exit from the game
     (X) is cancelled.
     */
     tplr->status2|=ST2_ATTACKED;
     tplr->status&=~ST_SNEAKING;
     tplr->status&=~ST_RESTING;
     tplr->status2&=~ST2_MEDITATING;
     stop_users_exit(target);
     /* a confused attacker may waste the round (check_confusion() tells) */
     if (check_confusion(usrnum,plr)) {
          if (inautocmb) {
               /* spend the round's energy and stay in auto-combat */
               plr->energy=0;
#ifdef GCWINNT
               engage_autocombat(usrnum,target,NOMONSTER,0,0);
#else
               engage_autocombat(usrnum,target,-1,0,0);
#endif
          }
          return(0);
     }
     /*
     Work out both sides: the attacker with no alignment group
     (AGRP_NONE), the victim with the "defence against good/evil" that
     applies to the attacker's alignment group.  A failure means a record
     is missing: log an internal error and give up.
     */
     pick_random_attack_move();
     if (!move_player_to_fighter(plr,&atkftr,AGRP_NONE)
      || !move_player_to_fighter(tplr,&defftr,get_user_align_group(plr))) {
          internal_error("attacking",usrnum);
          return(0);
     }
     /*
     Sysops with DEBUG on see both sides' combat numbers: attack value,
     defence value, damage resistance, dodge, energy per blow, damage
     range and critical chance.  The attacker's view first.
     */
     if (uflags[usrnum].debug == DBG_ON) {
          prf(ANSI_CLRLINE);
          prf(ANSI_BOLD ANSI_FGRED);
          prf("Attacker (You) ");
          prf("AV %-5d DV %-5d ",atkftr.av,atkftr.dv);
          prf("DR %-5d DG %-4d ",atkftr.dr,atkftr.dodge);
          prf("EU %-5d D %5d/%-5d CR %3d\r",(int)atkftr.energy,atkftr.mindmg,
              atkftr.maxdmg,atkftr.crit);
          /* the victim's numbers */
          prf(ANSI_FGBROWN);
          prf("Attackee       ");
          prf("AV %-5d DV %-5d ",defftr.av,defftr.dv);
          prf("DR %-5d DG %-4d ",defftr.dr,defftr.dodge);
          prf("EU %-5d D %5d/%-5d CR %3d\r",(int)defftr.energy,defftr.mindmg,
              defftr.maxdmg,defftr.crit);
          tell_user(usrnum);
     }
     /* the same table for a victim with DEBUG on */
     if (uflags[target].debug == DBG_ON) {
          prf(ANSI_CLRLINE);
          prf(ANSI_LTRED);
          prf("Attacker       ");
          prf("AV %-5d DV %-5d ",atkftr.av,atkftr.dv);
          prf("DR %-5d DG %-4d ",atkftr.dr,atkftr.dodge);
          prf("EU %-5d D %5d/%-5d CR %3d\r",(int)atkftr.energy,atkftr.mindmg,
              atkftr.maxdmg,atkftr.crit);
          /* the victim's own numbers */
          prf(ANSI_FGBROWN);
          prf("Attackee (You) ");
          prf("AV %-5d DV %-5d ",defftr.av,defftr.dv);
          prf("DR %-5d DG %-4d ",defftr.dr,defftr.dodge);
          prf("EU %-5d D %5d/%-5d CR %3d\r",(int)defftr.energy,defftr.mindmg,
              defftr.maxdmg,defftr.crit);
          tell_user(target);
     }
     /*
     The blows of the round: at most six, until one side dies, the
     attacker runs out of energy or something else stops the round.
     */
     rounds=0;
     while (!stop && !killed && rounds <= 5) {
          hurt=0;
          rounds++;
          /* roll this blow: miss, dodge, hit, critical or no damage */
          res=calculate_attack(&atkftr,&defftr);
          /* a victim knocked to the ground gets up after smashrounds blows */
          if (tplr->status2&ST2_KNOCKEDDOWN) {
               tplr->pvptimer--;                 /* blows left on the floor */
               if (tplr->pvptimer <= 0) {
                    /* back up: tell the victim, then the room */
                    tplr->status2&=~ST2_KNOCKEDDOWN;
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("Slightly dazed you get back onto your feet.\r");
                    tell_user(target);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("Slightly dazed %s rises from the floor.\r",
                        tplr->firstname);
                    tell_room(tplr->map,tplr->room,target,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          /* and so does a knocked-down attacker */
          if (plr->status2&ST2_KNOCKEDDOWN) {
               plr->pvptimer--;
               if (plr->pvptimer <= 0) {
                    plr->status2&=~ST2_KNOCKEDDOWN;
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("Slightly dazed you get back onto your feet.\r");
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("Slightly dazed %s rises from the floor.\r",
                        plr->firstname);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          /* the blow needs more energy than the attacker has left */
          if (res->energy > plr->energy) {
               /*
               inautocmb was already found set above (direct attacks have
               returned), so the first branch is not normally reached.
               */
               if (!inautocmb) {
                    prf(ANSI_LTREDBLK);
                    prf("You must rest before you may attack again.\r");
                    tell_user(usrnum);
               }
               else {
#ifdef GCWINNT
                    engage_autocombat(usrnum,target,NOMONSTER,0,0);
#else
                    engage_autocombat(usrnum,target,-1,0,0);
#endif
               }
               return(0);
          }
          /* striking reveals the attacker; a backstab works only once */
          plr->hidden=0;
          plr->status&=~ST_SNEAKING;
          if (atkmove == MOVE_BACKSTAB) {
               atkmove=MOVE_NORMAL;
          }
          /* pay for the blow; too little left for another one ends it */
          plr->energy-=res->energy;
          if (res->energy > plr->energy) {
               stop=1;
          }
          /*
          The damage, and any poison stronger than the victim's.  (In
          1.11p calculate_attack() always leaves the poison at 0, so the
          poison step never changes anything.)
          */
          tplr->hp-=res->damage;
          if (res->poison > tplr->poison) {
               tplr->poison=res->poison;
          }
          if (res->damage > 0) {
               /*
               A hit.  First the victim's damage shields strike back: every
               worn item with "Damaging shield" hurts the attacker by a
               random 1 to value+1 points (never less than genrdn(1,1)),
               shown with the item's "Shockshield Message" (a WCCMSG
               record with a text for each point of view) or a plain "You
               took ...".
               */
               for (i=0 ; i < NWORN ; i++) {
                    if (tplr->worn[i] != 0) {
                         dmg=get_item_ability_value(ABL_DAMAGESHIELD,
                                                    tplr->worn[i],NULL);
                         if (dmg != 0) {
                              /* roll the shock and hurt the attacker */
                              dmg=genrdn(1,max(1,dmg+1));
                              plr->hp-=dmg;
                              hurt=1;
                              /* the item's own message, if it has one */
                              msgnum=get_item_ability_value(ABL_SHOCKMSG,
                                                    tplr->worn[i],NULL);
                              msg=NULL;
                              if (msgnum != 0) {
                                   msg=get_message_data(msgnum);
                              }
                              if (msg != NULL) {
                                   /* text 1 to the shield's wearer */
                                   prf(msg->msgs[0],plr->firstname,dmg);
                                   prf("\r");
                                   tell_user(target);
                                   /* text 2 to the attacker */
                                   prf(msg->msgs[1],dmg);
                                   prf("\r");
                                   tell_user(usrnum);
                                   /* text 3 to the room */
                                   prf(msg->msgs[2],plr->firstname,dmg);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,target,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                              else {
                                   /* no message: just the number */
                                   prf("You took %d damage!\r",dmg);
                                   tell_user(usrnum);
                              }
                         }
                    }
               }
               /*
               Then the spells on the victim work the same way: a spell's
               "Damaging shield" value, or, when the spell has the ability
               with no fixed value, the value rolled when it was cast
               (player.spellvals[]).
               */
               for (i=0 ; i < NSPELLCAST ; i++) {
                    if (tplr->spells[i] != 0) {
                         dmg=get_spell_ability_value(ABL_DAMAGESHIELD,
                                                     tplr->spells[i],NULL);
                         if (dmg == 0
                          && spell_has_ability(ABL_DAMAGESHIELD,
                                               tplr->spells[i],NULL)) {
                              dmg=tplr->spellvals[i];
                         }
                         if (dmg != 0) {
                              /* roll the shock and hurt the attacker */
                              dmg=genrdn(1,max(1,dmg+1));
                              plr->hp-=dmg;
                              hurt=1;
                              /*
                              (sic) The message is taken from the worn item
                              in the same slot number, not from the spell,
                              so a spell shield shows whatever shock message
                              that item has, or "You took %d damage!".
                              */
                              msgnum=get_item_ability_value(ABL_SHOCKMSG,
                                                    tplr->worn[i],NULL);
                              msg=NULL;
                              if (msgnum != 0) {
                                   msg=get_message_data(msgnum);
                              }
                              if (msg != NULL) {
                                   /* wearer, attacker, room as above */
                                   prf(msg->msgs[0],plr->firstname,dmg);
                                   prf("\r");
                                   tell_user(target);
                                   prf(msg->msgs[1],dmg);
                                   prf("\r");
                                   tell_user(usrnum);
                                   prf(msg->msgs[2],plr->firstname,dmg);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,target,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                              else {
                                   /* no message: just the number */
                                   prf("You took %d damage!\r",dmg);
                                   tell_user(usrnum);
                              }
                         }
                    }
               }
               /*
               Show the hit: "You <verb> <victim> for <n> damage!" and the
               victim's and the room's versions; a critical hit puts
               "critically" before the verb (spr() builds it in its own
               buffer).  The damage shown is the rolled figure.
               */
               set_damage_msg_formats();
               /* the attacker's view, in bright red */
#ifdef GCWINNT
               if (res->kind == ATK_CRITICAL) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
#endif
               prf(youfmt,res->kind == ATK_CRITICAL
                   ? spr("critically %s",atkftr.hitverbs[0])
                   : atkftr.hitverbs[0],tplr->firstname,res->rolled);
               prf_prompt(usrnum);
               tell_user(usrnum);
               /* the victim's view */
#ifdef GCWINNT
               if (res->kind == ATK_CRITICAL) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
#endif
               prf(victimfmt,plr->firstname,res->kind == ATK_CRITICAL
                   ? spr("critically %s",atkftr.hitverbs[1])
                   : atkftr.hitverbs[1],res->rolled);
               prf_prompt(target);
               tell_user(target);
               /*
               Did the blow kill the victim?  check_kill_user() handles the
               whole death (items dropped, a life lost, the character
               deleted after the last one), so the victim's name is copied
               first for the room message *(reason inferred)*.
               */
               strcpy(name,tplr->firstname);
               killed=check_kill_user(tplr,target);
               /* the room's view; the damage goes as text (%s) */
#ifdef GCWINNT
               if (res->kind == ATK_CRITICAL) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
#endif
               prf(roomfmt,plr->firstname,res->kind == ATK_CRITICAL
                   ? spr("critically %s",atkftr.hitverbs[2])
                   : atkftr.hitverbs[2],name,
                   get_damage_descriptor(res->rolled));
               tell_room(plr->map,plr->room,usrnum,target,TRN_MEDIUM,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
               if (killed) {
                    /*
                    The victim died: the round is over and the attacker
                    (with anyone else fighting the victim) shares the
                    experience (distribute_experience() takes the
                    player who struck, the experience, the player who
                    died and NOMONSTER for "no monster who died").
                    */
                    stop=1;
                    if (res->exp > 0) {
                         distribute_experience(usrnum,res->exp,target,
                                               NOMONSTER,plr->room,plr->map);
                    }
               }
               else if (tplr->hp <= 0 && alive) {    /* just went down */
                    /* down, but not dead: the victim falls unconscious */
                    knock_out_user(-1,tplr);
               }
               /*
               The attacker's weapon (not for punches and kicks): "Steal Hit
               Points" heals the attacker by the damage done, up to the
               maximum, and "Auto Use Abilities" may fire the weapon's
               other abilities at the victim (use_player_target() with
               DIR_AUTOUSE; a result of 2, passed on from its spell cast,
               is treated as a kill and ends the round).
               */
               if (plr->weapon != 0 && atkmove != MOVE_PUNCH
                && atkmove != MOVE_KICK && atkmove != MOVE_JUMPKICK) {
                    struct item *itm;

                    itm=get_item_data(plr->weapon);
                    if (itm != NULL) {
                         /* the item record is passed; no number needed */
                         if (item_has_ability(ABL_STEALHP,0L,itm)) {
                              plr->hp+=res->damage;
                              if (plr->hp > plr->maxhp) {
                                   plr->hp=plr->maxhp;
                              }
                         }
                         /* not on a victim who is already dead */
                         if (!killed && item_has_ability(ABL_AUTOUSE,0L,itm)) {
                              if (use_player_target(itm,usrnum,target,
                                                    DIR_AUTOUSE) == 2) {
                                   stop=1;
                                   killed=1;
                              }
                         }
                    }
               }
               /*
               If a damage shield hurt the attacker: below 0 hit points the
               round stops, and a death (check_kill_user()) sets hurt to 2
               so that auto-combat is not resumed below.
               */
               if (hurt) {
                    if (plr->hp < 0) {
                         stop=1;
                    }
                    if (check_kill_user(plr,usrnum)) {
                         hurt=2;
                         stop=1;
                    }
               }
               /*
               A smash knocks the victim to the ground when the attacker's
               encumbrance percentage, level and strength add up to more
               than the victim's.  The victim stays down for smashrounds
               blows (15, set in LJNGLOBL.C; counted down at the top of
               the loop here and in the background cycle).
               */
               if (atkmove == MOVE_SMASH) {
                    atkwt=get_encumbrance_percent(-1,plr)
                         +(plr->level+plr->str);
                    defwt=get_encumbrance_percent(-1,tplr)
                         +(tplr->level+tplr->str);
                    if (atkwt > defwt) {
                         tplr->status2|=ST2_KNOCKEDDOWN;
                         tplr->pvptimer=smashrounds;
                         /* attacker, victim, then the room */
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You smashed %s to the ground!\r",
                             tplr->firstname);
                         tell_user(usrnum);
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You are smashed to the ground!\r");
                         tell_user(target);
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("%s is smashed to the ground defenseless!\r",
                             tplr->firstname);
                         tell_room(plr->map,plr->room,usrnum,target,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
               }
          }
          else {
               if (res->kind == ATK_NODAMAGE) {
                    /*
                    A hit that the victim's armour stopped completely, in
                    red.  All three texts use the attacker's first miss
                    verb ("swing at" and the like).
                    */
                    prf(ANSI_CLRLINE ANSI_RED);
                    prf("Your %s %s hits, but glances off %s armour!\r",
                        atkftr.missverbs[0],tplr->firstname,
                        get_possessive_pronoun(target));
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_RED);
                    prf("%s's %s you hits, but your armour deflects!\r",
                        plr->firstname,atkftr.missverbs[0]);
                    prf_prompt(target);
                    tell_user(target);
                    prf(ANSI_CLRLINE ANSI_RED);
                    prf("%s's %s %s hits, but glances off %s armour!\r",
                        plr->firstname,atkftr.missverbs[0],tplr->firstname,
                        get_possessive_pronoun(target));
#ifdef GCWINNT
                        tell_room(plr->map,plr->room,usrnum,target,TRN_HIGH,TRB_ALL,
                                  TELL_PROMPT,TELL_NOCOLOR);
                   }
                   else if (res->kind == ATK_DODGED) {
#else
               }
               else if (res->kind == ATK_DODGED) {
#endif
                    /*
                    The victim dodged the blow, in cyan: the attacker gets
                    a fixed text, victim and room the dodge formats with
                    the attacker's weapon.
                    */
                    set_dodge_msg_formats();
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("%s dodges your attack!\r",tplr->firstname);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(victimfmt,plr->firstname,atkftr.missverbs[1],
                        get_possessive_pronoun(usrnum),atkftr.weapon);
                    prf_prompt(target);
                    tell_user(target);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(roomfmt,plr->firstname,atkftr.missverbs[2],
                        tplr->firstname,get_possessive_pronoun(usrnum),
                        atkftr.weapon,tplr->firstname);
#ifdef GCWINNT
                        tell_room(plr->map,plr->room,usrnum,target,TRN_HIGH,TRB_ALL,
                                  TELL_PROMPT,TELL_NOCOLOR);
                   }
#else
               }
#endif
               else {
                    /*
                    A plain miss, in cyan: "You swing at <victim>!" and
                    the other two points of view.
                    */
                    set_hit_msg_formats();
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(youfmt,atkftr.missverbs[0],tplr->firstname);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(victimfmt,plr->firstname,atkftr.missverbs[1]);
                    prf_prompt(target);
                    tell_user(target);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(roomfmt,plr->firstname,atkftr.missverbs[2],
                        tplr->firstname);
#ifdef GCWINNT
                        tell_room(plr->map,plr->room,usrnum,target,TRN_HIGH,TRB_ALL,
                                  TELL_PROMPT,TELL_NOCOLOR);
                   }
              }
#else
               }
               /* the room's version of a blow that did no damage */
               tell_room(plr->map,plr->room,usrnum,target,TRN_HIGH,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
#endif
          /*
          The round goes on: work both sides out again, since the blow may
          have changed hit points, energy and status (and roll a new
          random attack move).
          */
          if (!stop) {
               pick_random_attack_move();
               if (!move_player_to_fighter(plr,&atkftr,AGRP_NONE)
                || !move_player_to_fighter(tplr,&defftr,
                                           get_user_align_group(plr))) {
                    internal_error("attacking",usrnum);
                    return(0);
               }
          }
     }
     /*
     After the round, for a player with autoengage set (its meaning is
     inferred): while both sides live the fight is queued again for the
     next round; when the victim was killed (and the attacker lives) the
     attacker's auto-combat ends with "*Combat Off*".  An attacker killed
     by a damage shield (hurt 2) is left alone.
     */
     if (!killed && hurt != 2 && plr->autoengage) {
#ifdef GCWINNT
          engage_autocombat(usrnum,target,NOMONSTER,0,0);
#else
          engage_autocombat(usrnum,target,-1,0,0);
#endif
     }
     else if (hurt != 2 && plr->autoengage) {
          kill_autocombat(usrnum,1);
          display_autocombat_broken(usrnum,0);
     }
     /*
     Return the outcome of the last blow struck.  res was set by
     calculate_attack() in the loop above, which always runs at least
     once (stop, killed and rounds start at 0), so it is never NULL here,
     whatever its NULL start value suggests.
     */
     return(res->kind);
}

/*
A player attacks an active monster.  This is the melee code behind
ATTACK, BACKSTAB, PUNCH, KICK, JUMPKICK, BASH and SMASH against a
monster.  Both data records must exist and be in the same room, the
player must be alive and not afraid, and a protected room allows no
fighting (outside tournament play).  After that it runs in one of two
ways:

* Outside autocombat (inautocmb is 0) it is the attack command itself
  (cmd_any_attack(), 19:042E, or restart_autocombat(), 15:09D7, which
  clears inautocmb first; that cmd_any_attack() runs with inautocmb 0
  is inferred: the flag is set only inside do_autocombat_for_user()).
  No blow is struck yet.  It gives evil points for
  attacking a good monster, lets a guarding monster step in for the one
  attacked, checks that the player's weapon can hurt a "Magical"
  monster, shows "*Combat Engaged*", and starts autocombat for the
  player.  The monster may then start to follow the player.
* Inside autocombat (inautocmb is set, called by
  do_autocombat_for_user() in LJNACMB.C, 15:0D26) it runs one combat
  round: a
  loop of up to six blows that lasts while the player has the energy
  for another blow.  Each blow is rolled by calculate_attack(); a hit
  takes the damage off the monster, makes the player suffer the
  monster's damage shields, shows the hit to the player and the room,
  and handles the kill (experience), the breaking of a charm, Steal Hit
  Points, Auto Use weapons and the knock-down of SMASH.  A miss, a dodge
  or a hit the armour stops is only shown.

unum is the attacking player's channel and monnum the active monster's
number.  Returns the kind of the last blow (ATK_xxx) when a round was
fought to its end, or 0 when nothing was fought or the round was cut
short (an error, a refused attack, the first command outside
autocombat, too little energy, a monster lost during the round).  Note
that 0 is also ATK_MISS.
*/
int EXPORT
attack_user_monster(               /* a player attacks a monster           */
int unum,                          /*   attacking player's channel         */
long monnum)                       /*   active monster number              */
{
     struct player *plr;           /* the attacking player                 */
     struct actmon *mon;           /* the monster attacked (or its guard)  */
     struct monster *kmon;         /* its known-monster record             */
     struct atkres *atk;           /* outcome of the last blow             */
     int killed;                   /* monster killed (check_kill_monster)  */
     struct room *rm;              /* the room of the fight                */
     int dmg;                      /* damage a shield does to the player   */
     char hurt;                    /* 1 hurt by a shield, 2 killed by it   */
     long msgnum;                  /* WCCMSG number of a shield message    */
     struct mudmsg *msg;           /* that shield message                  */
     int i;                        /* item, spell and ability index        */
     int j;                        /* spell slot index (charm breaking)    */
     char done;                    /* 1 ends the round after this blow     */
     int rounds;                   /* blows struck this round              */
     struct spell *spl;            /* a spell on a charmed monster         */
     int magreq;                   /* "Magical" value the attack needs     */
#ifdef GCWINNT
     SHORT guardnum;
     long guardmon;
     USHORT smashpow;
     USHORT smashres;            /* SMASH: what the monster resists with */
#else
     int guardnum;                 /* known number of the monster's guard  */
     long guardmon;                /* active number of the guard found     */
     unsigned smashpow;            /* SMASH: strength plus level           */
     unsigned smashres;            /* SMASH: what the monster resists with */
#endif
     struct fighter plrftr;        /* the player (first attack only)       */
     struct fighter monftr;        /* the monster (first attack only)      */

     /*
     The attacker and the monster, and the round's state.  Here, and when
     the monster is fetched again before each blow, the original passes
     only the low 16 bits of monnum ((unsigned) cast: 9:3809 pushes 0 as
     the high word).
     */
     plr=get_player(unum);
     mon=get_monster_data((unsigned)monnum);
     killed=0;                     /* 1 once the monster is dead           */
     done=0;                       /* 1 ends the round after this blow     */
     guardnum=0;                   /* known number of a guarding monster   */
     guardmon=0L;                  /* active number of the guard found     */
     if (plr == NULL || mon == NULL) {
          if (uflags[unum].debug) {
               prf("DEBUG : Missing User / Monster data.\r");
               tell_user(unum);
          }
          return(0);
     }

     /* both must be in the same room */
     if (plr->room != mon->room) {
          if (uflags[unum].debug) {
               prf("DEBUG : User Room != Monster Room.\r");
               tell_user(unum);
          }
          return(0);
     }

     /*
     In autocombat a round starts only with a full energy pool: if the
     player has not got all of it back yet, autocombat is simply set up
     again to try later.
     */
     if (inautocmb && plr->energy < plr->maxenergy) {
          engage_autocombat(unum,-1,monnum,0,0);
          if (uflags[unum].debug) {
               prf("DEBUG : Restarting Auto-Combat. Energy below max.\r");
               tell_user(unum);
          }
          return(0);
     }

     /* a dead or frightened player cannot fight; autocombat stops */
     if (plr->hp <= 0 || (plr->status2&ST2_AFRAID)) {
          if (inautocmb) {
               display_autocombat_broken(unum,0);
          }
          return(0);
     }

     /*
     No fighting in a protected room, unless tournament play is on
     (TOURN_ON, set in LJNLOG.C) or the player is a sysop with debugging
     on.  Unlike attack_user_user() it just returns, without ending
     autocombat.
     */
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return(0);
     }
     if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)
      && !uflags[unum].debug) {
          return(0);
     }

     /*
     The fight is on: the monster has fought this round, the player stops
     resting and meditating and counts as attacked this round.  Bring the
     monster up to date with the slow cycle first.
     */
     mon->flags|=AMF_FOUGHT;
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     plr->status2|=ST2_ATTACKED;
     slow_update_monster(mon);

     /*
     The attack command itself (outside autocombat): set the fight up and
     hand it over to autocombat.  No blow is struck here.
     */
     if (!inautocmb) {
          /*
          Attacking a good or lawful good monster that is neither
          following the player nor already fighting them is an evil act:
          10 evil points, no player victim (-1), an 11-round timer, kind
          KIND_ATTACK (as in LJNEVIL.C).  add_evil_points() returns 1 when
          it refuses the act (the player has been told why); then the
          attack does not happen.
          */
          if ((mon->alignment == ALIGN_GOOD
            || mon->alignment == ALIGN_LAWFULGOOD)
           && !sameas(mon->following,plr->firstname)
           && mon->target != unum
           && add_evil_points(unum,-1,10,11,KIND_ATTACK)) {
               return(0);
          }

          /*
          Work out both sides once, into two local fighters that nothing
          reads afterwards: the original does this, perhaps for the side
          effects of the two functions (inferred).  Both calls are given
          the player's own alignment group as the "opponent" group, also
          for the player's side (the autocombat code below passes
          AGRP_NONE there).
          */
          magreq=0;                /* no "Magical" requirement yet         */
          kmon=get_known_monster_data(mon->knownnum);
          move_player_to_fighter(plr,&plrftr,get_user_align_group(plr));
          move_monster_to_fighter(mon,&monftr,0,get_user_align_group(plr));

          /*
          The monster's special defences, from its known-monster record:
          a weapon it requires (user_can_hit_monster()), "Magical" (the
          weapon must be at least this magical; values add up), and
          "Guarded by Monster" (the known number of a monster that steps
          in to protect it).
          */
          if (kmon != NULL) {
               /* some monsters can only be hit with one kind of weapon */
               if (!user_can_hit_monster(plr,mon,kmon)) {
                    prf("You are not using the required weapon to hit this "
                        "monster!\r");
                    tell_user(unum);
                    return(0);
               }
               /* collect "Magical" and "Guarded by Monster" */
               for (i=0 ; i < NRECABILS ; i++) {
                    if (kmon->abilities[i] != 0) {
                         switch (kmon->abilities[i]) {
                         case ABL_MAGICAL:
                              magreq+=kmon->abilvals[i];
                              break;
                         case ABL_GUARDED:
                              guardnum=kmon->abilvals[i];
                              break;
                         }
                    }
               }
          }

          /*
          A guarded monster: look for its guard among the other monsters
          in the room.  The monster attacked, and every guard found,
          start to follow the player; the last guard found takes the
          attack instead ("%s moves to protect %s"), and its own Magical
          value replaces the protected monster's.
          */
          if (guardnum != 0) {
               /* remember the protected monster's name for the message */
               strcpy(protname,mon->name);
               strcpy(mon->following,plr->firstname);

               /* every other monster here of the guard's kind follows */
               for (i=0 ; i < NROOMMONS ; i++) {
                    if (rm->monsters[i] != 0L) {
                         mon=get_monster_data(rm->monsters[i]);
                         if (mon != NULL && guardnum == mon->knownnum
                          && mon->number != monnum) {
                              guardmon=mon->number;
                              strcpy(mon->following,plr->firstname);
                         }
                    }
               }

               /* the guard found becomes the monster attacked */
               if (guardmon != 0L) {
                    monnum=guardmon;
#ifdef GCWINNT
                    mon=get_monster_data(monnum);
#else
                    mon=get_monster_data(guardmon);
#endif
                    if (mon != NULL) {
                         prf("%s moves to protect %s\r",mon->name,protname);
                         tell_user(unum);
                    }
                    /*
                    (sic) mon is used below even when get_monster_data()
                    did not find the guard (a NULL pointer read).
                    */
                    magreq=0;
                    kmon=get_known_monster_data(mon->knownnum);
                    if (kmon != NULL) {
                         for (i=0 ; i < NRECABILS ; i++) {
                              switch (kmon->abilities[i]) {
                              case ABL_MAGICAL:
                                   magreq+=kmon->abilvals[i];
                                   break;
                              }
                         }
                    }
               }
          }

          /*
          Fetch the monster attacked again (mon may have been left
          pointing at another monster by the guard search).  monnum is
          passed whole here, unlike the first fetch above.
          */
          mon=get_monster_data(monnum);

          /*
          A "Magical" monster can only be hurt by a magical enough attack.
          The player's own "Hit Magical" ability counts first; whatever is
          left must come from the weapon's "Magical" value.  Bare hands
          and feet (no weapon, or PUNCH, KICK, JUMPKICK) never do.
          */
          if (magreq != 0) {
               /*
               Code-matching note: hitmag is declared in this block on
               purpose: the compiler then keeps it in a register (DX at
               9:3D30), as the original does.
               */
               int hitmag;         /* player's "Hit Magical"               */

               /* the player's own ability covers part or all of it */
               hitmag=get_user_ability_value(ABL_HITMAGICAL,unum,NULL,0,
                                             NULL);
               if (hitmag >= magreq) {
                    magreq=0;
               }
               else {
                    magreq-=hitmag;
               }
               if (magreq != 0) {
                    /* hands and feet are never magical */
                    if (plr->weapon == 0L || atkmove == MOVE_PUNCH
                     || atkmove == MOVE_KICK || atkmove == MOVE_JUMPKICK) {
                         prf("Your %s have no effect against this "
                             "monster!\r",
                             (atkmove == MOVE_KICK
                           || atkmove == MOVE_JUMPKICK) ? "feet" : "fists");
                         tell_user(unum);
                         return(0);
                    }
                    /* the weapon must make up the rest */
                    if (get_item_ability_value(ABL_MAGICAL,plr->weapon,NULL)
                        < magreq) {
                         prf("Your weapon has no effect against this "
                             "monster!\r");
                         tell_user(unum);
                         return(0);
                    }
               }
          }

          /*
          "*Combat Engaged*".  A backstab is silent: only the player sees
          it.  Any other attack is announced to the room as well.
          */
          if (atkmove == MOVE_BACKSTAB) {
               prf(ANSI_CLRLINE);
               prf(ANSI_BROWN);
               prf("*Combat Engaged*\r");
               tell_user(unum);
          }
          else {
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("*Combat Engaged*\r");
               tell_user(unum);
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("%s moves to attack %s.\r",plr->firstname,mon->name);
               tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }

          /*
          The player starts with an empty energy pool, so the first round
          waits for a full one.  A monster with all of its energy left
          loses it too.  Then autocombat takes over.
          */
          plr->energy=0;
          if (mon->energy == mon->maxenergy) {
               mon->dirty=1;
               mon->energy=0;
          }
          engage_autocombat(unum,-1,monnum,0,0);

          /*
          The monster may now start to follow the player: never a charmed
          monster or an angel; always a neutral, good or lawful good one;
          any other one by its follow percentage.  A guard that already
          follows someone stays with them.
          */
#ifdef GCWINNT
          if (!(mon->flags&AMF_CHARMED) && mon->montype != MTYPE_ANGEL
          && (genrdn(1,100) < mon->followpct
          || mon->alignment == ALIGN_NEUTRAL
          || mon->alignment == ALIGN_GOOD
          || mon->alignment == ALIGN_LAWFULGOOD)
           && (mon->montype != MTYPE_GUARD || mon->following[0] == '\0')) {
#else
          if (mon->flags&AMF_CHARMED) {
               return(0);
          }
          if (mon->montype == MTYPE_ANGEL) {
               return(0);
          }
          if ((genrdn(1,100) < mon->followpct
            || mon->alignment == ALIGN_NEUTRAL
            || mon->alignment == ALIGN_GOOD
            || mon->alignment == ALIGN_LAWFULGOOD)
           && (mon->montype != MTYPE_GUARD || mon->following[0] == '\0')) {
#endif
               mon->dirty=1;
               strcpy(mon->following,plr->firstname);
               mon->friendly=0;
          }
          return(0);
     }

     /*
     An autocombat round.  A confused player loses the round: the energy
     is gone and autocombat waits for the next one.
     */
     if (check_confusion(unum,plr)) {
          if (inautocmb) {
               plr->energy=0;
               engage_autocombat(unum,-1,monnum,0,0);
          }
          return(0);
     }

     /*
     Set up both fighters for the first blow: the player as the attacker
     (no alignment group for the opponent), the monster as the defender
     with its first attack slot and the player's alignment group.  Either
     failing ends the round.
     */
     pick_random_attack_move();
#ifdef GCWINNT
     if (!move_player_to_fighter(plr,&atkftr,AGRP_NONE)
     || !move_monster_to_fighter(mon,&defftr,0,
                                  get_user_align_group(plr))) {
#else
     if (!move_player_to_fighter(plr,&atkftr,AGRP_NONE)) {
          return(0);
     }
     if (!move_monster_to_fighter(mon,&defftr,0,
                                  get_user_align_group(plr))) {
#endif
          return(0);
     }

     /*
     A monster knocked down by SMASH: count down its rounds on the floor.
     When they run out it gets up; until then its attack and defence
     values suffer the smash penalty (smashpenalty, not below 0).
     */
     if (mon->flags&AMF_DOWN) {
          mon->downrounds--;
          if (mon->downrounds <= 0) {
               /* back on its feet: tell the player and the room */
               mon->flags&=~AMF_DOWN;
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("Slightly dazed the %s rises from the floor.\r",
                   mon->name);
               tell_user(unum);
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("Slightly dazed the %s rises from the floor.\r",
                   mon->name);
               tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
          else {
               /* still down: weaker attack and defence values */
#ifdef GCWINNT
               if (defftr.av < smashpenalty) {
#else
               if (smashpenalty > defftr.av) {
#endif
                    defftr.av=0;
               }
               else {
                    defftr.av-=smashpenalty;
               }
#ifdef GCWINNT
               if (defftr.dv < smashpenalty) {
#else
               if (smashpenalty > defftr.dv) {
#endif
                    defftr.dv=0;
               }
               else {
                    defftr.dv-=smashpenalty;
               }
          }
     }

     /* attacking brings the player out of hiding and sneaking */
     plr->hidden=0;
     plr->status&=~ST_SNEAKING;

     /*
     The blows of the round: at most six, while the player has energy
     left, the monster lives and the player has not died.
     */
     rounds=0;
     while (!done && !killed && rounds <= 5) {
#ifdef GCWINNT

#endif
          /*
          Code-matching note: energy and poison are declared in this
          block, and k and itm in two inner blocks further down.  That
          gives the stack frame the original's layout (energy, poison,
          then k and itm sharing one place, then the two function-level
          fighters); declared elsewhere they would change the code.  They
          are not used for anything else.
          */
#ifdef GCWINNT
          /* poison the blow gives                */
#else
          unsigned energy;         /* energy the blow costs                */
          int poison;              /* poison the blow gives                */
#endif

          hurt=0;                  /* 1 hurt by a shield, 2 killed by it   */
          rounds++;

          /* the monster may have gone (killed by someone else) */
          mon=get_monster_data((unsigned)monnum);
          if (mon == NULL) {
               if (uflags[unum].debug) {
                    prf(ANSI_NORMAL);
                    prf("DEBUG : LOST MONSTER DURING COMBAT.\r");
                    tell_user(unum);
               }
               return(0);
          }

          /* roll the blow */
          atk=calculate_attack(&atkftr,&defftr);

          /* sysops with debugging on see both sides' numbers */
          if (uflags[unum].debug) {
               prf(ANSI_CLRLINE);
               prf(ANSI_BOLD ANSI_FGRED);
               prf("Attacker (You) ");
               prf("AV %-5d DV %-5d ",atkftr.av,atkftr.dv);
               prf("DR %-5d DG %-4d ",atkftr.dr,atkftr.dodge);
               prf("EU %-5d D %5d/%-5d CR %3d\r",(int)atkftr.energy,
                   atkftr.mindmg,atkftr.maxdmg,atkftr.crit);
               prf(ANSI_FGBROWN);
               prf("Attackee       ");
               prf("AV %-5d DV %-5d ",defftr.av,defftr.dv);
               prf("DR %-5d DG %-4d ",defftr.dr,defftr.dodge);
               prf("EU %-5d D %5d/%-5d CR %3d\r",(int)defftr.energy,
                   defftr.mindmg,defftr.maxdmg,defftr.crit);
               tell_user(unum);
          }

          /* a backstab is only the first blow; the rest are normal */
          if (atkmove == MOVE_BACKSTAB) {
               atkmove=MOVE_NORMAL;
          }

          /*
          Pay the blow's energy.  When the player has not got enough
          left, the round ends here and autocombat waits for the next one.
          The "must rest" branch is for a call outside autocombat, which
          this part of the function never gets (inferred: inautocmb was
          tested above).
          */
#ifdef GCWINNT
          if (atk->energy > plr->energy) {
#else
          if ((energy=atk->energy) > plr->energy) {
#endif
               if (!inautocmb) {
                    prf(ANSI_CLRLINE ANSI_BOLD ANSI_FGRED);
                    prf("You must rest before you may attack again.");
                    tell_user(unum);
#ifndef GCWINNT
                    return(0);
#endif
               }
#ifdef GCWINNT
               else {
                    engage_autocombat(unum,-1,monnum,0,0);
               }
#else
               engage_autocombat(unum,-1,monnum,0,0);
#endif
               return(0);
          }
          /* (the test below can no longer be true after the one above) */
          if (plr->energy < atk->energy) {
               if (uflags[unum].debug) {
                    prf(ANSI_NORMAL);
                    prf("DEBUG : ENERGY GIVES NEGATIVE VALUE - "
                        "SETTING TO 0.\r");
                    tell_user(unum);
               }
               plr->energy=0;
               done=1;
          }
          else {
               /*
               Code-matching note: atk->energy is read again here, but the
               compiler uses the copy in energy (9:434B); it has to be
               written this way to keep the bytes.
               */
               plr->energy-=atk->energy;
               if (uflags[unum].debug) {
                    prf("DEBUG : SUBTRACT ENERGY %s : REMAINING %s.\r",
                        spr("%u",atk->energy),spr("%u",plr->energy));
                    tell_user(unum);
               }
          }

          /*
          Apply the blow: the damage, at most the monster's hit points,
          and the poison (which only ever rises; calculate_attack() always
          gives 0).  Code-matching note: atk->poison is read again for the
          store, which the compiler takes from the copy in poison
          (9:43F6), as with energy.
          */
          mon->dirty=1;
          if (atk->damage > mon->hp) {
               atk->damage=mon->hp;
          }
          mon->hp-=atk->damage;
#ifdef GCWINNT
          if (atk->poison > mon->poison) {
#else
          if ((poison=atk->poison) > mon->poison) {
#endif
               mon->poison=atk->poison;
          }

          if (atk->damage > 0) {
               /*
               A hit.  First the monster's damage shields: every item it
               carries with "Damaging shield" hurts the player by 1 to
               value+1 points, shown with the item's "Shockshield Message"
               (a WCCMSG record: text 1 to the player, text 2 to the room),
               or "You took %d damage." when it has none.
               */
               for (i=0 ; i < NMONITEMS ; i++) {
                    if (mon->items[i] != 0L) {
                         dmg=get_item_ability_value(ABL_DAMAGESHIELD,
                                                    mon->items[i],NULL);
                         if (dmg != 0) {
                              /* roll 1..value+1 (min. 1), hurt the player */
                              dmg=genrdn(1,dmg+1 < 1 ? 1 : dmg+1);
                              plr->hp-=dmg;
                              if (plr->hp < 0) {
                                   done=1;
                              }
                              hurt=1;

                              /* the shield's message, if it has one */
                              msgnum=get_item_ability_value(ABL_SHOCKMSG,
                                                            mon->items[i],
                                                            NULL);
                              msg=NULL;
                              if (msgnum != 0L) {
                                   msg=get_message_data(msgnum);
                              }
                              if (msg != NULL) {
                                   prf(msg->msgs[1],dmg);
                                   prf("\r");
                                   tell_user(unum);
                                   prf(msg->msgs[2],plr->firstname,dmg);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,unum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                              else {
                                   prf("You took %d damage.\r",dmg);
                                   tell_user(unum);
                              }
                         }
                    }
               }

               /*
               The same for the spells on the monster.  A shield spell
               whose "Damaging shield" value is 0 uses the value rolled
               when it was cast.
               */
               for (i=0 ; i < NMONSPELLS ; i++) {
                    if (mon->spells[i] != 0) {
                         dmg=get_spell_ability_value(ABL_DAMAGESHIELD,
                                                     mon->spells[i],NULL);
                         if (dmg == 0
                          && spell_has_ability(ABL_DAMAGESHIELD,
                                               mon->spells[i],NULL)) {
                              dmg=mon->spellvals[i];
                         }
                         if (dmg != 0) {
                              /* roll 1..value+1 (min. 1), hurt the player */
                              dmg=genrdn(1,dmg+1 < 1 ? 1 : dmg+1);
                              plr->hp-=dmg;
                              if (plr->hp < 0) {
                                   done=1;
                              }
                              hurt=1;

                              /* the shield's message, if it has one */
                              msgnum=get_spell_ability_value(ABL_SHOCKMSG,
                                                             mon->spells[i],
                                                             NULL);
                              msg=NULL;
                              if (msgnum != 0L) {
                                   msg=get_message_data(msgnum);
                              }
                              if (msg != NULL) {
                                   prf(msg->msgs[1],dmg);
                                   prf("\r");
                                   tell_user(unum);
                                   prf(msg->msgs[2],plr->firstname,dmg);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,unum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                              else {
                                   prf("You took %d damage.\r",dmg);
                                   tell_user(unum);
                              }
                         }
                    }
               }

               /*
               Show the hit: "You slash the orc for 12 damage!" to the
               player and "Bob slashes the orc for 12 damage!" to the room;
               a critical hit "critically slash(es)".
               */
               set_damage_msg_formats();
#ifdef GCWINNT
               if (atk->kind == ATK_CRITICAL) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
#endif
               prf(youfmt,atk->kind == ATK_CRITICAL
                   ? spr("critically %s",atkftr.hitverbs[0])
                   : atkftr.hitverbs[0],mon->name,atk->rolled);
               prf_prompt(unum);
               tell_user(unum);
#ifdef GCWINNT
               if (atk->kind == ATK_CRITICAL) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
#endif
               prf(roomfmt,plr->firstname,atk->kind == ATK_CRITICAL
                   ? spr("critically %s",atkftr.hitverbs[2])
                   : atkftr.hitverbs[2],mon->name,
                   get_damage_descriptor(atk->rolled));
               tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);

               /*
               Did it die?  Then share out the experience, end the round
               and stop everyone's autocombat against it.
               */
               killed=check_kill_monster(mon,unum);
               if (killed != 0) {
                    done=1;
                    distribute_experience(unum,atk->exp,-1,monnum,plr->room,
                                          plr->map);
                    kill_autocombat_against_monster((unsigned)monnum);
               }
               else if (!(mon->flags&AMF_CHARMED)) {
                    /*
                    Still alive and not charmed: it may start to follow the
                    player, as when the fight began.  (A charmed monster
                    is handled by the next branch.)
                    */
                    if (mon->montype != MTYPE_ANGEL) {
                         if ((genrdn(1,100) < mon->followpct
                           || mon->alignment == ALIGN_NEUTRAL
                           || mon->alignment == ALIGN_GOOD
                           || mon->alignment == ALIGN_LAWFULGOOD)
                          && (mon->montype != MTYPE_GUARD
                           || mon->following[0] == '\0')) {
                              mon->dirty=1;
                              strcpy(mon->following,plr->firstname);
                              mon->friendly=0;
                         }
                    }
               }
               else if (sameas(mon->following,plr->firstname)) {
                    /*
                    A charmed monster hit by its own master breaks free:
                    it is no longer friendly or charmed, and every spell on
                    it with "Enslave Creature" ends.  Spell slots whose
                    spell no longer exists are cleared as well.
                    */
                    int k;         /* ability index                        */

                    mon->dirty=1;
                    mon->friendly=0;
                    mon->flags&=~AMF_CHARMED;
                    for (j=0 ; j < NMONSPELLS ; j++) {
                         if (mon->spells[j] != 0) {
                              spl=get_spell_data(mon->spells[j]);
                              if (spl != NULL) {
                                   /* end it if it is an enslaving spell */
                                   for (k=0 ; k < NRECABILS ; k++) {
                                        if (spl->abilities[k]
                                            == ABL_ENSLAVE) {
#ifdef GCWINNT
                                             perform_spell_termination_monster_upkeep(
                                                  mon,spl,
                                                  mon->spellvals[j]);
#else
                                             perform_spell_termination_monste(
                                                  mon,spl,
                                                  mon->spellvals[j]);
#endif
                                             mon->dirty=1;
                                             mon->spells[j]=0;
                                             mon->spellvals[j]=0;
                                             mon->spelldurs[j]=0;
                                        }
                                   }
                              }
                              else {
                                   /* the spell is gone: empty the slot */
                                   mon->dirty=1;
                                   mon->spells[j]=0;
                                   mon->spellvals[j]=0;
                                   mon->spelldurs[j]=0;
                              }
                         }
                    }
               }

               /*
               The weapon's own powers, for a weapon blow on a monster
               still alive: "Steal Hit Points" heals the player by the
               damage done (up to the maximum), and "Auto Use Abilities"
               fires the weapon's abilities at the monster (which may kill
               it).
               */
               if (plr->weapon != 0L && atkmove != MOVE_PUNCH
                && atkmove != MOVE_KICK && atkmove != MOVE_JUMPKICK
                && !killed) {
                    struct item *itm; /* the weapon                        */

                    itm=get_item_data(plr->weapon);
                    if (itm != NULL) {
                         /* Steal Hit Points: heal by the damage done */
                         if (item_has_ability(ABL_STEALHP,0L,itm)) {
                              plr->hp+=atk->damage;
                              if (plr->hp > plr->maxhp) {
                                   plr->hp=plr->maxhp;
                              }
                         }
                         /* Auto Use: the weapon's spell hits the monster */
                         if (item_has_ability(ABL_AUTOUSE,0L,itm)) {
                              use_monster_target(itm,unum,monnum,
                                                 DIR_AUTOUSE);
                              killed=check_kill_monster(mon,unum);
                              if (killed != 0) {
                                   done=1;
                                   killed=1;
                              }
                         }
                    }
               }

               /* did a damage shield kill the player?  (hurt 2: yes) */
               if (hurt && check_kill_user(plr,unum)) {
                    hurt=2;
                    done=1;
               }

               /*
               SMASH: when the player's strength plus level beats the
               monster's level (low 16 bits) plus its magic resistance plus
               30, the monster is knocked to the floor for smashrounds
               rounds; while it is down its attack and defence values
               suffer (see before the loop).  The comparison is unsigned
               (ja at 9:4C3A).  (The test of mon against NULL comes after
               mon has been used; the original's order.)
               */
               kmon=get_known_monster_data(mon->knownnum);
               if (kmon != NULL && mon != NULL && atkmove == MOVE_SMASH
                && !killed) {
                    smashpow=plr->str+plr->level;
                    smashres=(unsigned)mon->level+kmon->magicres+30;
                    if (smashpow > smashres) {
                         /* down it goes: the room is told first */
                         mon->flags|=AMF_DOWN;
                         mon->downrounds=smashrounds;
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("The %s is smashed to the floor defenseless!\r",
                             mon->name);
                         tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("The %s is smashed to the floor defenseless!\r",
                             mon->name);
                         tell_user(unum);
                    }
               }
          }
          else {
               /*
               No damage: the armour stopped the blow, the monster dodged,
               or the blow missed.  The room only sees these at the high
               message level (TRN_HIGH).
               */
               if (atk->kind == ATK_NODAMAGE) {
                    /* the armour took it all */
                    prf(ANSI_CLRLINE ANSI_RED);
                    prf("Your %s %s hits, but glances off its armour.\r",
                        atkftr.missverbs[0],mon->name);
                    prf_prompt(unum);
                    tell_user(unum);
                    prf(ANSI_CLRLINE ANSI_RED);
                    prf("%s's %s %s hits, but glances off its armour.\r",
                        plr->firstname,atkftr.missverbs[0],mon->name);
#ifdef GCWINNT
                    tell_room(plr->map,plr->room,unum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
#endif
               }
               else if (atk->kind == ATK_DODGED) {
                    /*
                    The monster dodged.  Both lines are built in combatbuf
                    and shown with "%s".  (sic) The player's line is the
                    result of spr() passed to sprintf() as the format, so
                    a "%" in a verb or a name would be expanded again.
                    */
                    set_dodge_msg_formats();
                    sprintf(combatbuf,spr(youfmt,atkftr.missverbs[0],
                                          mon->name));
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("%s",combatbuf);
                    tell_user(unum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,"%s %s %s but it dodges.\r",
                            plr->firstname,atkftr.missverbs[2],mon->name);
                    prf("%s",combatbuf);
#ifdef GCWINNT
                    tell_room(plr->map,plr->room,unum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
#endif
               }
               else {
                    /* a plain miss */
                    set_hit_msg_formats();
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(youfmt,atkftr.missverbs[0],mon->name);
                    prf_prompt(unum);
                    tell_user(unum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf(roomfmt,plr->firstname,atkftr.missverbs[2],
                        mon->name);
#ifdef GCWINNT
                    tell_room(plr->map,plr->room,unum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
#endif
               }
#ifndef GCWINNT
               tell_room(plr->map,plr->room,unum,-1,TRN_HIGH,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
#endif
          }

          /* set up both fighters again for the next blow */
          if (!done) {
               pick_random_attack_move();
               if (!move_player_to_fighter(plr,&atkftr,AGRP_NONE)
                || !move_monster_to_fighter(mon,&defftr,0,
                                            get_user_align_group(plr))) {
                    return(0);
               }
          }
     }

     /*
     The round is over.  Unless the monster or the player died, carry on
     with autocombat; a backstab becomes a normal attack for the rounds
     that follow.
     */
     if (!killed && hurt != 2) {
          if (atktype == MOVE_BACKSTAB) {
               atkmove=MOVE_NORMAL;
          }
          engage_autocombat(unum,-1,monnum,0,0);
     }
     return(atk->kind);
}

/*
A monster's attack round against a player.  The monster background
cycle calls this when a monster in the player's room fights him
(do_monster_combat(), LJNBKGND 6:37CF and four more calls), as do the
free attack a monster gets on a player who walks in
(give_monsters_a_free_attack(), LJNMONST 8:64DE) and a charmed
monster's fight (do_charmed_monster_combat(), LJNACMB 15:13E3).

First come the reasons not to attack at all: the monster or the player
is missing, the monster has not got a full round of energy, the room is
protected, the monster has no known-monster record, the player carries
the item that keeps this monster away (ABL_NOATTACKITEM), the player is
down and the monster will not hit a helpless foe, the two are not in
the same room, or the monster is fleeing (ABL_FLEE, inferred) or
confused.  A monster missing from its room's monster list is put back
and announced ("%s appears!") on the way.

Then the monster attacks up to six times, as long as its energy lasts.
Each time it picks one of its five attack slots at random, by the
cumulative percentages of the known-monster record, and the slot's type
decides what it does: cast a spell (monster_cast()), try to rob the
player (monster_rob_user()), or strike.  A strike is worked out by
calculate_attack() from the two fighters, costs the monster the blow's
energy, takes the damage off the player and shows the player and the
rest of the room what happened: a hit, a hit the armour stopped, a
dodge or a miss.  A hit also lets the player's damaging shields
(worn items and spells with ABL_DAMAGESHIELD) hurt the monster back,
may cast the slot's hit spell, and may knock out or kill the player;
a kill shares out the experience.

After the round the monster may cast a random spell, and it may start
to follow the player (or stop following).  Returns the outcome of the
last blow (ATK_xxx), or 0 when no blow was struck (0 is also ATK_MISS).
*/
int EXPORT
attack_monster_user(               /* a monster attacks a player           */
long monnum,                       /*   active number of the monster       */
int usrnum)                        /*   channel of the player attacked     */
{
     struct player *plr;           /* the player attacked                  */
     struct actmon *mon;           /* the attacking monster                */
     struct monster *kmon;         /* its known-monster record             */
     struct atkres *res;           /* outcome of the last blow, or NULL    */
     long msgnum;                  /* WCCMSG number of a shield message    */
     struct mudmsg *shieldmsg;     /* that shield message                  */
     struct mudmsg *hitmsg;        /* the attack slot's hit message        */
     struct mudmsg *defmsg;        /* its deflect/dodge message            */
     struct mudmsg *missmsg;       /* its miss message                     */
     struct room *rm;              /* the monster's room                   */
     int slot;                     /* attack slot in use, 0..4             */
     int roll;                     /* percentage roll for the slot         */
     int i;                        /* loop index; also monster_cast() code */
     int dmg;                      /* damage a shield does to the monster  */
     char stopatk;                 /* 1: no more blows this round          */
     int rounds;                   /* attacks tried this round             */
     char fightover;               /* 1: the player died, fight is over    */
     char wasup;                   /* 1: player had hit points before      */
     int noatk;                    /* ABL_NOATTACKITEM item number         */
     int tgttype;                  /* match_combat_target() target type    */

     /* look up both sides and start with nothing done */
     plr=get_player(usrnum);
     mon=get_monster_data(monnum);
     res=NULL;
     defmsg=NULL;
     missmsg=NULL;
     slot=0;
     stopatk=0;
     fightover=0;

     /* both must exist */
     if (mon == NULL || plr == NULL) {
          return(0);
     }

     /* a monster only attacks with a full round of energy */
     if (mon->energy < mon->maxenergy) {
          return(0);
     }

     /*
     Nobody fights in a protected room.  (sic) rm is not tested for NULL:
     a monster whose room record cannot be loaded would be read through a
     NULL pointer.
     */
     rm=get_room_data(mon->room,mon->map);
     if (rm->flags&RF_PROTECTED) {
          return(0);
     }

     /* the monster needs its known-monster (master) record */
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          return(0);
     }

     /*
     ABL_NOATTACKITEM ("Do not Attack if Item Nmbr"): the monster leaves
     alone a player who carries the item whose number is the ability's
     value.  A player who attacks such a monster himself loses that
     protection for a while: the item number is kept in plr->lastmon,
     and as long as it is there the monster fights back.  plr->lastmoncnt
     counts the calls down from 100; when it runs out the item protects
     again.  (The same fields are read by LJNUTIL.C, 2:F78E.  Purpose
     inferred from the code.)
     */
     if (monster_has_ability(ABL_NOATTACKITEM,0,mon,kmon)) {
          noatk=get_monster_ability_value(ABL_NOATTACKITEM,0L,mon,kmon);
          tgttype=2;               /* starting value; the call below sets it */
          if (is_inside_autocombat(usrnum)
           && match_combat_target(usrnum,kmon->name,&tgttype) != 0L) {
               /*
               The player's auto-combat target has this monster's name:
               he is attacking it.  Suspend the item's protection (count
               100), or count down if it is already suspended.
               */
#ifdef GCWINNT
               if (plr->lastmon != noatk) {
#else
               if (noatk != plr->lastmon) {
#endif
                    plr->lastmoncnt=100;
                    plr->lastmon=noatk;
               }
               else {
                    plr->lastmoncnt--;
               }
          }
#ifdef GCWINNT
          if (plr->lastmon != noatk) {
#else
          if (noatk != plr->lastmon) {
               /*
               The protection is in force.  Does the player carry the
               item, in the inventory or on the key ring?  Then his
               auto-combat stops, every auto-combat against this monster
               stops, and the monster does not attack.
               */
#endif
               for (i=0 ; i < NINVITEMS ; i++) {
#ifdef GCWINNT
                    if (plr->items[i] == noatk) {
#else
                    /* (sic) keys[] has only NKEYS (50) slots: from i=50 */
                    /* on this reads past it, into keyuses[] and beyond  */
                    if (noatk == plr->items[i]) {
#endif
                         kill_autocombat(usrnum,1);
                         kill_autocombat_against_monster(monnum);
                         return(0);
                    }
#ifdef GCWINNT
                    if (plr->keys[i] == noatk) {
#else
                    if (noatk == plr->keys[i]) {
#endif
                         kill_autocombat(usrnum,1);
                         kill_autocombat_against_monster(monnum);
                         return(0);
                    }
               }
          }
          else if (plr->lastmoncnt <= 0) {
               /* the suspension is over: the item protects again */
               plr->lastmon=0L;
               plr->lastmoncnt=0;
          }
          else {
#ifdef GCWINNT
               plr->lastmoncnt+=-1;
#else
               /* still suspended: count down and fight */
               plr->lastmoncnt--;
#endif
          }
     }

     /*
     A player who is down (no hit points left): good and neutral monsters
     (and any alignment code outside the table) leave him alone.  Evil,
     chaotic evil, neutral evil, lawful evil and (note) lawful good
     monsters go on hitting him, except guards, which stop unless he is
     a known evil-doer (80 evil points or more).
     */
     if (plr->hp <= 0) {
          switch (kmon->alignment) {
          case ALIGN_EVIL:
          case ALIGN_CHAOTICEVIL:
          case ALIGN_LAWFULGOOD:
          case ALIGN_NEUTRALEVIL:
          case ALIGN_LAWFULEVIL:
               if (mon->montype == MTYPE_GUARD && plr->evil < 80) {
                    return(0);
               }
               break;
          default:
               return(0);
          }
     }

     /*
     If the monster is not listed in its room (confirm_monster_in_room()
     returns -1), put it back in the room's list and announce it.
     */
     if (confirm_monster_in_room(mon->room,mon->map,mon->number) == -1) {
          prf("%s appears!\r",mon->name);
          tell_room(mon->map,mon->room,-1,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                    TELL_NOCOLOR);
          add_monster_to_room(NULL,mon->room,mon->map,mon->number);
     }

     /* the player must be in the monster's room */
     if (mon->room != plr->room || mon->map != plr->map) {
          return(0);
     }

     /* a fleeing monster (ABL_FLEE) does not attack (inferred) */
     if (monster_has_ability(ABL_FLEE,0,mon,kmon)) {
          return(0);
     }

     /* nor does a confused one (check_monster_confusion() decides) */
     if (check_monster_confusion(mon)) {
          return(0);
     }

     /*
     The fight is on.  The player is marked as attacked this round, stops
     sneaking, resting and meditating, and any exit he was about to take
     is cancelled.  The monster now targets him and is active.
     */
     plr->status2|=ST2_ATTACKED;
     plr->status&=~ST_SNEAKING;
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     stop_users_exit(usrnum);
     mon->target=usrnum;
     mon->dirty=1;
     mon->inactive=0;

     /* monsters always strike plain blows */
     atktype=atkmove=MOVE_NORMAL;

     /*
     The attack round: up to six attacks, until the monster runs out of
     energy or the fight ends.
     */
     rounds=0;
     while (!stopatk && rounds <= 5) {
          rounds++;

          /* was the player still standing before this attack? */
          wasup=(plr->hp > 0) ? 1 : 0;

          /*
          Pick the attack slot: atkpcts[] holds cumulative percentages,
          the first slot whose percentage is above the roll (0..100) is
          used.  If none is, the slot of the previous attack (at first
          slot 0) is used again.
          */
          roll=genrdn(0,100);
          for (i=0 ; i < NMONATTACKS ; i++) {
               if (kmon->atkpcts[i] > roll) {
                    slot=i;
                    break;
               }
          }

          /* what kind of attack is it? */
          switch (kmon->atktypes[slot]) {
          case MATK_NONE:
          default:
               /* an unused slot (or an unknown type): no attack this time */
               continue;
          case MATK_SPELL:
               /*
               Cast the slot's spell.  monster_cast() returns 2 when the
               spell killed the player, which ends the fight.  0 means
               no spell was cast; then a monster whose first slot is a
               normal attack strikes with that slot instead.  Any other
               result ends this attack.
               */
               i=monster_cast(mon,kmon,slot,usrnum,plr,0);
               if (i != 0) {
                    if (i == 2) {
                         fightover=1;
                         stopatk=1;
                    }
                    continue;
               }
               slot=0;
#ifdef GCWINNT
               if (kmon->atktypes[slot] != MATK_NORMAL) {
#else
               if (kmon->atktypes[0] != MATK_NORMAL) {
#endif
                    continue;
               }
               break;
          case MATK_ROB:
               /*
               Try to rob the player.  If no robbery happened, a monster
               whose first slot is a normal attack strikes with that slot
               instead (falling through into the next case).
               */
               if (monster_rob_user(mon,kmon,slot,usrnum,plr)) {
                    continue;
               }
               slot=0;
#ifdef GCWINNT
               if (kmon->atktypes[slot] != MATK_NORMAL) {
#else
               if (kmon->atktypes[0] != MATK_NORMAL) {
#endif
                    continue;
               }
          case MATK_NORMAL:
               /* a normal attack: strike (below) */
               break;
          }

          /*
          A strike.  The monster has fought this round.  Set up both
          fighters: the monster with the chosen slot (AGRP_NONE: no
          "defence against good or evil" for it), the player against the
          monster's alignment group.  If either cannot be set up, give
          up with 0.
          */
          mon->flags|=AMF_FOUGHT;
          if (!move_monster_to_fighter(mon,&atkftr,slot,AGRP_NONE)
           || !move_player_to_fighter(plr,&defftr,
                                      get_monster_align_group(kmon))) {
               return(0);
          }

          /*
          A knocked-down monster counts down its rounds on the floor.
          When they are over it gets up (shown to the player and the
          room); until then it fights with the smash penalty taken off
          its attack and defence values.
          */
          if (mon->flags&AMF_DOWN) {
               mon->downrounds--;
               if (mon->downrounds <= 0) {
                    mon->flags&=~AMF_DOWN;
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("Slightly dazed the %s rises from the floor.\r",
                        mon->name);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("Slightly dazed the %s rises from the floor.\r",
                        mon->name);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    /* still on the floor: weaker attack and defence */
#ifdef GCWINNT
                    if (atkftr.av < smashpenalty) {
#else
                    if (smashpenalty > atkftr.av) {
#endif
                         atkftr.av=0;
                    }
                    else {
                         atkftr.av-=smashpenalty;
                    }
#ifdef GCWINNT
                    if (atkftr.dv < smashpenalty) {
#else
                    if (smashpenalty > atkftr.dv) {
#endif
                         atkftr.dv=0;
                    }
                    else {
                         atkftr.dv-=smashpenalty;
                    }
               }
          }

          /* roll the blow */
          res=calculate_attack(&atkftr,&defftr);

          /*
          A player with DEBUG switched on (uflags[].debug is DBG_ON, a
          sysop setting) sees both sides' combat numbers: attack and
          defence values, damage resistance, dodge, energy per attack,
          damage range and critical chance.
          */
          if (uflags[usrnum].debug == DBG_ON) {
               prf(ANSI_CLRLINE);
               prf(ANSI_BOLD ANSI_FGRED);
               prf("Attacker        ");
               prf("AV %-5d DV %-5d ",atkftr.av,atkftr.dv);
               prf("DR %-5d DG %-4d ",atkftr.dr,atkftr.dodge);
               prf("EU %-5d D %5d/%-5d CR %3d\r",(int)atkftr.energy,
                   atkftr.mindmg,atkftr.maxdmg,atkftr.crit);
               prf(ANSI_FGBROWN);
               prf("Attackee (You) ");
               prf("AV %-5d DV %-5d ",defftr.av,defftr.dv);
               prf("DR %-5d DG %-4d ",defftr.dr,defftr.dodge);
               prf("EU %-5d D %5d/%-5d CR %3d\r",(int)defftr.energy,
                   defftr.mindmg,defftr.maxdmg,defftr.crit);
               tell_user(usrnum);
          }

          /*
          Not enough energy left for this blow: it is not struck, counts
          as a miss (the return value) and ends the round.
          */
          if (res->energy > mon->energy) {
               res->kind=ATK_MISS;
               break;
          }

          /* pay for the blow; stop when the next one cannot be paid */
          mon->dirty=1;
          mon->energy-=res->energy;
          if (res->energy > mon->energy) {
               stopatk=1;
          }

          /*
          Take the damage off the player (it is not capped at his hit
          points here) and give him the blow's poison if that is more
          than he has.  calculate_attack() always leaves poison at 0,
          so in practice this never poisons.
          */
          plr->hp-=res->damage;
          if (res->poison > plr->poison) {
               plr->poison=res->poison;
          }

          if (res->damage > 0) {
               /*
               A hit.  First the player's damaging shields strike back:
               every worn item with ABL_DAMAGESHIELD does 1 to value+1
               points of damage to the monster (at least 1 point), shown
               with the item's ABL_SHOCKMSG message: WCCMSG text 1 to
               the player, text 3 to the room.  The hit points are then
               kept within the monster's maximum.  A monster brought to
               0 hit points or below this way is not killed here; this
               function goes on with the round (the death is presumably
               noticed elsewhere, inferred).
               */
               for (i=0 ; i < NWORN ; i++) {
                    if (plr->worn[i] != 0L) {
                         dmg=get_item_ability_value(ABL_DAMAGESHIELD,
                                                    plr->worn[i],NULL);
                         if (dmg != 0) {
                              dmg=genrdn(1,dmg+1 < 1 ? 1 : dmg+1);
                              mon->hp-=dmg;
                              if (mon->hp > kmon->maxhp) {
                                   mon->hp=kmon->maxhp;
                              }
                              msgnum=get_item_ability_value(ABL_SHOCKMSG,
                                                            plr->worn[i],NULL);
                              shieldmsg=NULL;
                              if (msgnum != 0L) {
                                   shieldmsg=get_message_data(msgnum);
                              }
                              if (shieldmsg != NULL) {
                                   prf(shieldmsg->msgs[0],mon->name,dmg);
                                   prf("\r");
                                   tell_user(usrnum);
                                   prf(shieldmsg->msgs[2],mon->name,dmg);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,-1,usrnum,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                         }
                    }
               }

               /*
               The same for the spells in effect on the player: the
               spell's ABL_DAMAGESHIELD value, or the value rolled for it
               when the ability has no fixed value.
               */
               for (i=0 ; i < NSPELLCAST ; i++) {
                    if (plr->spells[i] != 0) {
                         dmg=get_spell_ability_value(ABL_DAMAGESHIELD,
                                                     plr->spells[i],NULL);
                         if (dmg == 0
                          && spell_has_ability(ABL_DAMAGESHIELD,plr->spells[i],
                                               NULL)) {
                              dmg=plr->spellvals[i];
                         }
                         if (dmg != 0) {
                              dmg=genrdn(1,dmg+1 < 1 ? 1 : dmg+1);
                              mon->hp-=dmg;
                              if (mon->hp > kmon->maxhp) {
                                   mon->hp=kmon->maxhp;
                              }
                              /* (sic) the message is looked up on worn  */
                              /* item slot i, not on the spell (the code */
                              /* was evidently copied from the loop      */
                              /* above); the spell's own ABL_SHOCKMSG is */
                              /* never used                              */
                              msgnum=get_item_ability_value(ABL_SHOCKMSG,
                                                            plr->worn[i],NULL);
                              shieldmsg=NULL;
                              if (msgnum != 0L) {
                                   shieldmsg=get_message_data(msgnum);
                              }
                              if (shieldmsg != NULL) {
                                   prf(shieldmsg->msgs[0],mon->name,dmg);
                                   prf("\r");
                                   tell_user(usrnum);
                                   prf(shieldmsg->msgs[2],mon->name,dmg);
                                   prf("\r");
                                   tell_room(plr->map,plr->room,-1,usrnum,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                         }
                    }
               }

               /*
               The hit message, from the slot's WCCMSG record if it has
               one, else built from the weapon's hit verbs ("critically"
               is added for a critical hit).  The record's texts get two
               extra "*" arguments, so that a text with more %s fields
               than expected prints "*" there (inferred).  Each line has
               its first letter upper-cased, as it starts with the
               monster's name.
               */
               prf(ANSI_CLRLINE ANSI_BOLD ANSI_FGRED);
               if (kmon->hitmsgs[slot] != 0L) {
                    hitmsg=get_message_data(kmon->hitmsgs[slot]);
               }
               else {
                    hitmsg=NULL;
               }

               /* to the player: WCCMSG text 1, with the damage */
               if (hitmsg != NULL) {
                    sprintf(combatbuf,hitmsg->msgs[0],mon->name,res->rolled,
                            "*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
               }
               else {
                    sprintf(combatbuf,"%s %s you for %d damage!\r",mon->name,
                            res->kind == ATK_CRITICAL
                            ? spr("critically %s",atkftr.hitverbs[1])
                            : atkftr.hitverbs[1],res->rolled);
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
               }
               prf_prompt(usrnum);
               tell_user(usrnum);

               /* to the rest of the room: text 2, damage as text */
#ifdef GCWINNT
               if (res->kind == ATK_CRITICAL) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
               }
#else
               prf(ANSI_CLRLINE ANSI_LTRED);
#endif
               if (hitmsg != NULL) {
                    sprintf(combatbuf,hitmsg->msgs[1],mon->name,plr->firstname,
                            get_damage_descriptor(res->rolled),"*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
               }
               else {
                    sprintf(combatbuf,"%s %s %s for %s damage!\r",mon->name,
                            res->kind == ATK_CRITICAL
                            ? spr("critically %s",atkftr.hitverbs[2])
                            : atkftr.hitverbs[2],plr->firstname,
                            get_damage_descriptor(res->rolled));
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
               }
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);

               /*
               The slot's hit spell, cast with slot -1.  If it kills the
               player (2), the fight is over and the monster stops
               following anyone.
               */
               if (kmon->hitspells[slot] != 0
                && monster_cast(mon,kmon,-1,usrnum,plr,
                                kmon->hitspells[slot]) == 2) {
                    stopatk=1;
                    fightover=1;
                    mon->following[0]='\0';
               }
               if (fightover) {
                    continue;
               }

               /*
               Knocked out by this blow (he was up before it and is down
               now)?  Then the monster stops following him.
               */
               if (plr->hp <= 0 && wasup) {
                    knock_out_user(-1,plr);
                    mon->following[0]='\0';
               }

               /*
               Killed?  Then the round and the fight are over, and the
               experience for the kill is shared out (no player killer:
               -1; no monster victim: NOMONSTER).
               */
               if (check_kill_user(plr,usrnum)) {
                    stopatk=1;
                    fightover=1;
                    mon->following[0]='\0';
                    if (res->exp > 0L) {
                         distribute_experience(-1,res->exp,usrnum,NOMONSTER,
                                               mon->room,mon->map);
                    }
               }
          }
          else if (res->kind == ATK_NODAMAGE) {
               /*
               The blow hit but the armour took it all: the slot's
               deflect message if it has one (WCCMSG text 1 to the
               player, text 2 to the room), else built-in texts.  Only
               players who want every message (TRN_HIGH) see the room
               line.
               */
               if (kmon->defmsgs[slot] != 0L) {
                    defmsg=get_message_data(kmon->defmsgs[slot]);
               }
               if (defmsg != NULL) {
                    prf(ANSI_CLRLINE ANSI_RED);
                    sprintf(combatbuf,defmsg->msgs[0],mon->name,
                            atkftr.missverbs[1],"*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_RED);
                    sprintf(combatbuf,defmsg->msgs[1],mon->name,
                            atkftr.missverbs[1],plr->firstname,
                            get_possessive_pronoun(usrnum),"*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_RED);
                    sprintf(combatbuf,
                            "%s's %s hits you, but your armour deflects.\r",
                            mon->name,atkftr.missverbs[1]);
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_RED);
                    sprintf(combatbuf,
                            "%s's %s hits %s, but glances off %s armour.\r",
                            mon->name,atkftr.missverbs[1],plr->firstname,
                            get_possessive_pronoun(usrnum));
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          else if (res->kind == ATK_DODGED) {
               /*
               The player dodged.  If the slot has both a deflect/dodge
               and a miss message, the player sees text 3 of the first
               and the room text 1 of the second (the original's choice
               of texts); else built-in texts.
               */
               if (kmon->defmsgs[slot] != 0L) {
                    defmsg=get_message_data(kmon->defmsgs[slot]);
               }
               if (kmon->missmsgs[slot] != 0L) {
                    missmsg=get_message_data(kmon->missmsgs[slot]);
               }
               if (defmsg != NULL && missmsg != NULL) {
                    /*
                    Fetching the miss message may have reused the cache
                    slot of the first one: fetch it again if so (and the
                    second one again further down, likewise).
                    */
                    if (defmsg->number != kmon->defmsgs[slot]) {
                         defmsg=get_message_data(kmon->defmsgs[slot]);
                    }
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,defmsg->msgs[2],mon->name,
                            atkftr.missverbs[1],atkftr.weapon,"*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    if (missmsg->number != kmon->missmsgs[slot]) {
                         missmsg=get_message_data(kmon->missmsgs[slot]);
                    }
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,missmsg->msgs[0],mon->name,
                            atkftr.missverbs[2],plr->firstname,atkftr.weapon,
                            get_subject_pronoun(usrnum),"*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,"%s %s you with %s, but you dodge!\r",
                            mon->name,atkftr.missverbs[1],atkftr.weapon);
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,"%s %s %s with its %s, but %s dodges.\r",
                            mon->name,atkftr.missverbs[2],plr->firstname,
                            atkftr.weapon,get_subject_pronoun(usrnum));
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          else {
               /*
               A miss: the slot's miss message if it has one (text 2 to
               the player, text 3 to the room), else built-in texts.
               */
               if (kmon->missmsgs[slot] != 0L) {
                    missmsg=get_message_data(kmon->missmsgs[slot]);
               }
               if (missmsg != NULL) {
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,missmsg->msgs[1],mon->name,
                            atkftr.missverbs[1],atkftr.weapon,"*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,missmsg->msgs[2],mon->name,
                            atkftr.missverbs[2],plr->firstname,atkftr.weapon,
                            "*","*");
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s\r",combatbuf);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,"%s %s you with %s.\r",mon->name,
                            atkftr.missverbs[1],atkftr.weapon);
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    sprintf(combatbuf,"%s %s %s with its %s.\r",mon->name,
                            atkftr.missverbs[2],plr->firstname,atkftr.weapon);
                    combatbuf[0]=toupper(combatbuf[0]);
                    prf("%s",combatbuf);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
          }
     }

     /*
     If the fight is not over, the monster may cast one of its after-
     combat spells (monster.spells[], monster_cast_random_spell()).
     */
     if (!fightover) {
          monster_cast_random_spell(kmon,mon,usrnum,plr);
     }

     /*
     Following.  Not after a kill, never for an angel, and not for a
     guard that already follows someone.  Otherwise the monster starts
     to follow the player with its follow chance (monster.followpct, as
     an enemy, not a friend); if the roll fails, a monster that is not
     good, lawful good or neutral stops following anyone.  (The test
     kmon != NULL is redundant: a NULL kmon returned 0 at the start.)
     */
     if (!fightover && kmon != NULL && kmon->montype != MTYPE_ANGEL
      && (kmon->montype != MTYPE_GUARD || mon->following[0] == '\0')) {
          if (genrdn(1,100) < kmon->followpct) {
               mon->dirty=1;
               strcpy(mon->following,plr->firstname);
               mon->friendly=0;
          }
          else if (mon->alignment != ALIGN_LAWFULGOOD
                && mon->alignment != ALIGN_GOOD
                && mon->alignment != ALIGN_NEUTRAL) {
               mon->dirty=1;
               mon->following[0]='\0';
          }
     }

     /* the outcome of the last blow (ATK_xxx), 0 if none was struck */
     return(res != NULL ? res->kind : 0);
}

/*
One blow of a fight between two monsters: the attacker monster hits at
the target monster.  It is called from the monster background cycle
(do_monster_combat(), LJNBKGND 6:39E6) and for a player's charmed
monster fighting for its master (do_charmed_monster_combat(), LJNACMB
15:1548; the situations are inferred from the callers' names).  No
player takes part, so there are no "you" messages: the whole room sees
one line telling what happened (an attack that drew blood, a glance
off the armour, a dodge, a miss, or the kill).

The attacker only strikes when it has a full round of energy, has a
known-monster record and does not have the ability ABL_FLEE.  Both
sides are set up with move_monster_to_fighter() (always the first
attack slot) and calculate_attack() rolls the blow.  The blow's energy
cost is taken from the attacker; the damage (at most the target's hit
points) and any poison are given to the target.  If the target has a
damaging shield (ABL_DAMAGESHIELD) and the blow hurt or killed it, the
attacker takes a random amount of damage back.  When the target dies,
distribute_experience() hands out the experience in the attacker's
room and every auto-combat against the dead monster is stopped.

Returns the outcome of the blow (ATK_xxx, from struct atkres.kind), or
0 when no blow was struck.  0 is also ATK_MISS, so a caller cannot tell
a miss from a blow that never happened (the original's choice).
*/
int EXPORT
attack_monster_monster(            /* one monster attacks another          */
long attacker,                     /*   active number of the attacker      */
long target)                       /*   active number of the target        */
{
     struct actmon *tgt,*atk;      /* the target and the attacker          */
     struct monster *kmon;         /* the attacker's known-monster record  */
     struct atkres *res;           /* outcome of the blow                  */
     int slot;                     /* attack slot used (always 0)          */
     char tgtname[30];             /* the target's name, for the message   */
     int dmg;                      /* damage the target's shield does back */
#ifndef GCWINNT

#endif
     /* look up both monsters in the active-monster cache */
     tgt=get_monster_data(target);
     atk=get_monster_data(attacker);
     slot=0;                       /* attack slot: always the first one    */
#ifndef GCWINNT

#endif
     /*
     The attacker needs both records and a full round of energy left
     (actmon.energy is unsigned, so this compare is unsigned: 9:649C jae).
     */
#ifdef GCWINNT
     if (atk == NULL || tgt == NULL) {
#else
     if (atk == NULL || tgt == NULL
      || atk->energy < atk->maxenergy) {
#endif
          return(0);
     }
#ifdef GCWINNT
     if (atk->energy < atk->maxenergy) {
          return(0);
     }
#else

#endif
     /*
     It also needs its known-monster (master) record, and a monster with
     the ability ABL_FLEE (60) never starts a fight with another monster
     (purpose inferred from the ability's name).
     */
     kmon=get_known_monster_data(atk->knownnum);
#ifdef GCWINNT
     if (kmon == NULL) {
#else
     if (kmon == NULL || monster_has_ability(ABL_FLEE,0,atk,kmon)) {
#endif
          return(0);
     }
#ifdef GCWINNT
     if (monster_has_ability(ABL_FLEE,0,atk,kmon)) {
          return(0);
     }
#else

#endif
     /*
     Mark the blow as a plain attack, for calculate_attack() and the
     message code (atkmove and atktype live in LJNACMB.C).
     */
     atktype=atkmove=MOVE_NORMAL;
#ifndef GCWINNT

#endif
     /*
     Set up both sides.  The attacker is told its own alignment group as
     the opponent's, so no "defence against good or evil" bonus applies
     to it; the target is told AGRP_NONE, which is no group at all, so
     it gets no such bonus either (only Shadow Stealth still counts).
     */
     if (!move_monster_to_fighter(atk,&atkftr,slot,
                                  get_monster_align_group(kmon))
      || !move_monster_to_fighter(tgt,&defftr,0,AGRP_NONE)) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /*
     Roll the blow, and give up if the attacker cannot pay its energy
     cost.  Code-matching note: the source reads res->energy (and
     res->poison below) twice, and the compiler keeps each in a
     temporary on the stack (9:6551-65BA).  Copying them into named
     locals instead changes the code.
     */
     res=calculate_attack(&atkftr,&defftr);
     if (res->energy > atk->energy) {
          return(0);
     }
     atk->energy-=res->energy;
#ifndef GCWINNT

#endif
     /* the target cannot lose more hit points than it has */
     if (res->damage > tgt->hp) {
          res->damage=tgt->hp;
     }
     tgt->hp-=res->damage;
#ifndef GCWINNT

#endif
     /* poison only ever gets stronger, never weaker (always 0 in 1.11p) */
     if (res->poison > tgt->poison) {
          tgt->poison=res->poison;
     }
#ifndef GCWINNT

#endif
     /* both cache slots have changed and must be written back */
     tgt->dirty=1;
     atk->dirty=1;
#ifndef GCWINNT

#endif
     /*
     Keep the target's name: check_kill_monster() may remove the dead
     monster, and the kill message still needs to name it.
     */
     strcpy(tgtname,tgt->name);
     if (check_kill_monster(tgt,-1)) {
#ifndef GCWINNT

#endif
          /*
          The target died.  Its damaging shield (ABL_DAMAGESHIELD) still
          hurts the attacker: a random 1 to value+1 hit points (a value
          below 0 still does 1 point).  The cap at the attacker's maximum
          hit points can only matter if it was already above it.  Nothing
          here checks whether the shield kills the attacker; its hit
          points can drop to 0 or below until a later check.
          */
          dmg=get_monster_ability_value(ABL_DAMAGESHIELD,0L,tgt,NULL);
          if (dmg != 0) {
               dmg=genrdn(1,max(1,dmg+1));
               atk->hp-=dmg;
               if (atk->hp > atk->maxhp) {
                    atk->hp=atk->maxhp;
               }
          }
#ifndef GCWINNT

#endif
          /* tell the attacker's room about the kill, in bright white */
          prf(ANSI_CLRLINE ANSI_BOLD ANSI_FGGREY);
          sprintf(combatbuf,"%s just killed %s.\r",atk->name,tgtname);
          combatbuf[0]=toupper(combatbuf[0]);
          prf("%s",combatbuf);
          tell_room(atk->map,atk->room,-1,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                    TELL_NOCOLOR);
#ifndef GCWINNT

#endif
          /*
          Hand out the blow's experience in the attacker's room.  The
          first -1 says no player made the kill and the second that the
          victim is not a player: it is the monster "target" (who gets
          the experience is decided by distribute_experience(); inferred
          from its arguments).  Then every player still fighting the dead
          monster stops auto-combat.
          */
          distribute_experience(-1,res->exp,-1,target,atk->room,atk->map);
          kill_autocombat_against_monster(target);
     }
     else {
#ifndef GCWINNT

#endif
          /* the target survived: build the room's line for this blow */
          if (res->damage > 0) {
#ifndef GCWINNT

#endif
               /*
               The blow drew blood.  The target's damaging shield hurts
               the attacker as above.
               */
               dmg=get_monster_ability_value(ABL_DAMAGESHIELD,0L,tgt,NULL);
               if (dmg != 0) {
                    dmg=genrdn(1,max(1,dmg+1));
                    atk->hp-=dmg;
                    if (atk->hp > atk->maxhp) {
                         atk->hp=atk->maxhp;
                    }
               }
               prf(ANSI_CLRLINE ANSI_LTRED);
               sprintf(combatbuf,"%s just attacked %s!\r",atk->name,
                       tgt->name);
#ifdef GCWINNT
               /* capitalise the line and show it to the target's room */
               combatbuf[0]=toupper(combatbuf[0]);
               prf("%s",combatbuf);
#endif
          }
          else if (res->kind == ATK_NODAMAGE) {
#ifndef GCWINNT

#endif
               /* a hit that the target's armour stopped completely */
               prf(ANSI_CLRLINE ANSI_RED);
               sprintf(combatbuf,"%s's just glanced off of %s's armour.\r",
                       atk->name,tgt->name);
#ifdef GCWINNT
               combatbuf[0]=toupper(combatbuf[0]);
               prf("%s",combatbuf);
#endif
          }
          else if (res->kind == ATK_DODGED) {
#ifndef GCWINNT

#endif
               /* the target dodged: the line names the target first */
               prf(ANSI_CLRLINE ANSI_CYAN);
               sprintf(combatbuf,"%s just dodged an attack from %s.\r",
                       tgt->name,atk->name);
#ifdef GCWINNT
               combatbuf[0]=toupper(combatbuf[0]);
               prf("%s",combatbuf);
#endif
          }
          else {
#ifndef GCWINNT

#endif
               /* a plain miss */
               prf(ANSI_CLRLINE ANSI_CYAN);
               sprintf(combatbuf,"%s just missed an attack against %s.\r",
                       atk->name,tgt->name);
#ifdef GCWINNT
               combatbuf[0]=toupper(combatbuf[0]);
               prf("%s",combatbuf);
#endif
          }
#ifndef GCWINNT

          /* capitalise the line and show it to the target's room */
          combatbuf[0]=toupper(combatbuf[0]);
          prf("%s",combatbuf);
#endif
          tell_room(tgt->map,tgt->room,-1,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                    TELL_NOCOLOR);
     }
     /* the outcome of the blow (res was set by calculate_attack() above) */
     return(res->kind);
}
