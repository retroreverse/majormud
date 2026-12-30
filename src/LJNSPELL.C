/***************************************************************************
 *                                                                         *
 *   LJNSPELL.C                                                            *
 *                                                                         *
 *   Spell casting.  Every spell cast in the game goes through one of four *
 *   engines in this file, chosen by what the spell is aimed at:           *
 *   cast_no_target() for spells that need no target (self, room and area  *
 *   spells), cast_user_target() for spells aimed at another player,       *
 *   cast_monster_target() for spells aimed at a monster and               *
 *   cast_item_target() for spells cast on an item.  The CAST command      *
 *   (LJNCMDB), the use-item commands (LJNUSE), autocombat (LJNACMB) and   *
 *   scripted actions (LJNSPEC) call them.  Around the engines sit the     *
 *   helpers they share: target checks for single and area spells, putting *
 *   a lasting spell into a player's or monster's active-spell slots, the  *
 *   "you cast ..." messages, room-wide effects (lasting room spells, evil *
 *   warnings, stat updates, bashing exits) and material components.       *
 *   LJNMONST and LJNROOMC reuse several of these helpers for spells cast  *
 *   by monsters and by rooms.  The end of the file holds the per-round    *
 *   and end-of-spell effects of active spells on players and monsters,    *
 *   which the background cycle (LJNBKGND) runs, and                       *
 *   get_spell_match_type(), which tells the CAST command which kinds of   *
 *   names (players, monsters, items) a spell may be aimed at.             *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/*
Compiling this file with Borland C++ 4.52 gives hundreds of harmless
warnings: narrowing assignments from int to char or int ("sig"), and
variables or parameters that are set or declared but never read ("use",
"par").  The compiler stops after 100 warnings, so these kinds are
switched off here.  This changes no code.
*/
#pragma warn -sig
#pragma warn -use
#pragma warn -par

/* game state and other objects' arguments */
#define TOURN_ON         2         /* tournament play is on                */
#define NOUSER        (-1)         /* no player involved (user argument)   */
#define NOMONSTER   0xFFFF         /* no monster involved                  */
#define ANYGENIDX   65000U         /* generate_monster(): no upper limit   */
#define KIND_ATTACK      0         /* add_evil_points() kind: an attack    */
#define EVIL_SPELL_PTS  10         /* evil points for an evil spell        */
#define EVIL_TICKS      11         /* rounds an evil timer runs            */
#define EVIL_OUTLAW     40         /* evil points from which one is Outlaw */
#define CALC_KEEPCUR     2         /* calculate_secondary_stats(): redo    */
                                   /*   the stats, keep hp and mana        */
#define HOW_SPELL        6         /* move_user() how: sent by a spell     */
#define MODE_CAST        0         /* cast_no_target() mode: CAST command  */
#define MODE_ITEM        1         /*   an item or a scripted action       */
#define MODE_CHAIN       2         /*   a chained "Cast on ending" spell   */

/* silly_spell(): the kind of target (index of its targkinds[]) */
#define SK_NONE          0         /* no target                            */
#define SK_USER          1         /* a player                             */
#define SK_MONSTER       2         /* a monster                            */
#define SK_ITEM          3         /* an item                              */

/* count_valid_targets(): bits of its flags result */
#define CVTF_EVIL     0x01         /* hitting some counted target is evil  */
#define CVTF_ONLYHIDDEN 0x02       /* the evil targets are all hidden      */

/* casting rules */
#define MAXTRIES        20         /* attempts of one cast at a target     */
#define MAXCHANCE       98         /* best chance of success, in percent   */
#define DIFF_NOFAIL    200         /* spell.diff at which a cast never fails */
#define MR_NEUTRAL      50         /* magic resistance that changes nothing */
#define MRCUT_MAX       50         /* most damage resistance takes off (%) */
#define MRCUT_ANTIMAG   75         /* the same with Anti Magic (%)         */

/*
The caster's chance of success in percent: his spellcasting skill plus the
spell's difficulty, held to MAXCHANCE.  The cast succeeds when a roll
of 0 to 99 stays below it.
*/
#define CAST_CHANCE(plr,spl) \
     ((plr)->spellcast+(spl)->diff > MAXCHANCE ? MAXCHANCE \
      : (plr)->spellcast+(spl)->diff)

/*
Search flags that get_spell_match_type() hands to the target search of
LJNFIND (the same bits as its SRCH_ names).
*/
#define SRCH_MONSTERS 0x0001       /* active monsters in the room          */
#define SRCH_USERS    0x0002       /* players in the room                  */
#define SRCH_INVENTORY 0x0004      /* what the player carries              */
#define SRCH_FLOOR    0x0010       /* items in the room                    */
#define SRCH_SPELLS   0x0020       /* spells in the spell book             */
#define SRCH_NOTSELF  0x0080       /* players: leave out the caster        */
#define SRCH_CHARMLAST 0x0800      /* monsters: charmed ones last          */
#define SRCH_HIGHBITS 0xF000       /* never tested by the search (inferred) */

/* STATIC functions, in code order */
STATIC int bash_room_exits(int usernum,struct room *rm,int chance);
STATIC char use_spell_component(struct player *plr,int usernum,
                                struct spell *spl,unsigned itemnum);
STATIC int scale_spell_amount(int amount,struct player *plr);

/*
The file's own variables.  They live in the module's data segment 46 (the
first 0x12C bytes; the string literals follow from 012C on) and no other
file uses them.  The compiler lays a data segment out as the initialised
variables in declaration order, then the uninitialised ones, then the
string literals, so the order of the declarations below is fixed.  All
the variables up to the pointer table that silly_spell() declares (see
below) are written with an initialiser, although every byte is zero,
because an uninitialised variable would be placed after that table.
*/

/*
Destination of a teleport spell.  cast_no_target() and
cast_user_target() clear both at the start of every cast (13:22B1,
13:6C6B), store the values of the spell's "Teleport Room"
(ABL_TELEPORTROOM, 140) and "Teleport Map" (ABL_TELEPORTMAP, 141)
abilities into them while they walk the spell's abilities (13:3101 and
13:310F, 13:7CA5 and 13:7CB2; int values widened with cdq), and, if both
are non-zero and is_addon_activated(teleportmap) agrees, move the target
there with set_user_location(usernum,teleportroom,teleportmap,0)
(13:641A, 13:8E02).  No comparison shows whether they are signed; they
are passed as set_user_location()'s long room and map parameters.
*/
static long teleportroom=0L;       /* ds46:0000 teleport room, 0 = none    */
static long teleportmap=0L;        /* ds46:0004 teleport map, 0 = none     */

/*
"Already told" flags for display_spell_success().  In both of its message
forms (with and without SPF_ALTMSG) the caster's line and the room's line
are shown only while their flag is clear, and showing them sets the flag
(13:0252, 13:0583 for the caster; 13:049F, 13:07F1 for the room), so an
area spell that lands on several targets tells the caster and the room
only once.  The "you attempt to cast ..., but fail" messages of
add_cast_spell_to_user() and add_cast_spell_to_monster() also look at
toldcaster.  clear_spell_told_flags() (13:0000) clears both at the start
of a cast: each of the four casting engines calls it (cast_no_target() at
13:21B1, cast_user_target() at 13:6BB3 and 13:71E8, cast_monster_target()
at 13:9451 and 13:9B7A, cast_item_target() at 13:B377).
*/
static char toldcaster=0;          /* ds46:0008 caster's line already shown*/
static char toldroom=0;            /* ds46:0009 room's line already shown  */

/*
Message formats for display_spell_success() (13:011D-0188).  When the
spell has a WCCMSG message record (spell +0x0E7), its three texts (to the
caster, to the target, to the room; mudmsg +0x004/+0x056/+0x0A8, 82 bytes
each) are copied in with strcpy(); otherwise the defaults "You cast %s on
%s.", "%s cast %s on you." and "%s cast %s on %s." are copied in.  The
first two buffers are 81 bytes and the third is 82: the offsets 000A,
005B and 00AC are 0x51 apart and the pointer table follows at 00FE, so
one byte remains at 00FD that no code addresses.  Whether the original
declared roommsg[82] or three 81-byte buffers plus an unused byte cannot
be told from the bytes (both are identical); roommsg[82] is used here.
display_spell_success() also tests each buffer's address against NULL
before reading it (13:0233 "mov ax,ds; mov dx,0xa; or dx,ax"), which the
code below reproduces.
*/
#ifdef GCWINNT
static char castermsg[81];         /* ds46:000A format of caster's line    */
static char targetmsg[81];         /* ds46:005B format of target's line    */
static char roommsg[81];           /* ds46:00AC format of room's line      */
#else
static char castermsg[81]="";      /* ds46:000A format of caster's line    */
static char targetmsg[81]="";      /* ds46:005B format of target's line    */
static char roommsg[82]="";        /* ds46:00AC format of room's line      */
#endif

/*
(ds46:00FE-010D is targkinds[4], the table of target kind names that
silly_spell() declares as a function static.  It sits here in the data
layout, between the initialised variables above and the uninitialised
one below; it is written inside that function so that its four strings
take their place among the string literals.)
*/

/*
Name of the monster a spell was aimed at, kept by cast_monster_target()
when another monster in the room steps in to take the spell instead
(13:9D08 copies actmon +0x08E, the name, here; 13:9E05 prints "%s moves
to protect %s\r" with the protector's name and this one).  Only
cast_monster_target() uses it, so it may have been a static local of that
function; as the only uninitialised variable of the file it sits at
010E either way.
*/
static char protectedname[30];     /* ds46:010E monster being protected    */

/*
Clears the "already told" flags of display_spell_success(), so that the
caster and the room are told again about the next spell.  All four
casting engines call it at the start of a cast (near calls at 13:21B1,
13:6BB3, 13:71E8, 13:9451, 13:9B7A and 13:B377), so an area spell that
lands on several targets tells the caster and the room only once.
*/
void EXPORT
clear_spell_told_flags(void)       /* forget that we already told anyone   */
{
     toldcaster=0;
     toldroom=0;
}

/*
Does something the player wears protect him from this spell?  Every item
record carries a list of up to ten spells that it negates while it is
worn (item.negates[]).  This walks all twenty worn-item slots, loads each
item and looks for the spell number in its list.  Returns 1 if a worn
item negates the spell, 0 if not.  A missing player record also counts
as "resists" (returns 1), so the spell does nothing to him.  Callers:
count_valid_targets() and the casting engines below, the monster spell
code (LJNMONST) and room spells (LJNROOMC).
*/
char
#ifdef GCWINNT
user_item_resists_spell(           /* does worn equipment negate a spell?  */
struct player *plr,                /*   the player the spell is aimed at   */
USHORT spellnum)                 /*   spell number to look for           */
#else
user_item_resists_spell(           /* does worn equipment negate a spell?  */
struct player *plr,                /*   the player the spell is aimed at   */
unsigned spellnum)                 /*   spell number to look for           */
#endif
{
     struct item *itm;
     int i;
     int j;

     /* no player record: treat the spell as resisted */
     if (plr == NULL) {
          return(1);
     }
     /* look at every worn item... */
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] != 0L) {
               itm=get_item_data(plr->worn[i]);
               if (itm != NULL) {
                    /* ...and at each spell that item negates */
                    for (j=0 ; j < 10 ; j++) {              /* negates[10] */
#ifdef GCWINNT
                         if (itm->negates[j] == (USHORT)spellnum) {
#else
                         if (itm->negates[j] == spellnum) {
#endif
                              return(1);
                         }
                    }
               }
          }
     }
     return(0);
}

/*
Shows the messages of a spell that has just taken hold: one line to the
caster, one to the target and one to everyone else in the room.  Called
by add_cast_spell_to_user() and add_cast_spell_to_monster() below and by
the casting engines cast_no_target() and cast_user_target().

The message texts come from the spell's WCCMSG record (spell.msgnum)
when it has one, otherwise from the built-in defaults ("You cast %s on
%s." and so on); they are copied into castermsg, targetmsg and roommsg.
Two optional extra records can be named by the spell's abilities: the
"Starting Message" (ABL_STARTMSG) opens each of the three lines, and the
"Descriptive Message" (ABL_DESCMSG) adds a line for the target.  For area
spells (the "Divided ..." and "Full ..." targets) the target name is left
out ("" instead of targetname).

Spells with the SPF_ALTMSG flag (alternate messages) pass their texts
to prf() with fewer arguments: the caster's line gets the target name and the
amount, the target's line only the amount, the room's line the target
name and a word for the amount (get_damage_descriptor()).  Other spells
get the full "who cast what on whom" arguments.  In both forms the
caster's and the room's lines are shown only once (toldcaster,
toldroom).  The room's line goes to everyone in the caster's room except
the caster and the target, with their prompts, in the colour for the
spell's type (clrtbl rows COL_SPELLGEN for "General" spells, COL_SPELLOTH
for the others, in each listener's own palette).

Nothing is shown without a caster record or a spell.  The tests of
castermsg, targetmsg and roommsg against NULL are always true (they are
arrays); the original makes them, so they are kept.
*/
void EXPORT
display_spell_success(             /* show "you cast ..." to all involved  */
int casternum,                     /*   caster's channel, <0 = no player   */
int targetnum,                     /*   target's channel, <0 = no player   */
struct spell *spell,               /*   the spell that took hold           */
struct player *caster,             /*   caster's record                    */
char *targetname,                  /*   name of the target                 */
int amount)                        /*   value rolled for the spell         */
{
     struct mudmsg *descmsg;       /* cast texts, then descriptive text    */
     struct mudmsg *startmsg;      /* the "Starting Message" record        */
     long msgnum;                  /* WCCMSG record number from an ability */
     struct player *tplr;          /* the target's record                  */
     char color;                   /* clrtbl row for the room's line       */
     char areaspell;               /* 1 = area spell, name no target       */
     char buf[80];                 /* message format with a CR added       */

     descmsg=NULL;
     startmsg=NULL;
     if (caster == NULL) {
          return;
     }
     if (spell == NULL) {
          return;
     }
     /*
     the spell's own message texts, if it has a WCCMSG record (the
     pointer is borrowed for this and cleared again)
     */
     if (spell->msgnum != 0L) {
          descmsg=get_message_data(spell->msgnum);
     }
     if (descmsg != NULL) {
          strcpy(castermsg,descmsg->msgs[0]);
          strcpy(targetmsg,descmsg->msgs[1]);
          strcpy(roommsg,descmsg->msgs[2]);
          descmsg=NULL;            /* now free for the descriptive text    */
     }
     else {
          /* no record: the built-in texts */
          strcpy(castermsg,"You cast %s on %s.");
          strcpy(targetmsg,"%s cast %s on you.");
          strcpy(roommsg,"%s cast %s on %s.");
     }
     /* area spells have no single target to name */
     switch (spell->target) {
     default:
          areaspell=0;
          break;
     case TGT_DIVAREA:
     case TGT_DIVATTACK:
     case TGT_DIVPARTY:
     case TGT_FULLAREA:
     case TGT_FULLATTACK:
     case TGT_FULLPARTY:
          areaspell=1;
          break;
     }
     /*
     the optional "Descriptive Message" record: its third text is
     an extra line for the target
     */
     msgnum=get_spell_ability_value(ABL_DESCMSG,0,spell);
     if (msgnum != 0L) {
          descmsg=get_message_data(msgnum);
     }
     /*
     the optional "Starting Message" record: its three texts open
     the caster's, the target's and the room's lines
     */
     msgnum=get_spell_ability_value(ABL_STARTMSG,0,spell);
     if (msgnum != 0L) {
          startmsg=get_message_data(msgnum);
     }
     if (spell->flags&SPF_ALTMSG) {
          /*
          Alternate messages: the texts take the target name and the
          amount instead of "who cast what on whom".  toldcaster and
          toldroom are cleared by clear_spell_told_flags() at the start
          of each cast, so the caster's and the room's lines appear once
          per cast even when the spell lands on several targets.
          */
          if (toldcaster == 0 && castermsg != NULL && castermsg[0] != '\0'
           && casternum >= 0) {
               toldcaster=1;
               /*
               the caster's line, on a cleared line, in the colour
               for the spell type
               */
               prf(ANSI_CLRLINE);
               if (spell->type == SPT_GENERAL) {
                    prf(clrtbl[COL_SPELLGEN][caster->palette]);
               }
               else {
                    prf(clrtbl[COL_SPELLOTH][caster->palette]);
               }
               /* the starting text first, on its own line */
               if (startmsg != NULL && startmsg->msgs[0][0] != '\0') {
                    prf(startmsg->msgs[0],areaspell ? "" : targetname);
                    prf("\r");
               }
               /* then the caster's text: target name and amount */
               sprintf(buf,"%s\r",castermsg);
               prf(buf,areaspell ? "" : targetname,amount);
               /* send it, with his prompt */
               prf_prompt(casternum);
               tell_user(casternum);
          }
          /*
          the target's line, if the target is a player (a monster
          target comes with targetnum -1)
          */
          if (targetnum >= 0) {
               tplr=get_player(targetnum);
               if (tplr != NULL) {
                    prf(ANSI_CLRLINE);
                    if (spell->type == SPT_GENERAL) {
                         prf(clrtbl[COL_SPELLGEN][tplr->palette]);
                    }
                    else {
                         prf(clrtbl[COL_SPELLOTH][tplr->palette]);
                    }
                    /* a caster who targets himself had his line already */
                    if (targetnum != casternum) {
                         /*
                         starting text, then the target's text with
                         the amount
                         */
                         if (startmsg != NULL
                          && startmsg->msgs[1][0] != '\0') {
                              prf(startmsg->msgs[1],caster->firstname);
                              prf("\r");
                         }
                         if (targetmsg != NULL && targetmsg[0] != '\0') {
                              sprintf(buf,"%s\r",targetmsg);
                              prf(buf,amount);
                         }
                    }
                    /* the descriptive line, if any */
                    if (descmsg != NULL && descmsg->msgs[2][0] != '\0') {
                         prf("%s\r",descmsg->msgs[2]);
                    }
                    /*
                    send it; the caster's prompt was sent with his
                    own line
                    */
                    if (targetnum != casternum) {
                         prf_prompt(targetnum);
                    }
                    tell_user(targetnum);
               }
          }
          /* the room's line, once */
          if (toldroom == 0 && roommsg != NULL && roommsg[0] != '\0') {
               toldroom=1;
               prf(ANSI_CLRLINE);
               /* tell_room() adds each listener's colour for this row */
               if (spell->type == SPT_GENERAL) {
                    color=COL_SPELLGEN;
               }
               else {
                    color=COL_SPELLOTH;
               }
               if (startmsg != NULL && startmsg->msgs[2][0] != '\0') {
                    prf(startmsg->msgs[2],caster->firstname,
                        areaspell ? "" : targetname);
                    prf("\r");
               }
               /* the room's text: target name and a word for the amount */
               sprintf(buf,"%s\r",roommsg);
               prf(buf,areaspell ? "" : targetname,
                   get_damage_descriptor(amount));
               /*
               to everyone in the caster's room but caster and target,
               blind ones too, each followed by his prompt
               */
               tell_room(caster->map,caster->room,casternum,targetnum,
                         TRN_ALWAYS,TRB_ALL,TELL_PROMPT,color);
          }
     }
     else {
          /* normal messages: "who cast what on whom" */
          if (toldcaster == 0 && castermsg != NULL && castermsg[0] != '\0'
           && casternum >= 0) {
               toldcaster=1;
               /*
               the caster's line, on a cleared line, in the colour
               for the spell type
               */
               prf(ANSI_CLRLINE);
               if (spell->type == SPT_GENERAL) {
                    prf(clrtbl[COL_SPELLGEN][caster->palette]);
               }
               else {
                    prf(clrtbl[COL_SPELLOTH][caster->palette]);
               }
               /* the starting text first, on its own line */
               if (startmsg != NULL && startmsg->msgs[0][0] != '\0') {
                    prf(startmsg->msgs[0],areaspell ? "" : targetname);
                    prf("\r");
               }
               /* then "You cast <spell> on <target>." */
               sprintf(buf,"%s\r",castermsg);
               prf(buf,spell->name,areaspell ? "" : targetname,amount);
               /* send it, with his prompt */
               prf_prompt(casternum);
               tell_user(casternum);
          }
          /* the target's line, if the target is a player */
          if (targetnum >= 0) {
               tplr=get_player(targetnum);
               if (tplr != NULL) {
                    prf(ANSI_CLRLINE);
                    if (spell->type == SPT_GENERAL) {
                         prf(clrtbl[COL_SPELLGEN][tplr->palette]);
                    }
                    else {
                         prf(clrtbl[COL_SPELLOTH][tplr->palette]);
                    }
                    /* a caster who targets himself had his line already */
                    if (targetnum != casternum) {
                         /*
                         starting text, then "<caster> cast <spell>
                         on you."
                         */
                         if (startmsg != NULL
                          && startmsg->msgs[1][0] != '\0') {
                              prf(startmsg->msgs[1],caster->firstname);
                              prf("\r");
                         }
                         if (targetmsg != NULL && targetmsg[0] != '\0') {
                              sprintf(buf,"%s\r",targetmsg);
                              prf(buf,caster->firstname,spell->name,amount);
                         }
                    }
                    /* the descriptive line, if any */
                    if (descmsg != NULL && descmsg->msgs[2][0] != '\0') {
                         prf("%s\r",descmsg->msgs[2]);
                    }
                    /* send it, with his prompt unless he is the caster */
                    if (targetnum != casternum) {
                         prf_prompt(targetnum);
                    }
                    tell_user(targetnum);
               }
          }
          /* the room's line, once */
          if (toldroom == 0 && roommsg != NULL && roommsg[0] != '\0') {
               toldroom=1;
               prf(ANSI_CLRLINE);
               /* tell_room() adds each listener's colour for this row */
               if (spell->type == SPT_GENERAL) {
                    color=COL_SPELLGEN;
               }
               else {
                    color=COL_SPELLOTH;
               }
               if (startmsg != NULL && startmsg->msgs[2][0] != '\0') {
                    prf(startmsg->msgs[2],caster->firstname,
                        areaspell ? "" : targetname);
                    prf("\r");
               }
               /*
               "<caster> cast <spell> on <target>.", plus a word for
               the amount that a custom text may use
               */
               sprintf(buf,"%s\r",roommsg);
               prf(buf,caster->firstname,spell->name,
                   areaspell ? "" : targetname,get_damage_descriptor(amount));
               /*
               to everyone in the caster's room but caster and target,
               blind ones too, each followed by his prompt
               */
               tell_room(caster->map,caster->room,casternum,targetnum,
                         TRN_ALWAYS,TRB_ALL,TELL_PROMPT,color);
          }
     }
}

/*
Puts a lasting spell into one of a player's ten active-spell slots.
The duration is first adjusted for the caster: it grows by durinc for
every durlvls levels (the caster's level counts only up to the spell's
level cap), is re-rolled between itself and durlvl * level (both ends
included) when it is shorter than durlvl * level, and is then scaled by
the caster's "Alter spell duration" ability (a percentage added to 100).

If the spell is already active on the player, it is renewed (new value
and duration) when renew is set; otherwise the caster is told "You
attempt to cast ..., but fail." and -2 is returned.  A new spell goes
into the first free slot.  In both cases display_spell_success() shows
the messages, unless the target is hidden, and the slot number is
returned.  -1 means failure: no player record, no spell, or no free slot
(the caster is told it failed).  Called by add_duration_spell_to_room()
below and by apply_room_spell_effect() (LJNROOMC).

The "fail" messages are skipped while toldcaster is set, that is, when
the caster has already been told about this cast (an area spell that
reached an earlier target).  The duration arithmetic is done in long and
the results are stored back into the int duration (the compiler warns
about it; the original does the same).
*/
int EXPORT
add_cast_spell_to_user(            /* make a spell take hold on a player   */
int usernum,                       /*   target's channel                   */
unsigned spellnum,                 /*   spell number                       */
int duration,                      /*   base duration, rounds              */
int power,                         /*   value rolled for the spell         */
struct spell *spell,               /*   the spell record                   */
int casternum,                     /*   caster's channel, <0 = none        */
struct player *caster,             /*   caster's record, NULL = none       */
char renew)                        /*   1 = renew a spell already active   */
{
     int i;
     struct player *plr;
     long bonus;
     long maxdur;
     int lvl;

     plr=get_player(usernum);
     if (plr != NULL && spell != NULL) {
          /* adjust the duration for the caster's level and abilities */
          if (caster != NULL) {
               /* the caster's level, at most the spell's level cap */
               if (spell->levelcap > 0 && caster->level > spell->levelcap) {
                    lvl=spell->levelcap;
               }
               else {
                    lvl=caster->level;
               }
               /* durinc more rounds for every durlvls levels */
               if (spell->durlvls != 0) {
                    duration+=spell->durinc*(lvl/spell->durlvls);
               }
               /*
               shorter than durlvl rounds per level: roll a new value
               from the old one up to durlvl*level (genrdn's upper
               limit is exclusive, hence the +1)
               */
               maxdur=spell->durlvl*lvl;
               if (duration < maxdur) {
                    duration=genrdn(duration,maxdur+1);
               }
               /* "Alter spell duration" adds a percentage */
               bonus=get_user_ability_value(ABL_SPELLDURATION,-1,caster,0,
                                            NULL);
               duration=duration*(bonus+100L)/100L;
          }
          /* already active on the player? */
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] == spellnum) {
                    if (renew) {
                         /* renew it with the new value and duration */
                         plr->spellvals[i]=power;
                         plr->spellrnds[i]=duration;
                         if (plr->hidden == 0) {
                              display_spell_success(casternum,usernum,spell,
                                                    caster,plr->firstname,
                                                    power);
                         }
                         return(i);
                    }
                    /* not renewable: the cast fails */
                    if (toldcaster == 0 && casternum >= 0) {
                         prf(ANSI_CLRLINE ANSI_CYAN);
                         prf("You attempt to cast %s, but fail.\r",
                             spell->name);
                         prf_prompt(casternum);
                         tell_user(casternum);
                    }
                    return(-2);
               }
          }
          /* put it into the first free slot */
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] == 0) {
                    plr->spells[i]=spellnum;
                    plr->spellrnds[i]=duration;
                    plr->spellvals[i]=power;
                    if (plr->hidden == 0) {
                         display_spell_success(casternum,usernum,spell,
                                               caster,plr->firstname,power);
                    }
                    return(i);
               }
          }
     }
     /* no record, no spell or no free slot: tell the caster */
     if (toldcaster == 0 && casternum >= 0) {
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("You attempt to cast %s, but fail.\r",
              spell != NULL ? spell->name : "");
          prf_prompt(casternum);
          tell_user(casternum);
     }
     return(-1);
}

/*
Puts a lasting spell into one of an active monster's five spell slots.
The duration is adjusted for the caster exactly as in
add_cast_spell_to_user().  A spell already active on the monster is
always renewed; otherwise it goes into the first free slot.  The monster
is marked modified, display_spell_success() shows the messages (there is
no target player, so targetnum is -1) and the slot number is returned.
-1 means failure: no monster, no spell, or no free slot (then the caster
is told it failed).  Called by add_duration_spell_to_room() below and by
room_cast_on_monster() (LJNROOMC).
*/
int EXPORT
add_cast_spell_to_monster(         /* make a spell take hold on a monster  */
unsigned long monnum,              /*   active monster number              */
unsigned spellnum,                 /*   spell number                       */
int duration,                      /*   base duration, rounds              */
int power,                         /*   value rolled for the spell         */
struct spell *spell,               /*   the spell record                   */
int casternum,                     /*   caster's channel                   */
struct player *caster)             /*   caster's record, NULL = none       */
{
     int i;
     struct actmon *mon;
     long bonus;
     long maxdur;
     int lvl;
#ifndef GCWINNT

#endif
     /* no monster or no spell: fail quietly */
     mon=get_monster_data(monnum);
#ifdef GCWINNT
     if (mon != NULL && spell != NULL) {
               if (caster != NULL) {
               /* the caster's level, at most the spell's level cap */
               if (spell->levelcap > 0 && caster->level > spell->levelcap) {
                    lvl=spell->levelcap;
               }
               else {
                    lvl=caster->level;
               }
               /* durinc more rounds for every durlvls levels */
               if (spell->durlvls != 0) {
                    duration+=spell->durinc*(lvl/spell->durlvls);
               }
               /*
               shorter than durlvl rounds per level: roll a new value
               from the old one up to durlvl*level (genrdn's upper
               limit is exclusive, hence the +1)
               */
               maxdur=spell->durlvl*lvl;
               if (duration < maxdur) {
                    duration=genrdn(duration,maxdur+1);
               }
               /* "Alter spell duration" adds a percentage */
               bonus=get_user_ability_value(ABL_SPELLDURATION,-1,caster,0,NULL);
               duration=duration*(bonus+100L)/100L;
#else
     if (mon == NULL) {
          return(-1);
     }
     if (spell == NULL) {
          return(-1);
     }
     /* adjust the duration for the caster's level and abilities */
     if (caster != NULL) {
          /* the caster's level, at most the spell's level cap */
          if (spell->levelcap > 0 && caster->level > spell->levelcap) {
               lvl=spell->levelcap;
#endif
          }
#ifdef GCWINNT
          /*
          already active: renew it, mark the record for saving and tell
          everyone (no target player, so targetnum is -1)
          */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (mon->spells[i] == spellnum) {
                    mon->spelldurs[i]=duration;
                    mon->spellvals[i]=power;
                    mon->dirty=1;
                    display_spell_success(casternum,-1,spell,caster,mon->name,
                                          power);
                    return(i);
               }
#else
          else {
               lvl=caster->level;
#endif
          }
#ifdef GCWINNT
          /* otherwise the first free slot, the same way */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (mon->spells[i] == 0) {
                    mon->spells[i]=spellnum;
                    mon->spelldurs[i]=duration;
                    mon->spellvals[i]=power;
                    mon->dirty=1;
                    display_spell_success(casternum,-1,spell,caster,mon->name,
                                          power);
                    return(i);
               }
#else
          /* durinc more rounds for every durlvls levels */
          if (spell->durlvls != 0) {
               duration+=spell->durinc*(lvl/spell->durlvls);
#endif
          }
#ifdef GCWINNT
          /*
          no free slot: tell the caster (unlike add_cast_spell_to_user(),
          without checking that casternum is a player)
          */
          if (toldcaster == 0) {
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("You attempt to cast %s, but fail.\r",spell->name);
               prf_prompt(casternum);
               tell_user(casternum);
#else
          /*
          shorter than durlvl rounds per level: roll a new value
          from the old one up to durlvl*level (genrdn's upper
          limit is exclusive, hence the +1)
          */
          maxdur=spell->durlvl*lvl;
          if (duration < maxdur) {
               duration=genrdn(duration,maxdur+1);
#endif
          }
#ifndef GCWINNT
          /* "Alter spell duration" adds a percentage */
          bonus=get_user_ability_value(ABL_SPELLDURATION,-1,caster,0,NULL);
          duration=duration*(bonus+100L)/100L;
     }
     /*
     already active: renew it, mark the record for saving and tell
     everyone (no target player, so targetnum is -1)
     */
     for (i=0 ; i < NMONSPELLS ; i++) {
          if (mon->spells[i] == spellnum) {
               mon->spelldurs[i]=duration;
               mon->spellvals[i]=power;
               mon->dirty=1;
               display_spell_success(casternum,-1,spell,caster,mon->name,
                                     power);
               return(i);
          }
     }
     /* otherwise the first free slot, the same way */
     for (i=0 ; i < NMONSPELLS ; i++) {
          if (mon->spells[i] == 0) {
               mon->spells[i]=spellnum;
               mon->spelldurs[i]=duration;
               mon->spellvals[i]=power;
               mon->dirty=1;
               display_spell_success(casternum,-1,spell,caster,mon->name,
                                     power);
               return(i);
          }
     }
     /*
     no free slot: tell the caster (unlike add_cast_spell_to_user(),
     without checking that casternum is a player)
     */
     if (toldcaster == 0) {
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("You attempt to cast %s, but fail.\r",spell->name);
          prf_prompt(casternum);
          tell_user(casternum);
#endif
     }
     return(-1);
}

/*
May the caster aim this spell at that player?  Used by
count_valid_targets(), add_duration_spell_to_room(),
add_evil_warnings_to_room(), update_room_users_stats() and the casting
engine cast_no_target(), all in this file.

First it works out whether the cast would be an evil act: *evil is set
to 1 when the target has fewer than 40 evil points and
should_give_evil() says that attacking him earns evil, otherwise to 0.
Both players must be in the same room.  Spells other than "General"
ones, and "General" spells with the "Evil in Combat" ability, are then
subject to the player-killing rules: allowed when pvp_level_range_ok()
agrees, when a self-only spell is cast on oneself, in a colliseum room
while arena combat is safe (arenasafe), or when the caster is in sysop
debug mode; refused otherwise.  Finally the spell's target kind decides:
single and self spells count only the caster himself, "Divided Area
Not You" spells anyone but the caster, attack-area spells anyone outside
the caster's group, party spells only the caster and his group, every
other kind anyone.  Returns 1 if the player is a valid target, 0 if not
(also when an argument is missing).  The evil limit EVIL_OUTLAW (40
points) is the Outlaw level of LJNEVIL.

The group test looks at both directions: the caster's leader, a player
whose leader is the caster, and the members listed in the caster's own
group[] (filled in for a group leader).

Code shape: the "Evil in Combat" search jumps into the default case
with a goto, and the second switch lists the target kinds that need no
test before its default; both forms are what reproduces the original
code exactly.
*/
char EXPORT
is_valid_target(                   /* may this spell hit that player?      */
struct spell *spell,               /*   the spell being cast               */
struct player *caster,             /*   caster's record                    */
struct player *target,             /*   candidate target's record          */
int casternum,                     /*   caster's channel                   */
int targetnum,                     /*   candidate target's channel         */
char *evil)                        /*   out: 1 if hitting him is evil      */
{
     struct room *rm;
     int i;
#ifndef GCWINNT

#endif
     /* all records are needed */
     if (spell == NULL || caster == NULL || target == NULL || evil == NULL) {
          return(0);
     }
     /*
     would hitting this player be an evil act?  Only players with
     fewer than EVIL_OUTLAW (40) evil points (not yet outlaws) count
     */
#ifdef GCWINNT
     if (target->evil < EVIL_OUTLAW) {
          if (should_give_evil(casternum,targetnum)) {
               *evil=1;
          }
          else {
               *evil=0;
          }
#else
     if (target->evil < EVIL_OUTLAW && should_give_evil(casternum,targetnum)) {
          *evil=1;
#endif
     }
     else {
          *evil=0;
     }
     /* only players in the caster's room */
#ifdef GCWINNT
     if (target->room == caster->room && target->map == caster->map) {
          /*
          the player-killing rules, which "General" spells skip unless
          they carry the "Evil in Combat" ability
          */
          switch (spell->type) {
          case SPT_GENERAL:
               /* a helpful spell: no rules unless it is marked evil */
               for (i=0 ; i < NRECABILS ; i++) {
                    if (spell->abilities[i] == ABL_EVILINCOMBAT) {
                         goto pvprules;
                    }
               }
               break;
          default:
pvprules:
               /* within the allowed level range for player killing? */
               if (pvp_level_range_ok(caster,target,casternum,targetnum)) {
                    break;
               }
               /* a self spell cast on oneself is always fine */
               switch (spell->target) {
               case TGT_SINGLE:
               case TGT_SELF:
               case TGT_SELFORSINGLE:
                    if (targetnum == casternum) {
                         return(1);
                    }
               }
               /* anything goes in a colliseum while arena combat is safe */
               rm=get_room_data(caster->room,caster->map);
               if (rm != NULL && rm->type == ROOM_COLLISEUM && arenasafe) {
                    break;
               }
               /* otherwise only a sysop in debug mode may */
               if (uflags[casternum].debug == 0) {
                    return(0);
#else
     if (target->room != caster->room || target->map != caster->map) {
          return(0);
     }
     /*
     the player-killing rules, which "General" spells skip unless
     they carry the "Evil in Combat" ability
     */
     switch (spell->type) {
     case SPT_GENERAL:
          /* a helpful spell: no rules unless it is marked evil */
          for (i=0 ; i < NRECABILS ; i++) {
               if (spell->abilities[i] == ABL_EVILINCOMBAT) {
                    goto pvprules;
#endif
               }
          }
#ifdef GCWINNT
          /* now the kind of target the spell is meant for */
#else
          break;
     default:
pvprules:
          /* within the allowed level range for player killing? */
          if (pvp_level_range_ok(caster,target,casternum,targetnum)) {
               break;
          }
          /* a self spell cast on oneself is always fine */
#endif
          switch (spell->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
#ifdef GCWINNT
               /* a single or self spell counts only the caster */
#endif
               if (targetnum == casternum) {
                    return(1);
               }
#ifndef GCWINNT
          }
          /* anything goes in a colliseum while arena combat is safe */
          rm=get_room_data(caster->room,caster->map);
          if (rm != NULL && rm->type == ROOM_COLLISEUM && arenasafe) {
#endif
               break;
#ifdef GCWINNT
          case TGT_MONSTER:
          case TGT_ANY:
          case TGT_ITEM:
          case TGT_MONORSINGLE:
          default:
               /* these kinds take any player */
#else
          }
          /* otherwise only a sysop in debug mode may */
          if (uflags[casternum].debug == 0) {
               return(0);
          }
     }
     /* now the kind of target the spell is meant for */
     switch (spell->target) {
     case TGT_SINGLE:
     case TGT_SELF:
     case TGT_SELFORSINGLE:
          /* a single or self spell counts only the caster */
          if (targetnum == casternum) {
#endif
               return(1);
#ifdef GCWINNT
          case TGT_DIVATTACK:
               /* attack area: not the caster, his leader or his group */
               if (targetnum == casternum) {
                    break;
#else
          }
          return(0);
     case TGT_MONSTER:
     case TGT_DIVAREAINCL:
     case TGT_ANY:
     case TGT_ITEM:
     case TGT_MONORSINGLE:
     case TGT_FULLAREA:
     default:
          /* these kinds take any player */
          return(1);
     case TGT_DIVATTACK:
          /* attack area: not the caster, his leader or his group */
          if (targetnum == casternum) {
               return(0);
          }
          if (caster->leader == targetnum) {
               return(0);
          }
          if (target->leader == casternum) {
               return(0);
          }
          /* nor a member of his group */
          for (i=0 ; i < NGROUP ; i++) {
               if (caster->group[i] == targetnum) {
                    return(0);
#endif
               }
#ifdef GCWINNT
               if (caster->leader == targetnum || target->leader == casternum) {
                                   return(0);
                              }
                              for (i=0 ; i < NGROUP ; i++) {
                                   if (caster->group[i] == targetnum) {
                                        return(0);
                                   }
                              }
                              return(1);
                         case TGT_DIVAREA:
               /* everyone but the caster */
               if (targetnum != casternum) {
                                   return(1);
                              }
                              break;
                         case TGT_DIVAREAINCL:
                              return(1);
          case TGT_DIVPARTY:
               /* party: the caster, his leader and his group */
               if (targetnum == casternum) {
#else
          }
          return(1);
     case TGT_DIVAREA:
          /* everyone but the caster */
          if (targetnum != casternum) {
               return(1);
          }
          return(0);
     case TGT_DIVPARTY:
          /* party: the caster, his leader and his group */
          if (targetnum == casternum) {
               return(1);
          }
          if (caster->leader == targetnum) {
               return(1);
          }
          if (target->leader == casternum) {
               return(1);
          }
          /* or a member of his group */
          for (i=0 ; i < NGROUP ; i++) {
               if (caster->group[i] == targetnum) {
#endif
                    return(1);
               }
#ifdef GCWINNT
               if (caster->leader == targetnum || target->leader == casternum) {
                    return(1);
#else
          }
          return(0);
     case TGT_FULLATTACK:
          /* full attack area: the same rules as the divided one */
          if (targetnum == casternum) {
               return(0);
          }
          if (caster->leader == targetnum || target->leader == casternum) {
               return(0);
          }
          for (i=0 ; i < NGROUP ; i++) {
               if (caster->group[i] == targetnum) {
                    return(0);
#endif
               }
#ifdef GCWINNT
               /* or a member of his group */
               for (i=0 ; i < NGROUP ; i++) {
                    if (caster->group[i] == targetnum) {
                         return(1);
                    }
               }
               break;
          case TGT_FULLAREA:
#else
          }
          return(1);
     case TGT_FULLPARTY:
          /* full party area: the same rules as the divided one */
          if (targetnum == casternum) {
#endif
               return(1);
#ifdef GCWINNT
          case TGT_FULLATTACK:
               /* full attack area: the same rules as the divided one */
               if (targetnum == casternum) {
                    break;
               }
               if (caster->leader == targetnum || target->leader == casternum) {
                                   return(0);
                              }
               for (i=0 ; i < NGROUP ; i++) {
                    if (caster->group[i] == targetnum) {
                         return(0);
                    }
               }
#else
          }
          if (caster->leader == targetnum || target->leader == casternum) {
#endif
               return(1);
#ifdef GCWINNT
          case TGT_FULLPARTY:
               /* full party area: the same rules as the divided one */
               if (targetnum == casternum) {
#else
          }
          for (i=0 ; i < NGROUP ; i++) {
               if (caster->group[i] == targetnum) {
#endif
                    return(1);
#ifdef GCWINNT
               }
               if (caster->leader == targetnum || target->leader == casternum) {
                    return(1);
               }
               for (i=0 ; i < NGROUP ; i++) {
                    if (caster->group[i] == targetnum) {
                         return(1);
                    }
#endif
               }
          }
     }
     /* only a party spell gets here: not one of the caster's party */
     return(0);
}

/*
May the caster aim this spell at that active monster?  The monster
counterpart of is_valid_target(), used by count_valid_targets(),
add_duration_spell_to_room(), add_evil_warnings_to_room() and
cast_no_target() in this file.

*evil is set to 1 when the monster is good or lawful good and is not
following the caster (hitting it would be an evil act), otherwise to 0.
The spell must be able to affect the monster at all
(spell_can_hit_monster()).  Then the spell's target kind decides: single,
self and item spells never count a monster here; attack-area spells
spare a monster that follows the caster when it is charmed or friendly
but always count one that follows him otherwise (the guard, angel and
lawful-good tests are then skipped), and spare guards and angels while
the caster has fewer than 40 evil points, and lawful good monsters
always; party spells count only a charmed monster that follows
the caster; every other kind counts any monster.  Returns 1 if the
monster is a valid target, 0 if not (also when a record is missing).
The last parameter is not used.
*/
char EXPORT
#ifdef GCWINNT
is_valid_monster_target(           /* may this spell hit that monster?     */
struct spell *spell,               /*   the spell being cast               */
struct player *caster,             /*   caster's record                    */
unsigned long monnum,              /*   active monster number              */
char *evil,                        /*   out: 1 if hitting it is evil       */
char istarget)                        /*   not used (callers pass 0)          */
#else
is_valid_monster_target(           /* may this spell hit that monster?     */
struct spell *spell,               /*   the spell being cast               */
struct player *caster,             /*   caster's record                    */
unsigned long monnum,              /*   active monster number              */
char *evil,                        /*   out: 1 if hitting it is evil       */
int unused)                        /*   not used (callers pass 0)          */
#endif
{
     struct actmon *mon;
     struct monster *kmon;
#ifndef GCWINNT

#endif
     mon=get_monster_data(monnum);
     if (mon == NULL || spell == NULL || caster == NULL || evil == NULL) {
          return(0);
     }
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          return(0);
     }
     /* hitting a good monster that is not the caster's follower is evil */
     *evil=0;
     if ((mon->alignment == ALIGN_GOOD || mon->alignment == ALIGN_LAWFULGOOD)
      && !sameas(mon->following,caster->firstname)) {
          *evil=1;
     }
     /* can the spell affect this monster at all? */
     if (!spell_can_hit_monster(mon,kmon,spell)) {
          return(0);
     }
     /* now the kind of target the spell is meant for */
     switch (spell->target) {
#ifdef GCWINNT
     case TGT_SINGLE:
     case TGT_SELF:
     case TGT_SELFORSINGLE:
     case TGT_ITEM:
          return(0);
#else
     case TGT_DIVAREA:
#endif
     case TGT_MONSTER:
#ifndef GCWINNT
     case TGT_DIVAREAINCL:
#endif
     case TGT_ANY:
     case TGT_MONORSINGLE:
#ifndef GCWINNT
     case TGT_FULLAREA:
#endif
     default:
#ifndef GCWINNT
          /* any monster will do */
#endif
          return(1);
     case TGT_DIVATTACK:
     case TGT_FULLATTACK:
          /* attack area: spare the caster's charmed or friendly follower */
          if ((mon->flags&AMF_CHARMED) || mon->friendly) {
               if (sameas(mon->following,caster->firstname)) {
                    return(0);
               }
          }
          else if (sameas(mon->following,caster->firstname)) {
               return(1);
          }
          /* guards and angels only for evil casters (EVIL_OUTLAW or more) */
          if (mon->montype == MTYPE_GUARD && caster->evil < EVIL_OUTLAW) {
               return(0);
          }
          if (mon->montype == MTYPE_ANGEL && caster->evil < EVIL_OUTLAW) {
               return(0);
          }
          /* never a lawful good monster */
          if (mon->alignment == ALIGN_LAWFULGOOD) {
               return(0);
          }
#ifdef GCWINNT
          return(1);
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_FULLAREA:
                    return(1);
               case TGT_DIVPARTY:
               case TGT_FULLPARTY:
                    if ((mon->flags&AMF_CHARMED)
                    && sameas(mon->following,caster->firstname)) {
                         return(1);
                    }
                    return(0);
               }
               if (istarget) {
                    if (mon->flags&AMF_TARGETED) {
                         return(1);
                    }
                    return(0);
               }
#else
          break;
     case TGT_DIVPARTY:
     case TGT_FULLPARTY:
          /* party: only a charmed monster that follows the caster */
          if ((mon->flags&AMF_CHARMED)
           && sameas(mon->following,caster->firstname)) {
               break;
          }
          /* any other monster falls through: not a party member */
     case TGT_SINGLE:
     case TGT_SELF:
     case TGT_SELFORSINGLE:
     case TGT_ITEM:
          return(0);
     }
#endif
     return(1);
}

/*
Counts who an area spell would hit, before it is cast.  Goes through
every channel in the game and asks is_valid_target() about each player;
then, for the attack and area kinds that can hit monsters ("Divided Area
Not You", "Divided Area Incl. You", "Divided Attack Area", "Full Area",
"Full Attack Area"), asks is_valid_monster_target() about each monster in
the caster's room.

Players may resist: when one of their worn items negates the spell, or
when the spell can be resisted (SRES_ALWAYS, or SRES_ANTIMAG and the
player has "Anti Magic") and a roll of 1 to 99 comes up at or under half
his magic resistance (that half is held to 98, so a roll of 99 always
beats it), the caster is told "<name> resists your spell!" and he is
not counted.  Every counted player and monster is
marked (ST2_AREATARGET, AMF_TARGETED) so that the cast can find them
again; players who are not valid targets lose the mark.  A spell that is
not "General" also stops counted and resisting players from resting
and sneaking.

*flags returns CVTF_EVIL when hitting some target would be an evil act;
CVTF_ONLYHIDDEN starts set and is cleared when such a target is a
monster or a player who is not hidden (or the caster can see hidden),
i.e. CVTF_ONLYHIDDEN still set means every evil target is a hidden
player *(inferred meaning: the caster cannot know that the act is
evil)*.  Returns the total number
of targets (players plus monsters), or 0 when an argument is missing.
*/
int EXPORT
count_valid_targets(               /* count who an area spell would hit    */
struct spell *spell,               /*   the spell being cast               */
struct player *caster,             /*   caster's record                    */
int *nplayers,                     /*   out: number of players             */
int *nmonsters,                    /*   out: number of monsters            */
int casternum,                     /*   caster's channel                   */
char *flags)                       /*   out: CVTF_ bits, see above         */
{
     int i;
     struct player *tplr;
     struct room *rm;
     char evil;
     char resisted;
     struct actmon *mon;
#ifndef GCWINNT

#endif
     /* the caster record is not tested here; is_valid_target() does */
     if (spell == NULL || nplayers == NULL || nmonsters == NULL
      || flags == NULL) {
          return(0);
     }
     /*
     nothing counted yet; CVTF_ONLYHIDDEN stays set until a visible
     evil target turns up
     */
     *nplayers=0;
     *nmonsters=0;
     *flags=CVTF_ONLYHIDDEN;
     /* the players: every channel that is in the game */
     for (i=0 ; i < nterms ; i++) {
          if (!user_is_in_game(i)) {
               continue;
          }
          tplr=get_player(i);
          if (tplr == NULL) {
               continue;
          }
          /* (the caster himself is asked about too) */
          if (is_valid_target(spell,caster,tplr,casternum,i,&evil)) {
               /*
               does he resist?  Either a worn item negates the spell,
               or the spell allows magic resistance and the roll
               (1-99) is at most half his magic resistance, held to
               98
               */
               resisted=0;
#ifdef GCWINNT
               if (user_item_resists_spell(tplr,spell->number)) {
#else
               if (user_item_resists_spell(tplr,spell->number)
                || ((spell->resmode == SRES_ALWAYS
                  || (spell->resmode == SRES_ANTIMAG
                   && user_has_ability(ABL_ANTIMAGIC,-1,tplr)))
                 && genrdn(1,100) <= ((int)(tplr->mr/2) > MAXCHANCE
                                       ? MAXCHANCE
                                       : (int)(tplr->mr/2)))) {
#endif
                    /*
                    tell the caster (prf() only buffers the text;
                    the caller sends it, inferred)
                    */
#ifdef GCWINNT
                    prf(ANSI_LTCYAN);
                    prf("%s resists your spell!\r",tplr->firstname);
                    resisted=1;
               }
               else if ((spell->resmode == SRES_ALWAYS
                                 || (spell->resmode == SRES_ANTIMAG
                                  && user_has_ability(ABL_ANTIMAGIC,-1,tplr)))
                                && genrdn(1,100) <= ((int)(tplr->mr/2) > MAXCHANCE
                                                      ? MAXCHANCE
                                                      : (int)(tplr->mr/2))) {
#endif
                    prf(ANSI_LTCYAN);
                    prf("%s resists your spell!\r",tplr->firstname);
                    resisted=1;
               }
               if (!resisted) {
                    /* count him, and note whether that is an evil act */
                    if (evil) {
                         *flags|=CVTF_EVIL;
                         if (tplr->hidden == 0
                          || (caster->status&ST_SEEHIDDEN)) {
                              *flags&=~CVTF_ONLYHIDDEN;
                         }
                    }
                    (*nplayers)++;
                    tplr->status2|=ST2_AREATARGET;
               }
               /* any spell but a "General" one stops resting and sneaking */
               if (spell->type != SPT_GENERAL) {
                    tplr->status&=~(ST_RESTING|ST_SNEAKING);
               }
          }
          else {
               /* not a target: clear any mark from an earlier count */
               tplr->status2&=~ST2_AREATARGET;
          }
     }
     /* the monsters, for the kinds of spell that can hit them */
     if (spell->target == TGT_FULLATTACK || spell->target == TGT_DIVATTACK
      || spell->target == TGT_FULLAREA || spell->target == TGT_DIVAREAINCL
      || spell->target == TGT_DIVAREA) {
          /* no room record: only the players count */
          rm=get_room_data(caster->room,caster->map);
          if (rm == NULL) {
               return(*nplayers);
          }
          /* each active monster in the caster's room */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] != 0L) {
                    if (is_valid_monster_target(spell,caster,rm->monsters[i],
                                                &evil,0)) {
                         mon=get_monster_data(rm->monsters[i]);
                         if (mon != NULL) {
                              /*
                              mark and count it; a monster is never
                              hidden, so an evil one clears the
                              CVTF_ONLYHIDDEN bit
                              */
                              mon->flags|=AMF_TARGETED;
                              (*nmonsters)++;
                              if (evil) {
                                   *flags|=CVTF_EVIL;
                                   *flags&=~CVTF_ONLYHIDDEN;
                              }
                         }
                    }
               }
          }
     }
     /* the total number of targets */
     return(*nplayers+*nmonsters);
}

/*
The target's resistance to the element of an attack spell, as a value
of his matching ability: "Alter Cold Attack Damage (Defence)" for cold,
"Alter Hot Attack Damage (Defence)" for hot, "Resist Stone", "Resist
Lightning", "Resist Water" and "Poison Immunity".  Only attack spells
(types Auto-Combat, Poison and Change me) have an element; "General"
spells, spells of the "Normal" element and unknown values give 0.
Despite its name nothing here is random: the value is the player's
fixed ability, a percentage that the caller takes off the spell's
strength.  Called by room_cast_on_user() (LJNROOMC) and by
add_duration_spell_to_room() below.
*/
int EXPORT
get_spell_random_modifier(         /* target's resistance to the element   */
struct spell *spell,               /*   the spell being cast               */
struct player *plr)                /*   the player it is aimed at          */
{
     switch (spell->type) {
     case SPT_GENERAL:
     default:
#ifdef GCWINNT
          break;
#else
          /* not an attack: no element */
          return(0);
#endif
     case SPT_AUTOCOMBAT:
     case SPT_POISON:
     case SPT_CHANGEME:
          switch (spell->element) {
          case ELEM_COLD:
               return(get_user_ability_value(ABL_COLDDEFENCE,-1,plr,0,NULL));
          case ELEM_HOT:
               return(get_user_ability_value(ABL_HOTDEFENCE,-1,plr,0,NULL));
          case ELEM_STONE:
               return(get_user_ability_value(ABL_RESISTSTONE,-1,plr,0,NULL));
          case ELEM_POISON:
               return(get_user_ability_value(ABL_POISONIMMUNE,-1,plr,0,
                                             NULL));
          case ELEM_WATER:
               return(get_user_ability_value(ABL_RESISTWATER,-1,plr,0,NULL));
          case ELEM_LIGHTNING:
               return(get_user_ability_value(ABL_RESISTLIGHTNING,-1,plr,0,
                                             NULL));
          }
     }
     return(0);
}

/*
Puts a lasting spell on everyone it can reach in the caster's room.
cast_no_target() calls it (13:307D, 13:3CE8, 13:4E54 and six more
sites) for a spell with a duration that is aimed at an area: a
room-wide blessing, a lasting curse on everything around, and so on.

First every player in the game is looked at.  A player who is a valid
target of this spell (is_valid_target(); it also says whether hitting
him would be an evil act, which does not matter here) and who has been
marked as one of the area's targets (ST2_AREATARGET, set while the
targets were counted) gets the spell in one of his active-spell slots.
His dose is the caster's power less his random resistance roll
(get_spell_random_modifier(), a percentage).  A caster whose sysop debug
level is "on" sees one "Adding spell to <name>" line per player.

Then, for the area kinds that also take in monsters (the attack areas,
the full area and the divided areas), every active monster in the room
that is a valid target gets the spell as well.  For an Auto-Combat,
Poison or "Change me" spell the monster's defence against the spell's
element (cold, heat, stone, lightning, water, poison) takes that many
percent off the power; a spell of the "Normal" element, or a General
spell, reaches the monster at full power.

Nothing is returned; the spells are stored through
add_cast_spell_to_user() and add_cast_spell_to_monster().
*/
void EXPORT
add_duration_spell_to_room(        /* put a lasting spell on a whole room  */
struct spell *spl,                 /*   the spell being cast               */
int power,                         /*   strength rolled for the cast       */
int casternum)                     /*   user number of the caster          */
{
     int i;
     struct player *caster,*tplr;
     struct room *rm;
     char evil;
     int amount;
#ifndef GCWINNT

#endif
     /* nothing to do without a caster and a spell */
     caster=get_player(casternum);
#ifdef GCWINNT
     if (caster != NULL) {
          if (spl == NULL) {
               return;
          }
          /* every player in the game who is one of the area's targets */
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)) {
                    tplr=get_player(i);
                    if (tplr != NULL
                     && is_valid_target(spl,caster,tplr,casternum,i,&evil)
                     && (tplr->status2&ST2_AREATARGET)) {
                         /*
                         The target's resistance roll is a percentage taken
                         off the caster's power.  It is worked out in long so
                         that the product cannot overflow.
                         */
                         amount=(int)((long)power
                            *(100L-get_spell_random_modifier(spl,tplr))/100L);
                         /* sysop debugging: say who gets the spell */
                         if (uflags[casternum].debug == DBG_ON) {
                              prf("Adding spell to %s\r",tplr->firstname);
                              tell_user(casternum);
                         }
                         /*
                         Into the player's active spells, for the spell's base
                         duration.  The last argument (1) asks for an existing
                         copy of the same spell to be renewed (with 0 the cast
                         would fail on a player who already has the spell).
                         */
                         add_cast_spell_to_user(i,spl->number,spl->duration,
                                                amount,spl,casternum,caster,1);
#else
     if (caster == NULL) {
          return;
     }
     if (spl == NULL) {
          return;
     }

     /* every player in the game who is one of the area's targets */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               tplr=get_player(i);
               if (tplr != NULL
                && is_valid_target(spl,caster,tplr,casternum,i,&evil)
                && (tplr->status2&ST2_AREATARGET)) {
                    /*
                    The target's resistance roll is a percentage taken
                    off the caster's power.  It is worked out in long so
                    that the product cannot overflow.
                    */
                    amount=(int)((long)power
                       *(100L-get_spell_random_modifier(spl,tplr))/100L);
                    /* sysop debugging: say who gets the spell */
                    if (uflags[casternum].debug == DBG_ON) {
                         prf("Adding spell to %s\r",tplr->firstname);
                         tell_user(casternum);
#endif
                    }
#ifndef GCWINNT
                    /*
                    Into the player's active spells, for the spell's base
                    duration.  The last argument (1) asks for an existing
                    copy of the same spell to be renewed (with 0 the cast
                    would fail on a player who already has the spell).
                    */
                    add_cast_spell_to_user(i,spl->number,spl->duration,
                                           amount,spl,casternum,caster,1);
#endif
               }
          }
#ifdef GCWINNT
          /* only these area kinds also reach the monsters in the room */
          if (spl->target != TGT_FULLATTACK
           && spl->target != TGT_DIVATTACK
           && spl->target != TGT_FULLAREA
           && spl->target != TGT_DIVAREAINCL
           && spl->target != TGT_DIVAREA) {
               return;
          }
          rm=get_room_data(caster->room,caster->map);
          if (rm == NULL) {
               return;
          }
          /* every active monster in the caster's room */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] != 0L
                && is_valid_monster_target(spl,caster,rm->monsters[i],&evil,1)) {
                    /*
                    Work out the monster's dose.  For the combat-style spell
                    types the monster's defence against the spell's element
                    (an ability value, in percent) is taken off the power.

                    Compiler note: the original wrote the default first and a
                    separate "case SPT_GENERAL" with the same statement at the
                    end.  The compiler then turned the default into a jump to
                    the General code (13:1866) and pointed the out-of-range
                    test there (13:185C); a single "case SPT_GENERAL: default:"
                    does not give those bytes.
                    */
                    switch (spl->type) {
                    default:
#else
     }

     /* only these area kinds also reach the monsters in the room */
     if (spl->target != TGT_FULLATTACK
      && spl->target != TGT_DIVATTACK
      && spl->target != TGT_FULLAREA
      && spl->target != TGT_DIVAREAINCL
      && spl->target != TGT_DIVAREA) {
          return;
     }
     rm=get_room_data(caster->room,caster->map);
     if (rm == NULL) {
          return;
     }

     /* every active monster in the caster's room */
     for (i=0 ; i < NROOMMONS ; i++) {
          if (rm->monsters[i] != 0L
           && is_valid_monster_target(spl,caster,rm->monsters[i],&evil,1)) {
               /*
               Work out the monster's dose.  For the combat-style spell
               types the monster's defence against the spell's element
               (an ability value, in percent) is taken off the power.

               Compiler note: the original wrote the default first and a
               separate "case SPT_GENERAL" with the same statement at the
               end.  The compiler then turned the default into a jump to
               the General code (13:1866) and pointed the out-of-range
               test there (13:185C); a single "case SPT_GENERAL: default:"
               does not give those bytes.
               */
               switch (spl->type) {
               default:
                    amount=power;
                    break;
               case SPT_AUTOCOMBAT:
               case SPT_POISON:
               case SPT_CHANGEME:
                    switch (spl->element) {
                    case ELEM_COLD:              /* cold: cold defence     */
                         amount=(100-get_monster_ability_value(
                            ABL_COLDDEFENCE,rm->monsters[i],NULL,NULL))
                            *power/100;
                         break;
                    case ELEM_HOT:               /* heat: hot defence      */
                         amount=(100-get_monster_ability_value(
                            ABL_HOTDEFENCE,rm->monsters[i],NULL,NULL))
                            *power/100;
                         break;
                    case ELEM_STONE:             /* stone: Resist Stone    */
                         amount=(100-get_monster_ability_value(
                            ABL_RESISTSTONE,rm->monsters[i],NULL,NULL))
                            *power/100;
                         break;
                    case ELEM_POISON:            /* poison: Poison Immunity*/
                         amount=(100-get_monster_ability_value(
                            ABL_POISONIMMUNE,rm->monsters[i],NULL,NULL))
                            *power/100;
                         break;
                    case ELEM_WATER:             /* water: Resist Water    */
                         amount=(100-get_monster_ability_value(
                            ABL_RESISTWATER,rm->monsters[i],NULL,NULL))
                            *power/100;
                         break;
                    case ELEM_LIGHTNING:         /* Resist Lightning       */
                         amount=(100-get_monster_ability_value(
                            ABL_RESISTLIGHTNING,rm->monsters[i],NULL,NULL))
                            *power/100;
                         break;
                    default:                     /* "Normal": no defence   */
#endif
                         amount=power;
                         break;
#ifdef GCWINNT
                    case SPT_AUTOCOMBAT:
                    case SPT_POISON:
                    case SPT_CHANGEME:
                         switch (spl->element) {
                         case ELEM_COLD:              /* cold: cold defence     */
                              amount=(100-get_monster_ability_value(
                                 ABL_COLDDEFENCE,rm->monsters[i],NULL,NULL))
                                 *power/100;
                              break;
                         case ELEM_HOT:               /* heat: hot defence      */
                              amount=(100-get_monster_ability_value(
                                 ABL_HOTDEFENCE,rm->monsters[i],NULL,NULL))
                                 *power/100;
                              break;
                         case ELEM_STONE:             /* stone: Resist Stone    */
                              amount=(100-get_monster_ability_value(
                                 ABL_RESISTSTONE,rm->monsters[i],NULL,NULL))
                                 *power/100;
                              break;
                         case ELEM_POISON:            /* poison: Poison Immunity*/
                              amount=(100-get_monster_ability_value(
                                 ABL_POISONIMMUNE,rm->monsters[i],NULL,NULL))
                                 *power/100;
                              break;
                         case ELEM_WATER:             /* water: Resist Water    */
                              amount=(100-get_monster_ability_value(
                                 ABL_RESISTWATER,rm->monsters[i],NULL,NULL))
                                 *power/100;
                              break;
                         case ELEM_LIGHTNING:         /* Resist Lightning       */
                              amount=(100-get_monster_ability_value(
                                 ABL_RESISTLIGHTNING,rm->monsters[i],NULL,NULL))
                                                               *power/100;
                                                               break;
                                 default:
                                                               amount=power;
                                                               break;
                         }
                         break;
                                             }
                    /* into the monster's active spells */
                    add_cast_spell_to_monster(rm->monsters[i],spl->number,
                                              spl->duration,amount,spl,
                                              casternum,caster);
#else
                    }
                    break;
               case SPT_GENERAL:                 /* General: full power    */
                    amount=power;
                    break;
#endif
               }
#ifndef GCWINNT
               /* into the monster's active spells */
               add_cast_spell_to_monster(rm->monsters[i],spl->number,
                                         spl->duration,amount,spl,
                                         casternum,caster);
#endif
          }
     }
}

/*
Settles the evil side of an area spell before it goes off.
cast_no_target() calls it (13:2528, 13:25A1, 13:272B) with evil set
when it has already found the cast to be an evil act.

Evil acts are charged with add_evil_points().  Called with no victim
(-1) and EVIL_SPELL_PTS (10) points, it either refuses the act (the
caster has evil warnings on, is already too evil, or follows the lawful
way of life; it tells him why and returns 1) or adds the points ("A dark
cloud passes over you") and returns 0.  Called with a victim and 0
points, it starts the victim's attack timer against the caster
(EVIL_TICKS, 11 rounds) and may still charge points for a victim who is
not evil.

This function charges the caster's evil act once: at the start when
evil is already set, otherwise at the first player target whose hit is
an evil act.  Every player target is also recorded as attacked.  For
the area kinds that also reach monsters, the first monster whose hit is
an evil act charges the caster (unless he was charged already) and
decides the result.

Returns 1 when the spell must not be cast (the act was refused, or the
caster or his room could not be found), 0 when it may go ahead.
*/
char EXPORT
add_evil_warnings_to_room(         /* charge the evil of an area spell     */
struct spell *spl,                 /*   the spell being cast               */
int casternum,                     /*   user number of the caster          */
char evil)                         /*   cast is already an evil act        */
{
     struct player *caster;
     struct player *tplr;
     struct room *rm;
     char tevil;
     int i;
#ifndef GCWINNT

#endif
     /* no caster: refuse the cast */
     caster=get_player(casternum);
     if (caster == NULL) {
          return(1);
     }
#ifndef GCWINNT

#endif
     /* an evil cast is charged first; the charge may be refused */
     if (evil && add_evil_points(casternum,-1,EVIL_SPELL_PTS,
                                 EVIL_TICKS,KIND_ATTACK)) {
          return(1);
     }
#ifndef GCWINNT

#endif
     /* every player in the game who is one of the area's targets */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               tplr=get_player(i);
               if (tplr != NULL
                && is_valid_target(spl,caster,tplr,casternum,i,&tevil)
                && (tplr->status2&ST2_AREATARGET)) {
                    /* the first evil hit charges the caster, once */
                    if (!evil && tevil) {
                         if (add_evil_points(casternum,-1,EVIL_SPELL_PTS,
                                             EVIL_TICKS,KIND_ATTACK)) {
                              return(1);
                         }
                         evil=1;
                    }
                    /* the target is recorded as attacked by the caster */
                    add_evil_points(casternum,i,0,EVIL_TICKS,KIND_ATTACK);
               }
          }
     }
#ifndef GCWINNT

#endif
     /* only these area kinds also reach the monsters in the room */
#ifdef GCWINNT
     if (spl->target == TGT_FULLATTACK || spl->target == TGT_DIVATTACK || spl->target == TGT_FULLAREA || spl->target == TGT_DIVAREAINCL || spl->target == TGT_DIVAREA) {
          rm=get_room_data(caster->room,caster->map);
          if (rm == NULL) {
               return(1);
          }
          /* the first monster whose hit is evil charges the caster */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] != 0L
                && is_valid_monster_target(spl,caster,rm->monsters[i],&tevil,1)
                && tevil && !evil) {
                    return(add_evil_points(casternum,-1,EVIL_SPELL_PTS,
                                           EVIL_TICKS,KIND_ATTACK));
               }
#else
     if (spl->target != TGT_FULLATTACK
      && spl->target != TGT_DIVATTACK
      && spl->target != TGT_FULLAREA
      && spl->target != TGT_DIVAREAINCL
      && spl->target != TGT_DIVAREA) {
          return(0);
     }
     rm=get_room_data(caster->room,caster->map);
     if (rm == NULL) {
          return(1);
     }

     /* the first monster whose hit is evil charges the caster */
     for (i=0 ; i < NROOMMONS ; i++) {
          if (rm->monsters[i] != 0L
           && is_valid_monster_target(spl,caster,rm->monsters[i],&tevil,1)
           && tevil && !evil) {
               return(add_evil_points(casternum,-1,EVIL_SPELL_PTS,
                                      EVIL_TICKS,KIND_ATTACK));
#endif
          }
     }
     return(0);
}

/*
Recalculates the secondary statistics of every player an area spell
has just reached, so that a spell that changes stats takes effect at
once.  cast_no_target() calls it after the spell has been applied
(13:66E2).  calculate_secondary_stats() is called in mode CALC_KEEPCUR
(recompute, but leave the current hit points and mana alone) for every
valid target that is marked as one of the area's targets
(ST2_AREATARGET).
*/
void EXPORT
update_room_users_stats(           /* refresh the stats of area targets    */
struct spell *spl,                 /*   the spell that was cast            */
int casternum)                     /*   user number of the caster          */
{
     int i;
     struct player *caster,*tplr;
     char evil;

     /* nothing to do without a caster and a spell */
     caster=get_player(casternum);
     if (caster == NULL) {
          return;
     }
     if (spl == NULL) {
          return;
     }

     /* every player in the game who is one of the area's targets */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               tplr=get_player(i);
               if (tplr != NULL
                && is_valid_target(spl,caster,tplr,casternum,i,&evil)
                && (tplr->status2&ST2_AREATARGET)) {
                    /* recompute, keeping his current hp and mana */
                    calculate_secondary_stats(i,CALC_KEEPCUR);
               }
          }
     }
}

/*
Reports a spell that has nothing to act on.  cast_no_target() and
cast_user_target() call it (13:63EE, 13:8D61) when a spell ends up with
a kind of target for which it has no effect.  The caster is told, in
light red, that the spell was silly and asked to report it to the sysop,
and the problem goes to the internal error log through internal_error()
with the spell's name (when there is a spell) and the name of the target
kind from targkinds[].  internal_error() is given -1 for its user number
*(inferred: the error is not charged to any user)*.
*/
void EXPORT
silly_spell(                       /* report a spell with no valid effect  */
int usernum,                       /*   user number of the caster          */
struct spell *spl,                 /*   the spell, or NULL                 */
char targtype)                     /*   SK_ target kind, see targkinds[]   */
{
     /*
     Names of the kinds of spell target, indexed by targtype (0 none, 1 user,
     2 monster, 3 item; 13:1CB1-1CBF), for the "Silly Spell Cast: %s [%s]"
     report.  A static of this function *(inferred)*: the four strings sit
     at seg46:020E-0224, between "Adding spell to %s\r" (used by
     add_duration_spell_to_room) and this function's own strings, so they
     were first used here.
     */
     static char *targkinds[4]={   /* ds46:00FE target kind names          */
          "None",                  /*   0  no target                       */
          "User",                  /*   1  a player                        */
          "Monster",               /*   2  a monster                       */
          "Item"                   /*   3  an item                         */
     };

     /* tell the caster */
     prf(ANSI_CLRLINE ANSI_LTRED);
     prf("This is a silly spell, why would you do that?\r");
     prf("Please report the spell you just cast and the target "
         "(user/monster)\r");
     prf("to the sysop so they can remedy the situation.\r");
     tell_user(usernum);

     /* and log it, with the spell's name when there is a spell */
     if (spl != NULL) {
          internal_error(spr("Silly Spell Cast: %s [%s]",spl->name,
                             targkinds[targtype]),-1);
     }
     else {
          internal_error(spr("Silly Spell Cast [%s]",targkinds[targtype]),-1);
     }
}

#ifdef GCWINNT
/*
Ends the first poison spell that is active on a player.  It is called
when something cures poison: the "Cure Poison" ability in the casting
engines of this file, monster_cast() (8:5ADC) and
apply_room_spell_effect() (33:0C1A).  The ten active-spell slots are
searched in order.  The first one that holds a spell of the poison
element (ELEM_POISON) is cleared, and the spell's end-of-spell effects
are run through perform_spell_termination_player_upkeep() with the strength
the spell was cast with.  Only that one spell ends.  A slot whose spell
record can no longer be found is simply cleared on the way.
*/
#else
/*
Ends the first poison spell that is active on a player.  It is called
when something cures poison: the "Cure Poison" ability in the casting
engines of this file, monster_cast() (8:5ADC) and
apply_room_spell_effect() (33:0C1A).  The ten active-spell slots are
searched in order.  The first one that holds a spell of the poison
element (ELEM_POISON) is cleared, and the spell's end-of-spell effects
are run through perform_spell_termination_player() with the strength
the spell was cast with.  Only that one spell ends.  A slot whose spell
record can no longer be found is simply cleared on the way.
*/
#endif
void
terminate_user_poison_spell(       /* end a poison spell on a player       */
int usernum,                       /*   the player's user number           */
struct player *plr)                /*   the player's record                */
{
     int i;
     struct spell *spl;
#ifdef GCWINNT
     SHORT power;
#else
     int power;
#endif

     /* search the player's active-spell slots in order */
     for (i=0 ; i < NSPELLCAST ; i++) {
          if (plr->spells[i] != 0) {
               spl=get_spell_data(plr->spells[i]);
               if (spl != NULL && spl->element == ELEM_POISON) {
                    /* free the slot, then run the spell's ending */
                    power=plr->spellvals[i];
                    plr->spells[i]=0;
                    plr->spellvals[i]=0;
                    plr->spellrnds[i]=0;
#ifdef GCWINNT
                    perform_spell_termination_player_upkeep(usernum,plr,spl,power,1);
#else
                    perform_spell_termination_player(usernum,plr,spl,power,1);
#endif
                    return;
               }
               /*
               Compiler note: this must be "else if".  A plain "if" gives
               the same logic, but the loop then starts without the jump
               to its test that the original has (13:1D1B).
               */
               else if (spl == NULL) {
                    /* the spell no longer exists: just free the slot */
                    plr->spells[i]=0;
                    plr->spellvals[i]=0;
                    plr->spellrnds[i]=0;
               }
          }
     }
}

/*
Tries to bash open every door and gate leading out of a room.
cast_no_target() calls it for a spell effect without a duration
(13:63A6; with a duration it calls silly_spell() instead), with half of
the difference between the caster's spellcasting value and the spell's
difficulty as the chance.  The chance is capped at 110 percent.  For
each exit that is a door or a gate, the exit's second parameter is
added to it (a per-exit modifier *(inferred)*), and a random number from
0 to 99 below the sum breaks the exit open with open_door_by_force().
Each exit that holds tells the caster "Your spell fails to bash one of
the exits!".  Returns the number of exits bashed open.
*/
STATIC int
bash_room_exits(                   /* force open the doors of a room       */
int usernum,                       /*   user number of the caster          */
struct room *rm,                   /*   the room                           */
int chance)                        /*   chance in percent                  */
{
     int i;
     int cnt;
     int need;

     cnt=0;
     if (chance > 110) {               /* never more than 110 percent      */
          chance=110;
     }
     if (rm == NULL) {
          return(cnt);
     }
     for (i=0 ; i < NDIRS ; i++) {
          /* only exits that lead somewhere and are doors or gates */
          if (rm->exits[i] != 0L
           && (rm->exittypes[i] == EXIT_DOOR
            || rm->exittypes[i] == EXIT_GATE)) {
               /* the chance plus the exit's own modifier */
               need=chance;
               need+=rm->exitpar2s[i];
               if (genrdn(0,100) < need) {
                    /* it breaks: count it and open it by force */
                    cnt++;
                    open_door_by_force(rm,i,usernum);
               }
               else {
                    /* it holds: tell the caster */
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("Your spell fails to bash one of the exits!\r");
                    tell_user(usernum);
               }
          }
     }
     return(cnt);
}

/*
Uses up the material component a spell needs.  cast_no_target(),
cast_user_target() and cast_monster_target() call it (13:26E5, 13:7093,
13:9A1F) for a spell that names a component item; itemnum is that
item.  The caster's inventory is searched in slot order for the item.  The
first copy whose item record exists and that still has uses left (a use
count of -1 means unlimited uses) loses one use (deduct_item_charge()),
and the cast may go ahead: the function
returns 1.  On the way, an inventory slot that names the item but whose
item record no longer exists is emptied (its uses are set to -2).

Without a usable component the cast fails.  The caster still pays the
spell's combat energy and its mana (or kai), is told that the component
is missing, and the others in the room see "<caster> attempted to cast
<spell>, but failed."  The function returns 0 then.
*/
STATIC char
use_spell_component(               /* use up a spell's material component  */
struct player *plr,                /*   the caster's record                */
int usernum,                       /*   the caster's user number           */
struct spell *spl,                 /*   the spell being cast               */
unsigned itemnum)                  /*   item number of the component       */
{
     int found;
     int i;
     int charges;
     struct item *itm;

     /* look through the inventory until a usable copy is found */
     found=0;
     for (i=0 ; found == 0 && i < NINVITEMS ; i++) {
          if (plr->items[i] == itemnum) {
               itm=get_item_data(plr->items[i]);
               if (itm != NULL) {
                    /* a copy with uses left: use one up */
                    charges=plr->itemuses[i];
                    if (charges != 0) {
                         deduct_item_charge(usernum,itm,&charges);
                         found=1;
                    }
               }
               else {
                    /* the item no longer exists: empty the slot */
                    plr->items[i]=0L;
                    plr->itemuses[i]=-2;
               }
          }
     }
     if (found == 0) {
          /* the cast fails, but the energy and mana are spent */
          plr->energy-=spl->energy;
          plr->mana-=(spl->mana > 0 ? spl->mana : 0);
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("You do not have the required material component to cast "
              "this spell!\r");
          prf_prompt(usernum);
          tell_user(usernum);
          /*
          Tell the others in the room: everyone but the caster (no second
          exception), not for players who asked for low message levels,
          blinded players too, each followed by his prompt, with no
          colour prefix (see tell_room()).
          */
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("%s attempted to cast %s, but failed.\r",plr->firstname,
              spl->name);
          tell_room(plr->map,plr->room,usernum,-1,TRN_MEDIUM,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
          return(0);
     }
     return(1);
}

/*
Scales a spell's effect by the caster's "Alter spell damage" ability
(ABL_SPELLDAMAGE).  The ability's value is a percentage added to 100: a
value of 20 makes the spell 20% stronger, -20 makes it 20% weaker.
cast_no_target() and cast_user_target() call it (13:3614, 13:821A).  The
sum is worked out in long so that large amounts cannot overflow; the
result is the scaled amount.
*/
STATIC int
scale_spell_amount(                /* apply the caster's spell damage bonus*/
int amount,                        /*   the spell's effect amount          */
struct player *plr)                /*   the caster's record                */
{
     long pct;

     /* the caster's bonus (or malus) in percent */
     pct=get_user_ability_value(ABL_SPELLDAMAGE,-1,plr,0,NULL);
     return((int)((long)amount*(pct+100)/100));
}

#ifdef GCWINNT
/*
Casts a spell that has no other player or monster as its target.  This is
the engine for spells aimed at the caster himself ("Self", "Self or
Single", "Any" when no name was typed) and for the area spells ("Divided
Area", "Full Area", the attack and party areas), which hit everyone in
the caster's room that the spell may reach.  cast_user_target() hands a
spell over to it when the caster named himself.

It is called by:
  * the CAST command (cmd_cast, 23:0880) and by auto-combat
    (do_autocombat_for_user, 15:0D66), with MODE_CAST;
  * items that hold a spell (use_no_target, 14:0206) and the "cast"
    clause of a scripted action (perform_matched_action, 27:13AB), with
    MODE_ITEM;
  * the end of a spell that names a "Cast on ending" spell
    (perform_spell_termination_player_upkeep), with MODE_CHAIN, and this function
    itself when the spell it has just cast has a "Cast on ending" ability.

The cast goes through these stages:
  1. state checks: only the cast command cares whether the caster is
     confused, knocked out, afraid or bound by Magebind (Kai Bind for a
     Kai power); the class and the room must exist; an attacking spell is
     refused in a protected room; the spell's target kind must be one this
     engine can serve;
  2. the targets are counted (count_valid_targets), and a spell that would
     reach nobody is not cast;
  3. evil warnings: an attacking spell that is an evil act is announced
     and charged to the caster first; an instant attacking area spell cast
     with the CAST command outside of combat only starts combat (the
     spell is then cast each round by auto-combat);
  4. the caster needs the energy, mana and level the spell asks for.  The
     spell's abilities are looked through once for a material component
     and for "Evil in Combat", and the casting roll is made.  A failed roll
     costs the energy and half the mana; a good one costs both in full;
  5. the strength is rolled between the spell's minimum and maximum (both
     raised with the caster's level) and shared out over the targets;
  6. the "Remove spell" and "Terminate Spell" abilities are done first;
  7. every ability of the spell is applied in turn to the caster, to the
     players of the area and, for the area kinds that reach monsters, to
     the monsters of the room: damage, healing, poison, energy, stat
     changes, summoning, item and curse removal, opening doors and so on.
     An ability that cannot work with the spell's target kind or duration
     (for example a stat change that is not lasting) reports a "silly
     spell" through silly_spell().  A spell with a duration is put on the
     caster or on the room instead of acting at once;
  8. a teleport spell moves the caster (or, for the party kind, the whole
     group) to the destination its abilities gave;
  9. the area's players get their stats worked out again, a "Cast on ending"
     spell may be chained, and auto-combat is told to cast again.

Parameters: mode is MODE_CAST (0) for the CAST command and auto-combat,
MODE_ITEM (1) for an item or a scripted action, and MODE_CHAIN (2) for a
chained "Cast on ending" spell.  Only MODE_CAST rolls for success, can be
refused by confusion or binding, and has the once-per-round limit; the
other two always succeed.  MODE_CHAIN also leaves a sneaking or resting
caster alone.

Returns 0 when nothing was cast (the reason has been shown to the caster)
and 1 when the spell was cast or combat was started.

Side effects: the caster's energy and mana, the hit points, stats, spells,
poison and so on of the players and monsters reached, room spells, the
teleport variables of this file, and experience for kills.

Quirks kept from the original and marked (sic) below: several tests that
cannot work as written (Kill Dead protection, the monsters' resistance
roll, a NULL test after the use), a weapon looked up one slot past the
worn items, a few uninitialised or stale variables, an inverted poison
test and an early return in the first "Remove spell" pass.

Layout note: the ability switches nest up to 14 levels deep, so the body
of this function is indented 3 columns per level instead of the usual 5,
to keep lines within 79 columns.  Only the white space differs.
*/
#else
/*
Casts a spell that has no other player or monster as its target.  This is
the engine for spells aimed at the caster himself ("Self", "Self or
Single", "Any" when no name was typed) and for the area spells ("Divided
Area", "Full Area", the attack and party areas), which hit everyone in
the caster's room that the spell may reach.  cast_user_target() hands a
spell over to it when the caster named himself.

It is called by:
  * the CAST command (cmd_cast, 23:0880) and by auto-combat
    (do_autocombat_for_user, 15:0D66), with MODE_CAST;
  * items that hold a spell (use_no_target, 14:0206) and the "cast"
    clause of a scripted action (perform_matched_action, 27:13AB), with
    MODE_ITEM;
  * the end of a spell that names a "Cast on ending" spell
    (perform_spell_termination_player), with MODE_CHAIN, and this function
    itself when the spell it has just cast has a "Cast on ending" ability.

The cast goes through these stages:
  1. state checks: only the cast command cares whether the caster is
     confused, knocked out, afraid or bound by Magebind (Kai Bind for a
     Kai power); the class and the room must exist; an attacking spell is
     refused in a protected room; the spell's target kind must be one this
     engine can serve;
  2. the targets are counted (count_valid_targets), and a spell that would
     reach nobody is not cast;
  3. evil warnings: an attacking spell that is an evil act is announced
     and charged to the caster first; an instant attacking area spell cast
     with the CAST command outside of combat only starts combat (the
     spell is then cast each round by auto-combat);
  4. the caster needs the energy, mana and level the spell asks for.  The
     spell's abilities are looked through once for a material component
     and for "Evil in Combat", and the casting roll is made.  A failed roll
     costs the energy and half the mana; a good one costs both in full;
  5. the strength is rolled between the spell's minimum and maximum (both
     raised with the caster's level) and shared out over the targets;
  6. the "Remove spell" and "Terminate Spell" abilities are done first;
  7. every ability of the spell is applied in turn to the caster, to the
     players of the area and, for the area kinds that reach monsters, to
     the monsters of the room: damage, healing, poison, energy, stat
     changes, summoning, item and curse removal, opening doors and so on.
     An ability that cannot work with the spell's target kind or duration
     (for example a stat change that is not lasting) reports a "silly
     spell" through silly_spell().  A spell with a duration is put on the
     caster or on the room instead of acting at once;
  8. a teleport spell moves the caster (or, for the party kind, the whole
     group) to the destination its abilities gave;
  9. the area's players get their stats worked out again, a "Cast on ending"
     spell may be chained, and auto-combat is told to cast again.

Parameters: mode is MODE_CAST (0) for the CAST command and auto-combat,
MODE_ITEM (1) for an item or a scripted action, and MODE_CHAIN (2) for a
chained "Cast on ending" spell.  Only MODE_CAST rolls for success, can be
refused by confusion or binding, and has the once-per-round limit; the
other two always succeed.  MODE_CHAIN also leaves a sneaking or resting
caster alone.

Returns 0 when nothing was cast (the reason has been shown to the caster)
and 1 when the spell was cast or combat was started.

Side effects: the caster's energy and mana, the hit points, stats, spells,
poison and so on of the players and monsters reached, room spells, the
teleport variables of this file, and experience for kills.

Quirks kept from the original and marked (sic) below: several tests that
cannot work as written (Kill Dead protection, the monsters' resistance
roll, a NULL test after the use), a weapon looked up one slot past the
worn items, a few uninitialised or stale variables, an inverted poison
test and an early return in the first "Remove spell" pass.

Layout note: the ability switches nest up to 14 levels deep, so the body
of this function is indented 3 columns per level instead of the usual 5,
to keep lines within 79 columns.  Only the white space differs.
*/
#endif
char EXPORT
cast_no_target(                    /* cast a spell that needs no target    */
struct spell *spl,                 /*   the spell being cast               */
int casternum,                     /*   caster's channel number            */
char mode)                         /*   MODE_ value: who is casting        */
{
   struct player *plr;             /* the caster                           */
   struct player *tplr;            /* the player being affected now        */
   struct class *cls;              /* the caster's class                   */
   struct room *rm;                /* the room he stands in                */
   struct actmon *mon;             /* the monster being affected now       */
   struct monster *kmon;           /* its known-monster record             */
   int i;                          /* ability slot of the spell            */
   int n;                          /* user number in a loop                */
   int j;                          /* monster slot of the room             */
   int a;                          /* ability slot in a Kill Dead test     */
   int immune;                     /* 1 = monster protected from Kill Dead */
   char success;                   /* 1 = the casting roll worked          */
   int maxadd;                     /* rise of the maximum with level       */
   int minadd;                     /* rise of the minimum with level       */
   int nplayers;                   /* players the spell reaches            */
   int nmonsters;                  /* monsters the spell reaches           */
   int ntargets;                   /* players plus monsters                */
   unsigned long newmon;           /* monster summoned by the spell        */
   int minv;                       /* minimum strength after level bonus   */
   int maxv;                       /* maximum strength after level bonus   */
   char told;                      /* 1 = the first message went out       */
   int level;                      /* caster's level, held to the cap      */
   int share;                      /* one victim's part of the strength    */
   long monnum;                    /* active number of a monster hit       */
   long knownnum;                  /* its known-monster number             */
   int remnum;                     /* spell to remove ("Remove spell")     */
   struct spell *spl2;             /* a second spell record                */
   char flags;                     /* CVTF_ bits from count_valid_targets  */
   char evil;                      /* 1 = hitting this target is evil      */
   char evilspell;                 /* 1 = the spell is an evil act         */
   int chainspell;                 /* "Cast on ending" spell number        */
   int chainchance;                /* its chance in percent                */
#ifdef GCWINNT
   SHORT val;                        /* strength of a removed spell          */
#else
   int val;                        /* strength of a removed spell          */
#endif
   struct item *itm;               /* a worn item (Remove Curse)           */
   int dmg;                        /* damage after resistance              */
   int exp;                        /* experience for a player kill (0)     */
   int mr;                         /* a monster's magic resistance         */
   int resroll;                    /* its resistance roll                  */
   int reschance;                  /* its resistance chance (unused)       */

   /*
   look up the caster; this engine has no separate target, so the target starts
   out as the caster himself (tplr is moved around later while the area is
   walked)
   */
   plr=get_player(casternum);
   tplr=plr;
   success=0;
   told=0;
   evilspell=0;
   chainspell=0;
   chainchance=100;
   mr=0;
   resroll=0;
   reschance=0;
   /* nothing to cast, or the caster's record is gone: do nothing */
   if (spl == NULL || plr == NULL || tplr == NULL) {
      return(0);
   }
   /*
   a confused caster wastes the round (auto-combat has its energy emptied and
   is engaged again)
   */
   if (mode == MODE_CAST && check_confusion(casternum,plr)) {
      if (inautocmb) {
         plr->energy=0;
         engage_autocombat(casternum,NOUSER,NOMONSTER,1,spl->number);
      }
      return(0);
   }
   /* knocked out or too afraid to fight: nothing happens */
   if (mode == MODE_CAST && (plr->hp <= 0 || (plr->status2&ST2_AFRAID))) {
      if (inautocmb) {
         display_autocombat_broken(casternum,0);
      }
      return(0);
   }
   /*
   a new cast starts, so neither the caster nor the room has been told about it
   yet
   */
   clear_spell_told_flags();
   /* Magebind: the caster's spells fail outright */
   if (mode == MODE_CAST && user_has_ability(ABL_MAGEBIND,-1,plr)) {
      prf(ANSI_LTREDBLK);
      prf("Your spell fails!\r");
      tell_user(casternum);
      if (inautocmb) {
         plr->energy=0;
         engage_autocombat(casternum,NOUSER,NOMONSTER,1,spl->number);
      }
      return(0);
   }
   /*
   the class decides whether this is a spell or a Kai power (the words in the
   messages)
   */
   cls=get_class_data(plr->class);
   if (cls == NULL) {
      return(0);
   }
   /* Kai Bind: a bound Kai class cannot invoke its powers */
   if (cls->magery == MAGERY_KAI && mode == MODE_CAST
    && user_has_ability(ABL_KAIBIND,-1,plr)) {
      prf(ANSI_LTREDBLK);
      prf("Your power fails!\r");
      tell_user(casternum);
      if (inautocmb) {
         plr->energy=0;
         engage_autocombat(casternum,NOUSER,NOMONSTER,1,spl->number);
      }
      return(0);
   }
   /* the room the caster stands in */
   rm=get_room_data(plr->room,plr->map);
   if (rm == NULL) {
      return(0);
   }
   /*
   no teleport destination yet; a teleport ability sets these further down
   */
   teleportroom=0L;
   teleportmap=0L;
   /*
   an attacking spell (types Auto-Combat, Poison and "Change me", or any spell
   with the "Evil in Combat" ability) is refused in a protected room, unless a
   tournament is on or the sysop has switched debug on; the caster loses the
   energy he would have spent
   */
   if (tournament != TOURN_ON
    && (spl->type == SPT_POISON || spl->type == SPT_AUTOCOMBAT
     || spl->type == SPT_CHANGEME
     || spell_has_ability(ABL_EVILINCOMBAT,0,spl))
    && (rm->flags&RF_PROTECTED) && uflags[casternum].debug == DBG_OFF) {
      prf(ANSI_CLRLINE);
      if (!display_protected_reason(plr)) {
         prf("You are overcome with a feeling of guilt and break off "
             "your attack.\r");
         tell_user(casternum);
      }
      if (plr->energy >= spl->energy) {
         plr->energy-=(spl->energy > 0 ? spl->energy : 0);
      }
      return(0);
   }
   /*
   only spells for oneself or for an area can be cast through this engine; a
   spell meant for one other target needs a name
   */
   if (spl->target != TGT_SELF && spl->target != TGT_SELFORSINGLE
    && spl->target != TGT_DIVAREA && spl->target != TGT_DIVATTACK
    && spl->target != TGT_DIVPARTY && spl->target != TGT_FULLAREA
    && spl->target != TGT_FULLATTACK && spl->target != TGT_FULLPARTY
    && spl->target != TGT_DIVAREAINCL && spl->target != TGT_ANY) {
      prf(ANSI_CLRLINE);
      prf(ANSI_LTREDBLK);
      prf("You must specify a target for that spell!\r");
      tell_user(casternum);
      return(0);
   }
   /*
   a real cast gives away a sneaking or resting caster (MODE_CHAIN leaves him
   alone)
   */
   if (mode != MODE_CHAIN) {
      plr->status&=~(ST_SNEAKING|ST_RESTING);
      plr->hidden=0;
   }
   /*
   count who in the room the spell would reach; flags tells whether hitting
   them would be an evil act (CVTF_EVIL) and whether the caster can tell
   (CVTF_ONLYHIDDEN clear)
   */
   nplayers=0;
   nmonsters=0;
   ntargets=count_valid_targets(spl,plr,&nplayers,&nmonsters,casternum,
                      &flags);
   /* nobody to affect: the spell is not cast and costs nothing */
   if (ntargets == 0) {
      prf("Your spell has no effect in this room!\r");
      tell_user(casternum);
      return(0);
   }
   if (mode != MODE_CAST) {
      /*
      outside the cast command (item or other source) the spell's magery
      requirement is checked here: the caster's class must have the same magery
      at a high enough level
      */
      if (spl->magery != MAGERY_NONE
       && (cls->magery != spl->magery || cls->magelvl < spl->magelvl)) {
         return(0);
      }
      /* such a cast never fails the success roll */
      success=1;
      switch (spl->type) {
      case SPT_GENERAL:
      default:
         break;
      case SPT_AUTOCOMBAT:
      case SPT_POISON:
      case SPT_CHANGEME:
         /*
         attacking spell that would be an evil act (not in a safe arena, and
         the caster can tell): warn and charge the caster; a refusal ends the
         cast
         */
         if ((rm->type != ROOM_COLLISEUM || !arenasafe)
          && (flags&CVTF_EVIL) && !(flags&CVTF_ONLYHIDDEN)) {
            evilspell=1;
            if (add_evil_warnings_to_room(spl,casternum,1)) {
               return(0);
            }
         }
         break;
      }
   }
   else {
      /*
      the cast command: the same evil check, but an area attack spell without a
      duration, cast outside of combat, only starts the fight (below)
      */
      switch (spl->type) {
      case SPT_GENERAL:
      default:
         break;
      case SPT_AUTOCOMBAT:
      case SPT_POISON:
      case SPT_CHANGEME:
         if ((rm->type != ROOM_COLLISEUM || !arenasafe)
          && (flags&CVTF_EVIL) && !(flags&CVTF_ONLYHIDDEN)) {
            if (add_evil_warnings_to_room(spl,casternum,
                 (!inautocmb && spl->duration == 0) ? 1 : 0)) {
               return(0);
            }
         }
         /*
         an instant attacking spell cast outside of combat does not fire yet:
         it announces the attack on everyone in the room and hands the spell to
         auto-combat, which will cast it each round
         */
         if (!inautocmb && spl->duration == 0) {
            prf(ANSI_CLRLINE ANSI_BROWN);
            prf("*Combat Engaged*\r");
            tell_user(casternum);
            prf(ANSI_CLRLINE ANSI_BROWN);
            prf("%s moves to attack everyone in the room.\r",
                plr->firstname);
            tell_room(plr->map,plr->room,casternum,-1,TRN_ALWAYS,TRB_ALL,
               TELL_PROMPT,TELL_NOCOLOR);
            plr->energy=0;
            engage_autocombat(casternum,NOUSER,NOMONSTER,1,spl->number);
            return(1);
         }
         break;
      }
   }
   /* Kai powers never fail their roll */
   if (cls->magery == MAGERY_KAI) {
      success=1;
   }
   /*
   the caster must have the energy, mana and level the spell asks for; if not,
   nothing is spent and the cast quietly fails (see the end of the function)
   */
   if (plr->energy >= spl->energy && plr->mana >= spl->mana
    && plr->level >= spl->level) {
      int roll;
      int rollper;
      int gain;
      int peramt;
      int amount;

      /*
      the casting roll, 0 to 99: the spell works when it stays below the
      caster's chance
      */
      roll=genrdn(0,100);
      amount=roll;
      /*
      first pass over the spell's abilities: use up a material component, and
      note an evil spell
      */
      for (i=0 ; i < NRECABILS ; i++) {
         switch (spl->abilities[i]) {
         case ABL_COMPONENT:
            if (!use_spell_component(plr,casternum,spl,
                           spl->abilvals[i])) {
               return(0);
            }
            break;
         case ABL_EVILINCOMBAT:
            evilspell=1;
            if ((rm->type != ROOM_COLLISEUM || !arenasafe)
             && (flags&CVTF_EVIL) && !(flags&CVTF_ONLYHIDDEN)) {
               if (add_evil_warnings_to_room(spl,casternum,1)) {
                  return(0);
               }
            }
            break;
         default:
            break;
         }
      }
      /* the cast command rolls for success */
      if (mode == MODE_CAST) {
         switch (spl->type) {
         case SPT_GENERAL:
         default:
            /*
            a General spell may be cast only once per round (PS_CANCAST is set
            again by the round timer)
            */
            if (plr->settings&PS_CANCAST) {
               plr->settings&=~PS_CANCAST;
               /*
               difficulty 200 or more never fails; otherwise the caster's
               spellcasting skill plus the spell's difficulty, at most 98, must
               beat the roll
               */
               if (spl->diff >= DIFF_NOFAIL
                || CAST_CHANCE(plr,spl) > amount) {
                  success=1;
               }
            }
            else {
               /* already cast this round */
               prf("You have already %s this round!\r",
                   cls->magery == MAGERY_KAI ? "invoked a power"
                   : "cast a spell");
               tell_user(casternum);
               return(0);
            }
            break;
         case SPT_AUTOCOMBAT:
         case SPT_POISON:
         case SPT_CHANGEME:
            /*
            attacking spells have no once-per-round limit; the same chance
            applies
            */
            if (spl->diff >= DIFF_NOFAIL
             || CAST_CHANCE(plr,spl) > amount) {
               success=1;
            }
            break;
         }
      }
      /*
      the roll failed: tell the caster and the room, charge the full energy and
      half the mana
      */
      if (!success) {
         prf(ANSI_CLRLINE ANSI_CYAN);
         prf("You attempt to cast %s, but fail.\r",spl->name);
         prf_prompt(casternum);
         tell_user(casternum);
         prf(ANSI_CLRLINE ANSI_CYAN);
         prf("%s attempted to cast %s, but failed.\r",plr->firstname,
             spl->name);
         tell_room(plr->map,plr->room,casternum,-1,TRN_MEDIUM,TRB_ALL,
            TELL_PROMPT,TELL_NOCOLOR);
         plr->energy-=(spl->energy > 0 ? spl->energy : 0);
         plr->mana-=(spl->mana/2 > 0 ? spl->mana/2 : 0);
      }
      else {
         /* the roll worked: charge energy and mana */
         plr->energy-=spl->energy;
         plr->mana-=(spl->mana > 0 ? spl->mana : 0);
         /* the caster's level counts only up to the spell's level cap */
#ifdef GCWINNT
         if (spl->levelcap > 0 && plr->level > spl->levelcap) {
              level=spl->levelcap;
         }
         else {
              level=plr->level;
         }
#else
         level=(spl->levelcap > 0 && plr->level > spl->levelcap)
            ? spl->levelcap : plr->level;
#endif
         /*
         the maximum value grows with level (maxinc for every maxlvls levels)
         */
         if (spl->maxlvls > 0) {
            maxadd=spl->maxinc*level/spl->maxlvls;
         }
         else {
            maxadd=0;
         }
         /* the minimum value grows with level in the same way */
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
         /*
         roll the strength of the spell between its (level-adjusted) minimum
         and maximum
         */
         amount=genrdn(0,maxv-minv+1);
         amount+=minv;
         /*
         work out each target's share: a "divided" spell splits the strength
         between all targets, a "full" spell gives every target all of it (a
         single target is treated as divided)
         */
         switch (spl->target) {
         case TGT_DIVATTACK:
            peramt=amount/ntargets;
            break;
         /* aimed at an area */
         case TGT_DIVAREA:
            peramt=amount/ntargets;
            break;
         case TGT_DIVAREAINCL:
            peramt=amount/ntargets;
            break;
         case TGT_DIVPARTY:
            peramt=amount/ntargets;
            break;
         case TGT_FULLAREA:
            peramt=amount;
            break;
         case TGT_FULLATTACK:
            peramt=amount;
            break;
         case TGT_FULLPARTY:
            peramt=amount;
            break;
         case TGT_SINGLE:
         default:
            peramt=amount/ntargets;
            break;
         }
         /*
         keep the rolled strength: ability slots without a value of their own
         use it
         */
         roll=amount;
         rollper=peramt;
         /* sysop debug: show the numbers behind the roll */
         if (uflags[casternum].debug == DBG_ON) {
            prf("Min/Max %d/%d -- Spell Min/Max %d/%d  (%d/%d)\r",
                minv,maxv,spl->minval,spl->maxval,amount,peramt);
            tell_user(casternum);
         }
         /*
         first pass: the "Remove spell" and "Terminate Spell" abilities take
         the spell they name off the target(s) before anything else happens
         */
         for (j=0 ; j < NRECABILS ; j++) {
            if (spl->abilities[j] != ABL_REMOVESPELL
             && spl->abilities[j] != ABL_TERMSPELL) {
               continue;
            }
            /* nothing to remove if the slot names no spell */
            remnum=spl->abilvals[j];
            if (remnum == 0) {
               continue;
            }
            /* sysop debug: say which spell is being removed */
            if (uflags[casternum].debug == DBG_ON) {
               prf("Removing spell %d\r",remnum);
               tell_user(casternum);
            }
            /*
            who loses the spell: every valid player in the area, or the caster
            himself
            */
            switch (spl->target) {
            /* aimed at an area */
            case TGT_DIVAREA:
            case TGT_DIVAREAINCL:
            case TGT_DIVATTACK:
            case TGT_DIVPARTY:
            case TGT_FULLAREA:
            case TGT_FULLATTACK:
            case TGT_FULLPARTY:
               /* area spell: walk through all users */
               for (i=0 ; i < nterms ; i++) {
                  if (!user_is_in_game(i)) {
                     continue;
                  }
                  tplr=get_player(i);
                  /*
                  sysop debug: say who is being looked at ("XXX" if there is no
                  record)
                  */
                  if (uflags[casternum].debug == DBG_ON) {
                     prf("Looking at %s\r",tplr != NULL
                         ? tplr->firstname : "XXX");
                     tell_user(casternum);
                  }
                  if (tplr == NULL) {
                     continue;
                  }
                  /*
                  only players the spell may hit, that count_valid_targets()
                  marked as area targets and that stand in the caster's room
                  */
                  if (!is_valid_target(spl,plr,tplr,casternum,i,&evil)) {
                     continue;
                  }
                  if (!(tplr->status2&ST2_AREATARGET)) {
                     continue;
                  }
                  if (tplr->room == plr->room && tplr->map == plr->map) {
                     int k;

                     /*
                     look for the spell among the player's ten active spells
                     */
                     for (k=0 ; k < NSPELLCAST ; k++) {
                        if (tplr->spells[k] != remnum) {
                           continue;
                        }
                        /*
                        spell record found: announce the spell once, then
                        clear the slot and run the end-of-spell effects (the
                        last argument lets "Remove spell" start the target's
                        "Cast on ending" spell, "Terminate Spell" never
                        does)
                        */
                        spl2=get_spell_data(tplr->spells[k]);
                        if (spl2 != NULL) {
                           if (!told) {
                              display_spell_success(casternum,casternum,spl,
                                 plr,tplr->firstname,amount);
                           }
                           told=1;
                           spl2=get_spell_data(tplr->spells[k]);
                           val=tplr->spellvals[k];
                           tplr->spells[k]=0;
                           tplr->spellvals[k]=0;
                           tplr->spellrnds[k]=0;
#ifdef GCWINNT
                           perform_spell_termination_player_upkeep(i,tplr,spl2,val,
                              spl->abilities[j] == ABL_REMOVESPELL);
#else
                           perform_spell_termination_player(i,tplr,spl2,val,
                              spl->abilities[j] == ABL_REMOVESPELL);
#endif
                           calculate_secondary_stats(i,CALC_KEEPCUR);
                           tplr->status2&=~ST2_AREATARGET;
                        }
                        else {
                           /*
                           the spell no longer exists: just empty the slot
                           */
                           tplr->spells[k]=0;
                           tplr->spellvals[k]=0;
                           tplr->spellrnds[k]=0;
                        }
                     }
                  }
               }
               /*
               the area is done: the caster is the target again and the next
               ability is announced afresh
               */
               tplr=plr;
               told=0;
               break;
            /* aimed at the caster himself */
            case TGT_SELF:
            case TGT_SELFORSINGLE:
            case TGT_ANY:
               {
                  /*
                  a spell on oneself: only the caster's own active spells are
                  searched
                  */
                  int k;

                  for (k=0 ; k < NSPELLCAST ; k++) {
                     if (tplr->spells[k] == 0) {
                        continue;
                     }
                     if (tplr->spells[k] != remnum) {
                        continue;
                     }
                     spl2=get_spell_data(tplr->spells[k]);
                     if (spl2 != NULL) {
                        if (!told) {
                           display_spell_success(casternum,casternum,spl,plr,
                              tplr->firstname,amount);
                        }
                        spl2=get_spell_data(tplr->spells[k]);
                        val=tplr->spellvals[k];
                        tplr->spells[k]=0;
                        tplr->spellvals[k]=0;
                        tplr->spellrnds[k]=0;
#ifdef GCWINNT
                        perform_spell_termination_player_upkeep(casternum,tplr,spl2,
                           val,spl->abilities[j] == ABL_REMOVESPELL);
#else
                        perform_spell_termination_player(casternum,tplr,spl2,
                           val,spl->abilities[j] == ABL_REMOVESPELL);
#endif
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                        /*
                        the first match ends the whole cast successfully: the
                        spell's other abilities are not applied.  (sic) The
                        area version above goes on to the next ability
                        */
                        return(1);
                     }
                     else {
                        tplr->spells[k]=0;
                        tplr->spellvals[k]=0;
                        tplr->spellrnds[k]=0;
                     }
                  }
               }
               break;
            default:
               break;
            }
         }
         /*
         second pass: apply every ability of the spell, one slot at a time
         */
         for (i=0 ; i < NRECABILS ; i++) {
            /* a slot without a value of its own uses the rolled strength */
            if (spl->abilvals[i] == 0) {
               amount=roll;
               peramt=rollper;
            }
            else {
               amount=spl->abilvals[i];
               peramt=spl->abilvals[i];
            }
            /*
            sysop debug: show the ability's name and strength. (sic) The test
            lets ability numbers up to 190 through, but abilnames[] has only
            189 entries (0 to 188)
            */
#ifdef GCWINNT
            if (uflags[casternum].debug == DBG_ON
             && spl->abilities[i] <= 190
             && spl->abilities[i] != 0) {
#else
            if (uflags[casternum].debug == DBG_ON
             && (unsigned)spl->abilities[i] <= 190
             && spl->abilities[i] != 0) {
#endif
               prf(ANSI_CLRLINE);
               prf("%s (%d/%d)\r",abilnames[spl->abilities[i]],
                   amount,peramt);
               tell_user(casternum);
            }
            /* apply the ability; checks and markers do nothing here */
            switch (spl->abilities[i]) {
            default:
               /*
               an ability with no action of its own is a lasting effect
               (defence, stealth, stat changes and so on) that other code
               applies while the spell is active: put the spell on the caster,
               or on the whole room; with no duration there is nothing to keep
               and the spell is silly
               */
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            case ABL_NONE:
            case ABL_KILLDEAD:
            case ABL_DETECTMAGIC:
            case ABL_EVILINCOMBAT:
            case ABL_AFFECTSANIMAL:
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
            case ABL_NONMAGICAL:
            case ABL_TERMSPELL:
               /*
               ability numbers that only mark or describe the spell (alignment
               tests, messages, evil in combat, ...) do nothing when it is cast
               */
               break;
            case ABL_TEXTBLOCK:
               /*
               Trigger Text Block: run the scripted text block numbered
               "amount" as a special command for the caster
               */
#ifdef GCWINNT
               perform_text_block_as_special_command(casternum,(long)amount);
#else
               perform_text_block_as_special_co(casternum,(long)amount);
#endif
               if (!told) {
                  display_spell_success(casternum,casternum,spl,plr,
                     tplr->firstname,amount);
               }
               told=1;
               break;
            /*
            Clear Item: remove the item numbered "amount" from the caster's
            room
            */
            case ABL_CLEARITEM:
               erase_item_from_room(plr->room,plr->map,(long)amount);
               break;
            case ABL_TELEPORTROOM:
               /*
               Teleport Room and Teleport Map only remember the destination;
               the move happens after all abilities are applied, when both are
               set
               */
               teleportroom=amount;
               break;
            case ABL_TELEPORTMAP:
               teleportmap=amount;
               break;
            case ABL_REMOVECURSE:
               /*
               Remove Curse works on one target only; an area spell with it
               makes no sense
               */
               switch (spl->target) {
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant spell on oneself: take off every worn item that is
                     cursed, or whose Major Curse level the caster has outgrown
                     (the 1 forces it off)
                     */
                     int k,curselvl;

                     /* announce the spell once */
                     if (!told) {
                        display_spell_success(casternum,casternum,spl,plr,
                           tplr->firstname,amount);
                     }
                     told=1;
                     /* check every worn slot */
                     for (k=0 ; k < NWORN ; k++) {
                        if (tplr->worn[k] == 0) {
                           continue;
                        }
                        itm=get_item_data(tplr->worn[k]);
                        if (itm != NULL) {
                           curselvl=get_item_ability_value(ABL_MAJORCURSE,0L,
                              itm);
                           if (item_has_ability(ABL_CURSED,0L,itm)
                            || (curselvl > 0 && plr->level > curselvl)) {
                              remove_armour(casternum,itm->name,1);
                           }
                        }
                     }
                     /*
                     the wielded weapon gets the same test.  (sic) The item is
                     looked up with tplr->worn[k] where k is one past the last
                     slot (NWORN), which reads past the end of worn[] instead
                     of using tplr->weapon
                     */
                     if (tplr->weapon != 0) {
                        itm=get_item_data(tplr->worn[k]);
                        if (itm != NULL) {
                           curselvl=get_item_ability_value(ABL_MAJORCURSE,0L,
                              itm);
                           if (item_has_ability(ABL_CURSED,0L,itm)
                            || (curselvl > 0 && plr->level > curselvl)) {
                              remove_armour(casternum,itm->name,1);
                           }
                        }
                     }
                  }
                  else {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  break;
               }
               break;
            case ABL_FREEDOM:
               /* Freedom: frees the target from Hold Person and Paralyze */
               switch (spl->target) {
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant spell on oneself: end every active spell that
                     holds or paralyses the caster
                     */
                     int k;

                     if (!told) {
                        display_spell_success(casternum,casternum,spl,plr,
                           tplr->firstname,amount);
                     }
                     told=1;
                     for (k=0 ; k < NSPELLCAST ; k++) {
                        if (tplr->spells[k] == 0) {
                           continue;
                        }
                        spl2=get_spell_data(tplr->spells[k]);
                        if (spl2 != NULL) {
                           int m;
                           /*
                           look through the abilities of each active spell
                           */
                           char found;

                           found=0;
                           for (m=0 ; !found && m < NRECABILS ; m++) {
                              switch (spl2->abilities[m]) {
                              default:
                                 break;
                              case ABL_HOLDPERSON:
                              case ABL_PARALYZE:
                                 val=tplr->spellvals[k];
                                 tplr->spells[k]=0;
                                 tplr->spellvals[k]=0;
                                 tplr->spellrnds[k]=0;
#ifdef GCWINNT
                                 perform_spell_termination_player_upkeep(casternum,
                                    tplr,spl2,val,1);
#else
                                 perform_spell_termination_player(casternum,
                                    tplr,spl2,val,1);
#endif
                                 found=1;
                                 break;
                              }
                           }
                        }
                        else {
                           tplr->spells[k]=0;
                           tplr->spellvals[k]=0;
                           tplr->spellrnds[k]=0;
                        }
                     }
                  }
                  else {
                     /* a lasting Freedom spell is simply put on the caster */
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            case ABL_DISPELMAGIC:
               /*
               Dispel Magic: instant spell on oneself; "amount" names an
               ability number, and every active spell with that ability ends
               (-1 ends all of them)
               */
               switch (spl->target) {
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
               case TGT_FULLPARTY:
                  if (spl->duration == 0) {
                     int k;

                     if (!told) {
                        display_spell_success(casternum,casternum,spl,plr,
                           tplr->firstname,amount);
                     }
                     told=1;
                     for (k=0 ; k < NSPELLCAST ; k++) {
                        if (tplr->spells[k] == 0) {
                           continue;
                        }
                        spl2=get_spell_data(tplr->spells[k]);
                        if (spl2 != NULL) {
                           if (amount == -1 || spell_has_ability(amount,0,
                              spl2)) {
                              val=tplr->spellvals[k];
                              tplr->spells[k]=0;
                              tplr->spellvals[k]=0;
                              tplr->spellrnds[k]=0;
#ifdef GCWINNT
                              perform_spell_termination_player_upkeep(casternum,tplr,
                                 spl2,val,1);
#else
                              perform_spell_termination_player(casternum,tplr,
                                 spl2,val,1);
#endif
                           }
                        }
                        else {
                           tplr->spells[k]=0;
                           tplr->spellvals[k]=0;
                           tplr->spellrnds[k]=0;
                        }
                     }
                  }
                  else {
                     /*
                     Dispel Magic must be instant; with a duration it is silly
                     */
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  break;
               default:
                  break;
               }
               break;
            case ABL_DAMAGENOARMOUR:
               /* Damage Ignoring Armour */
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant damage to oneself earns no experience; the damage
                     is scaled by the caster's spell damage bonus
                     */
                     exp=0;
                     dmg=scale_spell_amount(amount,plr);
                     tplr->hp-=dmg;
                     /* tell the caster once */
                     if (!told) {
                        display_spell_success(casternum,casternum,spl,plr,
                           tplr->firstname,dmg);
                     }
                     told=1;
                     /*
                     a dead target pays out its experience; a hit that only
                     brings the hit points to zero or below knocks the target
                     out
                     */
                     if (check_kill_user(tplr,casternum)) {
                        distribute_experience(casternum,(long)exp,casternum,
                           NOMONSTER,plr->room,plr->map);
                     }
                     else if (tplr->hp <= 0 && tplr->hp+dmg > 0) {
                        knock_out_user(-1,tplr);
                     }
                  }
                  else {
                     /* a lasting version of the spell is put on the caster */
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* instant spell on an area: first the players */
                  if (spl->duration == 0) {
                     int k;

                     /*
                     walk through all users: everybody but the caster, unless
                     the spell includes the caster ("incl. you") or is a party
                     spell
                     */
                     for (k=0 ; k < nterms ; k++) {
                        if ((k != casternum || spl->target == TGT_DIVAREAINCL
                          || spl->target == TGT_FULLPARTY
                          || spl->target == TGT_DIVPARTY)
                         && user_is_in_game(k)) {
                           tplr=get_player(k);
                           if (tplr == NULL) {
                              continue;
                           }
                           /*
                           only players the spell may hit, that are marked as
                           area targets and stand in the caster's room
                           */
                           if (is_valid_target(spl,plr,tplr,casternum,k,&evil)
                           && (tplr->status2&ST2_AREATARGET)
                           && tplr->room == plr->room
                           && tplr->map == plr->map) {
                              /*
                              no experience is paid for player kills with this
                              spell
                              */
                              exp=0;
                              /*
                              a caster who has evil warnings on leaves hidden
                              players alone when the act would be evil, since
                              he was not told whom he would hit *(inferred)*
                              */
                              if (evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                               && (plr->settings&PS_EVILWARN)
                               && tplr->hidden) {
                                 continue;
                              }
                              /*
                              the victim's share: the divided strength less his
                              resistance to the element
                              */
                              share=(long)peramt*(100
                                 -(long)get_spell_random_modifier(spl,
                                 tplr))/100;
                              tplr->hp-=share;
                              if (!told) {
                                 display_spell_success(casternum,k,spl,plr,
                                    tplr->firstname,share);
                              }
                              /*
                              a dead player pays out nothing (exp is 0); a hit
                              that only brings him to zero hit points or below
                              knocks him out.  (sic) The knock-out test adds
                              peramt, not the reduced share
                              */
                              if (check_kill_user(tplr,k)) {
                                 distribute_experience(casternum,(long)exp,k,
                                    NOMONSTER,plr->room,plr->map);
                              }
                              else if (tplr->hp <= 0 && tplr->hp+peramt > 0) {
                                 knock_out_user(-1,tplr);
                              }
                           }
                        }
                     }
                     /*
                     spells that reach a whole area also hit the monsters in
                     the room
                     */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        /* walk through the room's monster slots */
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           /* only monsters the spell may hit */
                           if (!is_valid_monster_target(spl,plr,
                              rm->monsters[j],&evil,1)) {
                              continue;
                           }
                           mon=get_monster_data(rm->monsters[j]);
                           immune=0;
                           /*
                           (sic) This loop is meant to protect living monsters
                           from Kill Dead, but it tests spl->abilities[i], the
                           ability being applied now (never Kill Dead here),
                           instead of spl->abilities[a], so it never triggers
                           */
                           for (a=0 ; a < NRECABILS ; a++) {
                              if (spl->abilities[i] == ABL_KILLDEAD) {
                                 kmon=get_known_monster_data(mon->knownnum);
                                 if (!kmon->undead) {
                                    prf("Your spell has no effect on %s.\r",
                                       mon->name);
                                    tell_user(casternum);
                                    immune=1;
                                 }
                              }
                           }
                           /*
                           (sic) the record is tested for NULL only after it
                           was used above
                           */
                           if (mon == NULL) {
                              continue;
                           }
                           if (immune) {
                              continue;
                           }
                           /* the monster's magic resistance, at least 1 */
                           kmon=get_known_monster_data(mon->knownnum);
                           mon->dirty=1;
                           mr=get_monster_ability_value(ABL_MAGICRESIST,0L,mon,
                              kmon)+kmon->magicres;
                           mr=(mr < 1) ? 1 : mr;
                           /*
                           resistance roll; (sic) resroll can never exceed 999,
                           so the monster never resists and the chance worked
                           out in reschance is not used
                           */
                           resroll=genrdn(1,100);
                           reschance=(mr/2 > MAXCHANCE) ? MAXCHANCE : mr/2;
                           if (resroll > 999) {
                              if (!told) {
                                 display_spell_success(casternum,-1,spl,plr,
                                    mon->name,peramt);
                              }
                              told=1;
                              prf(ANSI_CLRLINE ANSI_LTCYAN);
                              prf("The %s resists your spell!\r",mon->name);
                              tell_user(casternum);
                              peramt=0;
                           }
                           else {
                              if (!told) {
                                 display_spell_success(casternum,-1,spl,plr,
                                    mon->name,peramt);
                              }
                              told=1;
                              /* the monster loses the full divided strength */
                              mon->hp-=peramt;
                           }
                           /*
                           remember the monster's numbers: the active record is
                           gone once it is dead
                           */
                           monnum=mon->number;
                           knownnum=mon->knownnum;
                           /*
                           killed: the caster gets the monster's experience
                           (its exp times its level, 1 if its record is
                           missing) and auto-combat against it ends
                           */
                           if (check_kill_monster(mon,casternum)) {
                              kmon=get_known_monster_data(knownnum);
                              distribute_experience(casternum,
                                 kmon != NULL ? kmon->exp*kmon->level : 1L,
                                 NOUSER,monnum,plr->room,plr->map);
                              kill_autocombat_against_monster((int)monnum);
                           }
                           /*
                           a monster that survives may start to follow the
                           caster; followpct is its chance in percent
                           *(inferred: it turns on him)*
                           */
                           else if (mon->montype != MTYPE_ANGEL) {
                              if (genrdn(1,100) < mon->followpct) {
                                 mon->dirty=1;
                                 strcpy(mon->following,plr->firstname);
                                 mon->friendly=0;
                              }
                           }
                           /*
                           an angel that follows the caster stops being
                           friendly to him *(inferred)*
                           */
                           else if (sameas(mon->following,plr->firstname)) {
                              mon->friendly=0;
                           }
                        }
                     }
                     /* the area has been told */
                     told=1;
                  }
                  else {
                     /* a lasting version of the spell goes on the room */
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            case ABL_DAMAGEARMOUR:
               /*
               Inflict Damage on Armour: damage that the target's magic
               resistance (mr) can reduce
               */
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  /* on oneself: add the caster's spell damage bonus */
                  amount=get_user_ability_value(ABL_SPELLDAMAGE,-1,plr,0,
                     NULL)*amount/100+amount;
                  dmg=0;
                  /*
                  percentage of the damage the target's magic resistance takes
                  off: with Anti Magic half of it (0 to 75), otherwise half of
                  what it has above 50 (0 to 50)
                  */
                  if (user_has_ability(ABL_ANTIMAGIC,-1,tplr)) {
                     dmg=tplr->mr/2;
                     if (dmg > MRCUT_ANTIMAG) {
                        dmg=MRCUT_ANTIMAG;
                     }
                     else if (dmg < 0) {
                        dmg=0;
                     }
                  }
                  else {
                     if (tplr->mr-MR_NEUTRAL > 0) {
                        dmg=(tplr->mr-MR_NEUTRAL)/2;
                     }
                     if (dmg > MRCUT_MAX) {
                        dmg=MRCUT_MAX;
                     }
                  }
                  /*
                  no reduction: a target with Anti Magic takes the full damage,
                  any other takes extra damage of (50 - mr) percent
                  */
                  if (dmg == 0) {
                     if (user_has_ability(ABL_ANTIMAGIC,-1,tplr)) {
                        dmg=amount;
                     }
                     else {
                        dmg=MR_NEUTRAL-tplr->mr;
                        dmg=amount*dmg/100+amount;
                     }
                  }
                  else {
                     /* otherwise the damage is reduced by that percentage */
                     dmg=amount-amount*dmg/100;
                  }
                  /* apply the damage and tell the caster once */
                  tplr->hp-=dmg;
                  if (!told) {
                     display_spell_success(casternum,casternum,spl,plr,
                        tplr->firstname,dmg);
                  }
                  told=1;
                  /*
                  a dead target pays no experience; a hit that only brings the
                  hit points to zero or below knocks the target out
                  */
                  if (check_kill_user(tplr,casternum)) {
                     distribute_experience(casternum,0L,casternum,NOMONSTER,
                        plr->room,plr->map);
                  }
                  else if (tplr->hp <= 0 && tplr->hp+dmg > 0) {
                     knock_out_user(-1,tplr);
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* the same for every player in the area */
                  {
                     int k;

                     /* walk through all users */
                     for (k=0 ; k < nterms ; k++) {
                        if (!user_is_in_game(k)) {
                           continue;
                        }
                        tplr=get_player(k);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,k,&evil)) {
                           continue;
                        }
                        exp=0;
                        if (evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN)
                         && tplr->hidden) {
                           continue;
                        }
                        /*
                        the target's share, less his resistance to the element
                        */
                        amount=(long)peramt*(100
                           -(long)get_spell_random_modifier(spl,tplr))/100;
                        /*
                        (sic) in this version dmg is not cleared first, so a
                        target without Anti Magic and with mr of 50 or less
                        keeps the previous target's value
                        */
                        if (user_has_ability(ABL_ANTIMAGIC,-1,tplr)) {
                           dmg=tplr->mr/2;
                           if (dmg > MRCUT_ANTIMAG) {
                              dmg=MRCUT_ANTIMAG;
                           }
                           else if (dmg < 0) {
                              dmg=0;
                           }
                        }
                        else {
                           if (tplr->mr-MR_NEUTRAL > 0) {
                              dmg=(tplr->mr-MR_NEUTRAL)/2;
                           }
                           if (dmg > MRCUT_MAX) {
                              dmg=MRCUT_MAX;
                           }
                        }
                        if (dmg == 0) {
                           if (user_has_ability(ABL_ANTIMAGIC,-1,tplr)) {
                              dmg=amount;
                           }
                           else {
                              dmg=MR_NEUTRAL-tplr->mr;
                              dmg=amount*dmg/100+amount;
                           }
                        }
                        else {
                           dmg=amount-amount*dmg/100;
                        }
                        tplr->hp-=dmg;
                        if (!told) {
                           display_spell_success(casternum,k,spl,plr,
                              tplr->firstname,dmg);
                        }
                        if (check_kill_user(tplr,k)) {
                           distribute_experience(casternum,(long)exp,k,
                              NOMONSTER,plr->room,plr->map);
                        }
                        else if (tplr->hp <= 0 && tplr->hp+peramt > 0) {
                           knock_out_user(-1,tplr);
                        }
                     }
                     /*
                     spells that reach a whole area also hit the monsters in
                     the room
                     */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        /* walk through the room's monster slots */
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           /* only monsters the spell may hit */
                           if (!is_valid_monster_target(spl,plr,
                              rm->monsters[j],&evil,1)) {
                              continue;
                           }
                           mon=get_monster_data(rm->monsters[j]);
                           immune=0;
                           /*
                           (sic) the same Kill Dead test as above, which never
                           triggers
                           */
                           for (a=0 ; a < NRECABILS ; a++) {
                              if (spl->abilities[i] == ABL_KILLDEAD) {
                                 kmon=get_known_monster_data(mon->knownnum);
                                 if (!kmon->undead) {
                                    prf("Your spell has no effect on %s.\r",
                                       mon->name);
                                    tell_user(casternum);
                                    immune=1;
                                 }
                              }
                           }
                           /*
                           (sic) the record is tested for NULL only after it
                           was used above
                           */
                           if (mon == NULL) {
                              continue;
                           }
                           /*
                           a monster takes the damage reduced by its own magic
                           resistance
                           */
                           if (!immune) {
                              int mres;
                              struct monster *km;

                              /* the monster's magic resistance, at least 1 */
                              mres=0;
                              km=get_known_monster_data(mon->knownnum);
                              if (km != NULL) {
                                 mres=get_monster_ability_value(
                                    ABL_MAGICRESIST,0L,mon,km)+km->magicres;
                                 mres=(mres < 1) ? 1 : mres;
                              }
                              /*
                              (sic) the caster's spell damage bonus is added to
                              "amount" again for every monster, so it compounds
                              from one monster to the next
                              */
                              amount=get_user_ability_value(ABL_SPELLDAMAGE,-1,
                                 plr,0,NULL)*amount/100+amount;
                              dmg=0;
                              /*
                              how much of the damage the monster's resistance
                              takes off (worked out as for a player above)
                              */
                              if (monster_has_ability(ABL_ANTIMAGIC,0,mon,
                                 km)) {
                                 dmg=mres/2;
                                 if (dmg > MRCUT_ANTIMAG) {
                                    dmg=MRCUT_ANTIMAG;
                                 }
                                 else if (dmg < 0) {
                                    dmg=0;
                                 }
                              }
                              else {
                                 if (mres-MR_NEUTRAL > 0) {
                                    dmg=(mres-MR_NEUTRAL)/2;
                                 }
                                 if (dmg > MRCUT_MAX) {
                                    dmg=MRCUT_MAX;
                                 }
                              }
                              if (dmg == 0) {
                                 if (monster_has_ability(ABL_ANTIMAGIC,0,mon,
                                    km)) {
                                    dmg=amount;
                                 }
                                 else {
                                    dmg=MR_NEUTRAL-mres;
                                    dmg=amount*dmg/100+amount;
                                 }
                              }
                              else {
                                 dmg=amount-amount*dmg/100;
                              }
                              /*
                              the monster's record is marked as changed.  (sic)
                              The resistance is fetched again below and used
                              even if km is NULL, the chance is worked out as
                              a tenth of it (the other copies use a half),
                              and the roll can never exceed 999, so the
                              monster never resists
                              */
                              mon->dirty=1;
                              mres=get_monster_ability_value(ABL_MAGICRESIST,
                                 0L,mon,km)+km->magicres;
                              mres=(mres < 1) ? 1 : mres;
                              resroll=genrdn(1,100);
                              reschance=(mres/10 > MAXCHANCE) ? MAXCHANCE
                                 : mres/10;
                              if (resroll > 999) {
                                 if (!told) {
                                    display_spell_success(casternum,-1,spl,plr,
                                       mon->name,dmg);
                                 }
                                 told=1;
                                 prf(ANSI_CLRLINE ANSI_LTCYAN);
                                 prf("The %s resists your spell!\r",mon->name);
                                 tell_user(casternum);
                                 dmg=0;
                              }
                              else {
                                 if (!told) {
                                    display_spell_success(casternum,-1,spl,plr,
                                       mon->name,dmg);
                                 }
                                 told=1;
                                 /* the monster loses the hit points */
                                 mon->hp-=dmg;
                              }
                              /*
                              remember the monster's numbers: the active record
                              is gone once it is dead
                              */
                              knownnum=mon->knownnum;
                              monnum=mon->number;
                              /*
                              killed: the caster gets the monster's experience
                              and auto-combat against it ends
                              */
                              if (check_kill_monster(mon,casternum)) {
                                 km=get_known_monster_data(knownnum);
                                 distribute_experience(casternum,
                                    km != NULL ? km->exp*km->level : 1L,NOUSER,
                                    monnum,plr->room,plr->map);
                                 kill_autocombat_against_monster((int)monnum);
                              }
                              /*
                              a surviving monster may start to follow the
                              caster (see above)
                              */
                              else if (mon->montype != MTYPE_ANGEL) {
                                 if (genrdn(1,100) < mon->followpct) {
                                    mon->dirty=1;
                                    strcpy(mon->following,plr->firstname);
                                    mon->friendly=0;
                                 }
                              }
                              else if (sameas(mon->following,plr->firstname)) {
                                 mon->friendly=0;
                              }
                           }
                        }
                     }
                     /* the area has been told */
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Enslave Creature has no meaning in this engine */
            case ABL_ENSLAVE:
               silly_spell(casternum,spl,SK_NONE);
               break;
            /*
            Steal Hit Points: takes hit points from the targets and gives them
            to the caster; only as an instant area spell
            */
            case ABL_STEALHP:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  /* stealing from oneself makes no sense */
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* instant spell on an area: first the players */
                  if (spl->duration == 0) {
                     int k;

                     /* walk through all users */
                     for (k=0 ; k < nterms ; k++) {
                        if (!user_is_in_game(k)) {
                           continue;
                        }
                        tplr=get_player(k);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,k,&evil)) {
                           continue;
                        }
                        /*
                        no experience is paid for player kills with this spell
                        */
                        exp=0;
                        if (evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN)
                         && tplr->hidden) {
                           continue;
                        }
                        /*
                        the victim's share, less his resistance to the element
                        */
                        share=(long)peramt*(100
                           -(long)get_spell_random_modifier(spl,tplr))/100;
                        /*
                        the caster gains what the victim loses, up to his own
                        maximum
                        */
                        tplr->hp-=share;
                        plr->hp+=share;
                        if (plr->hp > plr->maxhp) {
                           plr->hp=plr->maxhp;
                        }
                        if (!told) {
                           display_spell_success(casternum,k,spl,plr,
                              tplr->firstname,share);
                        }
                        /*
                        a dead player pays out nothing; a hit that only brings
                        him to zero hit points or below knocks him out.  (sic)
                        The knock-out test adds peramt, not the reduced share
                        */
                        if (check_kill_user(tplr,k)) {
                           distribute_experience(casternum,(long)exp,k,
                              NOMONSTER,plr->room,plr->map);
                        }
                        else if (tplr->hp <= 0 && tplr->hp+peramt > 0) {
                           knock_out_user(-1,tplr);
                        }
                     }
                     /* then the monsters in the room */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           if (!is_valid_monster_target(spl,plr,
                              rm->monsters[j],&evil,1)) {
                              continue;
                           }
                           mon=get_monster_data(rm->monsters[j]);
                           /* skip a monster whose record is missing */
                           if (mon == NULL) {
                              continue;
                           }
                           mon->dirty=1;
                           /*
                           the monster's magic resistance, at least 1.  (sic)
                           kmon is not fetched for this monster, so the
                           previous monster's known record (or nothing) is used
                           here
                           */
                           mr=get_monster_ability_value(ABL_MAGICRESIST,0L,mon,
                              kmon)+kmon->magicres;
                           mr=(mr < 1) ? 1 : mr;
                           resroll=genrdn(1,100);
                           reschance=(mr/2 > MAXCHANCE) ? MAXCHANCE : mr/2;
                           /*
                           the monster resists when the roll is at or under
                           half its magic resistance (at most 98)
                           */
                           if (resroll <= reschance) {
                              if (!told) {
                                 display_spell_success(casternum,-1,spl,plr,
                                    mon->name,peramt);
                              }
                              /*
                              resisted: the caster is told and the damage is
                              cancelled.  (sic) peramt stays 0 for the monsters
                              after it as well
                              */
                              told=1;
                              prf(ANSI_CLRLINE ANSI_LTCYAN);
                              prf("The %s resists your spell!\r",mon->name);
                              tell_user(casternum);
                              peramt=0;
                           }
                           else {
                              if (!told) {
                                 display_spell_success(casternum,-1,spl,plr,
                                    mon->name,peramt);
                              }
                              told=1;
                              /*
                              the monster loses the hit points and the caster
                              gains them, up to his maximum
                              */
                              mon->hp-=peramt;
                              plr->hp+=peramt;
                              if (plr->hp > plr->maxhp) {
                                 plr->hp=plr->maxhp;
                              }
                           }
                           /*
                           remember the monster's numbers: the active record is
                           gone once it is dead
                           */
                           knownnum=mon->knownnum;
                           monnum=mon->number;
                           /*
                           killed: the caster gets the monster's experience and
                           auto-combat against it ends
                           */
                           if (check_kill_monster(mon,casternum)) {
                              kmon=get_known_monster_data(knownnum);
                              distribute_experience(casternum,
                                 kmon != NULL ? kmon->exp*kmon->level : 1L,
                                 NOUSER,monnum,plr->room,plr->map);
                              kill_autocombat_against_monster((int)monnum);
                           }
                           /*
                           a surviving monster may start to follow the caster
                           (see above)
                           */
                           else if (mon->montype != MTYPE_ANGEL) {
                              if (genrdn(1,100) < mon->followpct) {
                                 mon->dirty=1;
                                 strcpy(mon->following,plr->firstname);
                                 mon->friendly=0;
                              }
                           }
                           else if (sameas(mon->following,plr->firstname)) {
                              mon->friendly=0;
                           }
                        }
                     }
                     /* the area has been told */
                     told=1;
                  }
                  else {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  break;
               default:
                  break;
               }
               break;
            /*
            Alter Energy Level: an instant spell adds to the target's combat
            energy, a lasting one goes on the caster
            */
            case ABL_ENERGY:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant: the target's combat energy goes up by the amount
                     */
                     tplr->energy+=amount;
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  if (spl->duration == 0) {
                     int k;

                     /* instant spell on an area: first the players */
                     for (k=0 ; k < nterms ; k++) {
                        if (!user_is_in_game(k)) {
                           continue;
                        }
                        tplr=get_player(k);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,k,&evil)) {
                           continue;
                        }
                        /* no experience is involved */
                        exp=0;
                        if (evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN)
                         && tplr->hidden) {
                           continue;
                        }
                        /*
                        each player's share, less his resistance to the element
                        */
                        share=(long)peramt*(100
                           -(long)get_spell_random_modifier(spl,tplr))/100;
                        /* the player's combat energy goes up by his share */
                        tplr->energy+=share;
                        if (!told) {
                           display_spell_success(casternum,k,spl,plr,
                              tplr->firstname,share);
                        }
                        /* (only matters for a player who was already dead) */
                        if (check_kill_user(tplr,k)) {
                           distribute_experience(casternum,(long)exp,k,
                              NOMONSTER,plr->room,plr->map);
                        }
                     }
                     /* then the monsters in the room */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        for (j=0 ; j < NROOMMONS ; j++) {
                           /*
                           every monster the spell may hit gets the full
                           divided strength
                           */
                           if (rm->monsters[j] != 0
                            && is_valid_monster_target(spl,plr,rm->monsters[j],
                               &evil,1)) {
                              mon=get_monster_data(rm->monsters[j]);
                              if (mon != NULL) {
                                 mon->dirty=1;
                                 mon->energy+=peramt;
                              }
                           }
                        }
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Summon Creature */
            case ABL_SUMMON:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  /*
                  instant spell on oneself: a monster (number "amount" in the
                  known-monster list) appears in the room; the caster is told
                  that "everyone" was affected
                  */
                  if (spl->duration == 0) {
                     if (!told) {
                        display_spell_success(casternum,-1,spl,plr,"everyone",
                           amount);
                     }
                     /*
                     the new monster follows the caster as his friendly,
                     charmed servant.  The arguments of generate_monster():
                     this room, any generation type (-1), the monster
                     number "amount", any generation index (0 to
                     ANYGENIDX), no owner (-1), not an ally (0), and force
                     (1) so that the room's spawn limits are ignored
                     */
                     newmon=generate_monster(plr->room,plr->map,-1,
                        (long)amount,0,ANYGENIDX,-1,0,1);
                     if (newmon > 0L) {
                        mon=get_monster_data(newmon);
                        if (mon != NULL) {
                           strcpy(mon->following,plr->firstname);
                           mon->friendly=1;
                           mon->flags|=AMF_CHARMED;
                        }
                     }
                  }
                  else {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  break;
               /* a summon cannot be aimed at an area */
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Hunger */
            case ABL_HUNGER:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /* instant: the target's hunger changes by the amount */
                     tplr->hunger+=amount;
                     if (!told) {
                        /*
                        (sic) the target number passed is i, the index of the
                        ability slot, not a user number
                        */
                        display_spell_success(casternum,i,spl,plr,
                           tplr->firstname,peramt);
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* an instant area spell of this kind does nothing */
                  if (spl->duration == 0) {
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Alter Thirst */
            case ABL_THIRST:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /* instant: the target's thirst changes by the amount */
                     tplr->thirst+=amount;
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* an instant area spell of this kind does nothing */
                  if (spl->duration == 0) {
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Heal */
            case ABL_HEAL:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant: heal the caster, but not above his maximum hit
                     points
                     */
                     if (plr->hp+amount > plr->maxhp) {
                        amount=plr->maxhp-plr->hp;
                     }
                     plr->hp+=amount;
                     if (!told) {
                        /*
                        the message shows the rolled strength, not the amount
                        actually healed
                        */
                        display_spell_success(casternum,-1,spl,plr,
                           plr->firstname,roll);
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* "Divided Area Not You" needs somebody else in the room */
                  if (nplayers <= 1 && spl->target == TGT_DIVAREA) {
                     prf("You are the only one in the room!\r");
                     tell_user(casternum);
                  }
                  /* instant spell on an area: heal every valid player */
                  else if (spl->duration == 0) {
                     for (n=0 ; n < nterms ; n++) {
                        if (!user_is_in_game(n)) {
                           continue;
                        }
                        tplr=get_player(n);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,n,&evil)) {
                           continue;
                        }
                        /*
                        (the same hidden-player rule as for the damage spells;
                        it can only apply to an evil spell)
                        */
                        if (!(evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN) && tplr->hidden)) {
                           /* hit points gained, up to the maximum */
#ifdef GCWINNT
                           if (tplr->hp+peramt > tplr->maxhp) {
                                gain=tplr->maxhp-tplr->hp;
                           }
                           else {
                                gain=peramt;
                           }
#else
                           gain=(tplr->hp+peramt > tplr->maxhp)
                              ? tplr->maxhp-tplr->hp : peramt;
#endif
                           if (gain < 0) {
                              gain=0;
                           }
                           tplr->hp+=gain;
                           /* tell the caster once */
                           if (!told) {
                              display_spell_success(casternum,n,spl,plr,
                                 tplr->firstname,peramt);
                           }
                        }
                     }
                     /* then the monsters in the room */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           if (!is_valid_monster_target(spl,plr,
                              rm->monsters[j],&evil,1)) {
                              continue;
                           }
                           /*
                           heal the monster by the divided strength, but not
                           above its maximum
                           */
                           mon=get_monster_data(rm->monsters[j]);
                           if (mon != NULL) {
#ifdef GCWINNT
                              if (mon->hp+peramt > mon->maxhp) {
                                   share=mon->maxhp-mon->hp;
                              }
                              else {
                                   share=peramt;
                              }
#else
                              share=(mon->hp+peramt > mon->maxhp)
                                 ? mon->maxhp-mon->hp : peramt;
#endif
                              if (share != 0) {
                                 mon->dirty=1;
                                 mon->hp+=share;
                                 if (!told) {
                                    display_spell_success(casternum,-1,spl,plr,
                                       mon->name,peramt);
                                 }
                                 told=1;
                              }
                           }
                        }
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Heal Mana */
            case ABL_HEALMANA:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant: restore the caster's mana, but not above his
                     maximum
                     */
                     if (plr->mana+amount > plr->maxmana) {
                        amount=plr->maxmana-plr->mana;
                     }
                     plr->mana+=amount;
                     if (plr->mana < 0) {
                        plr->mana=0;
                     }
                     if (!told) {
                        display_spell_success(casternum,-1,spl,plr,
                           plr->firstname,amount);
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* "Divided Area Not You" needs somebody else in the room */
                  if (nplayers <= 1 && spl->target == TGT_DIVAREA) {
                     prf("You are the only one in the room!\r");
                     tell_user(casternum);
                  }
                  else if (spl->duration == 0) {
                     /*
                     instant spell on an area: restore the mana of every valid
                     player
                     */
                     for (n=0 ; n < nterms ; n++) {
                        if (!user_is_in_game(n)) {
                           continue;
                        }
                        tplr=get_player(n);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,n,&evil)) {
                           continue;
                        }
                        if (!(evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN) && tplr->hidden)) {
                           /* mana gained, up to the maximum */
#ifdef GCWINNT
                           if (tplr->mana+peramt > tplr->maxmana) {
                                gain=tplr->maxmana-tplr->mana;
                           }
                           else {
                                gain=peramt;
                           }
#else
                           gain=(tplr->mana+peramt > tplr->maxmana)
                              ? tplr->maxmana-tplr->mana : peramt;
#endif
                           tplr->mana+=gain;
                           if (!told) {
                              display_spell_success(casternum,n,spl,plr,
                                 tplr->firstname,gain);
                           }
                        }
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Poison */
            case ABL_POISON:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  /*
                  a target that is immune to poison is not affected at all
                  */
                  if (!user_has_ability(ABL_POISONIMMUNE,-1,tplr)) {
                     if (spl->duration == 0) {
                        /*
                        the poison level rises to the spell's strength if that
                        is higher (poisons do not add up)
                        */
                        if (tplr->poison < amount) {
                           tplr->poison=amount;
                        }
                        if (!told) {
                           display_spell_success(casternum,casternum,spl,plr,
                              tplr->firstname,amount);
                        }
                        told=1;
                     }
                     else {
                        /*
                        lasting: the poison level is raised at once and the
                        spell stays on the target for its duration
                        */
                        if (tplr->poison < amount) {
                           tplr->poison=amount;
                        }
                        if (!told) {
                           add_cast_spell_to_user(casternum,spl->number,
                              spl->duration,amount,spl,casternum,plr,1);
                        }
                        told=1;
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  /* instant spell on an area: first the players */
                  if (spl->duration == 0) {
                     for (n=0 ; n < nterms ; n++) {
                        if (!user_is_in_game(n)) {
                           continue;
                        }
                        tplr=get_player(n);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,n,&evil)) {
                           continue;
                        }
                        /*
                        players immune to poison are skipped, and so are hidden
                        ones under the evil-warning rule seen above
                        */
                        if (!user_has_ability(ABL_POISONIMMUNE,-1,tplr)
                         && !(evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN) && tplr->hidden)) {
                           if (tplr->poison < peramt) {
                              tplr->poison=peramt;
                           }
                           if (!told) {
                              display_spell_success(casternum,n,spl,plr,
                                 tplr->firstname,peramt);
                           }
                        }
                     }
                     /* then the monsters in the room */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           if (!is_valid_monster_target(spl,plr,
                              rm->monsters[j],&evil,1)) {
                              continue;
                           }
                           mon=get_monster_data(rm->monsters[j]);
                           if (mon == NULL) {
                              continue;
                           }
                           /* monsters immune to poison are skipped */
                           if (monster_has_ability(ABL_POISONIMMUNE,0,mon,
                              NULL)) {
                              continue;
                           }
                           mon->dirty=1;
                           /*
                           the poison level rises to the strength if that is
                           higher
                           */
                           if (mon->poison < amount) {
                              mon->poison=amount;
                           }
                           if (!told) {
                              display_spell_success(casternum,-1,spl,plr,
                                 mon->name,amount);
                           }
                           told=1;
                           /*
                           a monster that survives may start to follow the
                           caster (see above)
                           */
                           if (mon->montype != MTYPE_ANGEL) {
                              if (genrdn(1,100) < mon->followpct) {
                                 mon->dirty=1;
                                 strcpy(mon->following,plr->firstname);
                                 mon->friendly=0;
                              }
                           }
                           else if (sameas(mon->following,plr->firstname)) {
                              mon->friendly=0;
                           }
                        }
                     }
                     told=1;
                  }
                  else {
                     /*
                     lasting area poison: the poison level of every valid
                     player is raised at once (below, the spell is put on the
                     room)
                     */
                     for (n=0 ; n < nterms ; n++) {
                        if (!user_is_in_game(n)) {
                           continue;
                        }
                        tplr=get_player(n);
                        if (tplr == NULL) {
                           continue;
                        }
                        if ((tplr->status2&ST2_AREATARGET)
                        && is_valid_target(spl,plr,tplr,casternum,n,&evil)
                        && !user_has_ability(ABL_POISONIMMUNE,-1,tplr)
                        && !(evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                          && (plr->settings&PS_EVILWARN)
                          && tplr->hidden)) {
                           if (tplr->poison < peramt) {
                              tplr->poison=peramt;
                           }
                        }
                     }
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           if (is_valid_monster_target(spl,plr,rm->monsters[j],
                              &evil,1)) {
                              mon=get_monster_data(rm->monsters[j]);
                              if (mon != NULL
                               && !monster_has_ability(ABL_POISONIMMUNE,0,mon,
                                  NULL)) {
                                 mon->dirty=1;
                                 if (mon->poison < amount) {
                                    mon->poison=amount;
                                 }
                              }
                           }
                        }
                     }
                     /*
                     a lasting area poison also puts the spell on the room
                     */
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /* Cure Poison */
            case ABL_CUREPOISON:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     /*
                     instant: end the caster's poison spell and lower his
                     poison level (not below 0)
                     */
                     terminate_user_poison_spell(casternum,plr);
                     tplr->poison-=amount;
                     if (tplr->poison < 0) {
                        tplr->poison=0;
                     }
                     if (!told) {
                        display_spell_success(casternum,-1,spl,plr,
                           tplr->firstname,peramt);
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_cast_spell_to_user(casternum,spl->number,
                           spl->duration,amount,spl,casternum,plr,1);
                     }
                     told=1;
                  }
                  break;
               /* the same for an area */
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  if (spl->duration == 0) {
                     /*
                     instant spell on an area: every valid player who is not
                     hidden under the evil-warning rule
                     */
                     for (n=0 ; n < nterms ; n++) {
                        if (!user_is_in_game(n)) {
                           continue;
                        }
                        tplr=get_player(n);
                        if (tplr == NULL) {
                           continue;
                        }
                        if (!(tplr->status2&ST2_AREATARGET)) {
                           continue;
                        }
                        if (!is_valid_target(spl,plr,tplr,casternum,n,&evil)) {
                           continue;
                        }
                        if (!user_has_ability(ABL_POISONIMMUNE,-1,tplr)
                         && !(evil && evilspell && (flags&CVTF_ONLYHIDDEN)
                         && (plr->settings&PS_EVILWARN) && tplr->hidden)) {
                           /*
                           end the player's poison spell and lower his level by
                           his share.  (sic) Unlike the single-target case, the
                           level is not kept at 0 or above
                           */
                           terminate_user_poison_spell(n,tplr);
                           tplr->poison-=peramt;
                           if (!told) {
                              display_spell_success(casternum,n,spl,plr,
                                 tplr->firstname,peramt);
                           }
                        }
                     }
                     /* then the monsters in the room */
                     if (spl->target == TGT_DIVAREA
                      || spl->target == TGT_DIVATTACK
                      || spl->target == TGT_FULLATTACK
                      || spl->target == TGT_FULLAREA
                      || spl->target == TGT_DIVAREAINCL) {
                        rm=get_room_data(plr->room,plr->map);
                        if (rm == NULL) {
                           break;
                        }
                        for (j=0 ; j < NROOMMONS ; j++) {
                           if (rm->monsters[j] == 0) {
                              continue;
                           }
                           if (!is_valid_monster_target(spl,plr,
                              rm->monsters[j],&evil,1)) {
                              continue;
                           }
                           mon=get_monster_data(rm->monsters[j]);
                           if (mon != NULL) {
                              mon->dirty=1;
                              /*
                              (sic) the test is inverted: the poison is only
                              lowered when it is below the amount, and then it
                              is clamped at 0
                              */
                              if (mon->poison < amount) {
                                 mon->poison-=amount;
                              }
                              if (mon->poison < 0) {
                                 mon->poison=0;
                              }
                              if (!told) {
                                 display_spell_success(casternum,-1,spl,plr,
                                    mon->name,amount);
                              }
                              told=1;
                           }
                        }
                     }
                     told=1;
                  }
                  else {
                     if (!told) {
                        add_duration_spell_to_room(spl,peramt,casternum);
                     }
                     told=1;
                  }
                  break;
               default:
                  break;
               }
               break;
            /*
            Alter HP: only as a lasting spell; the maximum and the current hit
            points rise while it lasts and the end of the spell takes them away
            again
            */
            case ABL_ALTERHP:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  /* an instant Alter HP makes no sense */
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     /*
                     the spell must take hold first (a copy that is already
                     active is not renewed, so the bonus cannot be stacked);
                     then the maximum and current hit points rise
                     */
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->maxhp=plr->maxhp+amount;
                        plr->hp+=amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Intellect (same pattern as Alter HP) */
            case ABL_INTELLECT:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->intel=plr->intel+amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Wisdom (same pattern; the stat is called wil) */
            case ABL_WISDOM:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->wil=plr->wil+amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Strength (same pattern) */
            case ABL_STRENGTH:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->str=plr->str+amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Health (same pattern) */
            case ABL_HEALTH:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->hea=plr->hea+amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Agility (same pattern) */
            case ABL_AGILITY:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->agi=plr->agi+amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /* Alter Charm (same pattern) */
            case ABL_CHARM:
               switch (spl->target) {
               /* aimed at the caster himself */
               case TGT_SELF:
               case TGT_SELFORSINGLE:
               case TGT_ANY:
                  if (spl->duration == 0) {
                     silly_spell(casternum,spl,SK_NONE);
                  }
                  else {
                     if (told || add_cast_spell_to_user(casternum,spl->number,
                        spl->duration,amount,spl,casternum,plr,0) >= 0) {
                        told=1;
                        plr->cha=plr->cha+amount;
                        calculate_secondary_stats(casternum,CALC_KEEPCUR);
                     }
                  }
                  break;
               /* aimed at an area */
               case TGT_DIVAREA:
               case TGT_DIVAREAINCL:
               case TGT_DIVATTACK:
               case TGT_DIVPARTY:
               case TGT_FULLAREA:
               case TGT_FULLATTACK:
               case TGT_FULLPARTY:
                  silly_spell(casternum,spl,SK_NONE);
                  break;
               default:
                  break;
               }
               break;
            /*
            Cast on ending: an instant spell chains a second spell (the
            one named by the value) once this one has finished
            */
            case ABL_ENDCAST:
               if (spl->duration == 0) {
                  chainspell=amount;
               }
               break;
            /*
            Cast on ending chance: percent chance of that chain, 100 if
            not given
            */
            case ABL_ENDCASTCHANCE:
               chainchance=amount;
               break;
            /*
            Open Door: an instant spell tries to bash open the exits of the
            room; the chance is half of the caster's spellcasting skill less
            the spell's difficulty
            */
            case ABL_OPENDOOR:
               if (spl->duration == 0) {
                  if (bash_room_exits(casternum,rm,
                     (plr->spellcast-spl->diff)/2)
                   && !told) {
                     display_spell_success(casternum,casternum,spl,plr,
                        tplr->firstname,amount);
                  }
                  told=1;
               }
               else {
                  silly_spell(casternum,spl,SK_NONE);
               }
               break;
            }
         }
         /*
         teleport: both destination abilities were given and the map's add-on
         is activated
         */
         if (teleportroom != 0L && teleportmap != 0L
          && is_addon_activated(teleportmap)) {
            /* tell the caster once */
            if (!told) {
               display_spell_success(casternum,casternum,spl,plr,
                  tplr->firstname,amount);
            }
            /* the caster stops dragging anybody along (-1 = nobody) */
            plr->dragging=-1;
            /*
            a Full Party spell takes the whole group along, any other kind only
            the caster
            */
            switch (spl->target) {
            case TGT_FULLPARTY:
               /* the caster goes first */
               set_user_location(casternum,teleportroom,teleportmap,0);
               for (i=0 ; i < NGROUP ; i++) {
                  /* then every group member who is still in the game */
                  if (plr->group[i] != -1 && user_is_in_game(plr->group[i])) {
                     struct player *gplr;

                     gplr=get_player(plr->group[i]);
                     /*
                     a member is moved when he follows the same leader as the
                     caster, follows the caster, or is the caster's leader,
                     unless neither of them has a leader at all; the test is
                     written as an if with an empty body and the move in the
                     else branch, and is kept that way
                     */
                     if (gplr != NULL
                      && (!(gplr->leader == plr->leader
                         || gplr->leader == casternum
                         || plr->leader == plr->group[i])
                       || (plr->leader == -1 && gplr->leader == -1))) {
                     }
                     else {
                        set_user_location(plr->group[i],teleportroom,
                           teleportmap,0);
                     }
                  }
                  /* a slot of someone no longer in the game is cleared */
                  else {
                     plr->group[i]=-1;
                  }
               }
               break;
            /* the caster alone: he stops following anybody and moves */
            default:
               stop_following(casternum,-1);
               set_user_location(casternum,teleportroom,teleportmap,0);
               break;
            }
         }
      }
   }
   /* the caster lacks the energy, the mana or the level */
   else {
      /* cast command: tell the caster which it was */
      if (!inautocmb) {
         prf(ANSI_CLRLINE ANSI_LTREDBLK);
         if (plr->energy < spl->energy) {
            /*
            energy is spent by casting and refilled each round, so a lack of it
            means a cast already made this round
            */
            prf("You have already %s this round!\r",
                cls->magery == MAGERY_KAI ? "invoked a power"
                : "cast a spell");
            tell_user(casternum);
         }
         else if (plr->mana < spl->mana) {
            prf("You do not have enough %s.\r",
                cls->magery == MAGERY_KAI ? "kai to invoke that power"
                : "mana to cast that spell");
         }
         else if (plr->level < spl->level) {
            prf("This spell is too powerful for you to control.\r");
         }
         tell_user(casternum);
      }
      /*
      auto-combat: no message; spend the energy if there is enough, empty it
      when the mana is short, and let auto-combat try again
      */
      else {
         if (plr->energy >= spl->energy) {
            plr->energy-=(spl->energy > 0 ? spl->energy : 0);
         }
         if (plr->mana < spl->mana) {
            plr->energy=0;
         }
         engage_autocombat(casternum,NOUSER,NOMONSTER,1,spl->number);
      }
      return(0);
   }
   /* refresh the stats of the players the spell reached */
   update_room_users_stats(spl,casternum);
   /*
   a "Cast on ending" spell follows, with the chance given (100 percent by
   default); it is cast by the same engine with the same mode
   */
   if (chainspell != 0 && genrdn(0,100) < chainchance) {
      spl2=alloc_get_spell_data(chainspell);
      cast_no_target(spl2,casternum,mode);
      free_spell_data(&spl2);
   }
   /* work out the caster's own stats again */
   calculate_secondary_stats(casternum,CALC_KEEPCUR);
   /*
   auto-combat carries on with this spell; a lack of mana empties the combat
   energy
   */
   if (inautocmb) {
      if (plr->mana < spl->mana) {
         plr->energy=0;
      }
      engage_autocombat(casternum,NOUSER,NOMONSTER,1,spl->number);
   }
   return(1);
}

#ifndef GCWINNT
/*
Compiler options.  From cast_user_target() to the end of the file the
original's code is that of a build with global register allocation (-Oe)
and dead-code elimination (-Ob) of the SDK's MAKDLL.CFG switched off, and
cast_user_target() itself also with copy propagation (-Op) off:

     #pragma option -O-e -O-b -O-p

(The spelling -Oe- is not accepted in a pragma; -O-e is.)  The -O-e -O-b
part changes nothing in this whole file: cast_no_target() above, the
file's largest function, is too large for BC 4.52's global register
allocation, which then gives up and drops both optimisations for the
rest of the file, as in LJNGAME.C and LJNCMDB.C (CONFIRMED with a copy
of the compiler that skips the check).  It is kept so the line states the
whole option set and the later functions keep the original's code even
if cast_no_target() changes.  The -O-p part is needed.  The evidence for
the option set (from checks of the later functions without
cast_no_target()):
  * register variables.  The code of seg13 keeps parameters and loop
    counters in SI and DI only from 13:6AD6 on (13:6AE2 mov si,[bp+0Ah];
    13:B2CD; 13:B502 xor di,di); nothing in 13:0000-6AD5 does.  With the
    MAKDLL.CFG flags BC 4.52 puts no variable in SI or DI at all (it still
    pushes both registers); with -O-e it allocates them in the usual way.
    The same holds in LJNGAME (from 3:7BBA) and LJNCMDB, the only other
    objects with register variables.  The last two functions (13:C526
    pushes only SI, 13:C696 nothing) are simply -O-e code that needs fewer
    registers;
  * dead code kept: an unreachable jmp after every switch dispatch
    (13:B789, BD35, C0C8, C37E, C58E) and "jmp $+2" before a shared
    epilogue (13:BC22), which -Ob would remove;
  * -O-e alone, -Od -Ol, and -O-e -O-b -Od -Ol all give different code
    (-Od also stops the common-tail merging that cast_item_target shows
    at 13:B90E and 13:B9E6);
  * cast_user_target() differs from its first instruction on with "-O-e
    -O-b" alone and matches with "-O-e -O-b -O-p"; "-O-e -O-p" and "-O-b
    -O-p" both differ.  The functions after it do not care about -Op,
    except cast_monster_target(), which needs it back on (see there).
*/
#pragma option -O-e -O-b -O-p

#endif
/*
Casts a spell from one player at another player.  This is the engine
behind CAST <spell> <player>, the auto-combat spell casters and the use
of items that hold a spell aimed at a player.

The cast goes through these stages:
  1. sanity and state checks: the caster must not be confused, knocked
     out or afraid, not bound by Magebind (or Kai Bind for a Kai
     class), the spell must be one that may be aimed at a player, the
     target must be in the same room, protected rooms and player level
     ranges must allow the attack, and the caster's level must reach
     the spell's level;
  2. a first pass over the spell's abilities: evil points for an evil
     spell, "Non Magical Spell" spells that ignore Spell Immunity, targets
     immune to poison or protected by Freedom, material components;
  3. up to MAXTRIES (20) attempts (only one when cast from an item) at
     the casting roll: spellcasting plus the spell's difficulty, capped
     at MAXCHANCE (98), against 0 to 99.  An instant attack spell (type
     Auto-Combat, Poison or "Change me") cast outside of combat only
     starts combat;
  4. once the roll succeeds and the caster has the energy and mana,
     the target may resist (an item against the spell, or magic
     resistance), otherwise the strength is rolled between the spell's
     minimum and maximum (both raised with the caster's level) and every
     ability of the spell is applied to the target: damage, healing,
     stat changes, removing spells, summoning, teleporting, and so on;
  5. a "Cast on ending" ability may chain a second spell at the same target.

Parameters: manual is 1 when the spell comes from an item
(use_player_target() passes 1; cmd_cast() and auto-combat pass 0).  An
item's spell is cast once and cannot fail its roll, but it goes through
the level range checks before the attempts.  flag is 1 when the target
and the room are to be told "%s moves to attack ..." when combat starts.

Returns 0 when the spell failed or could not be cast (the reason has
been shown), 1 when the spell was cast (or combat was started), and 2
when the target was killed.  A cast that ran out of energy or mana on
its first attempt also returns 0.

Side effects: the caster's energy and mana are spent, the target's
record is changed by the spell, teleportroom and teleportmap (this
file's variables) are set by the teleport abilities, and the target's
derived stats are worked out again at the end.

Quirks kept from the original, marked (sic) below: the sysop debug line
can read past the end of abilnames[]; a teleport tells the caster the
target's message instead of the target; the first "Remove spell" loop
keeps a test that can never fail (idx != -1).

Layout note: the ability switches nest up to 14 levels deep, so the body
of this function is indented 3 columns per level instead of the usual 5,
to keep lines within 79 columns.  Only the white space differs.
*/
char EXPORT
cast_user_target(                  /* cast a spell at another player       */
struct spell *spl,                 /*   spell being cast                   */
int casternum,                     /*   caster's channel number            */
long targetnum,                    /*   target player's channel number     */
char manual,                       /*   1 = cast from an item              */
char flag)                         /*   1 = tell target and room of attack */
{
   struct player *plr,*tplr;       /* the caster and the target            */
   struct room *rm;                /* the caster's room                    */
   struct class *cls;              /* the caster's class                   */
   struct actmon *mon;             /* a monster summoned by the spell      */
   int i,maxadd,minadd;            /* ability slot; level bonuses          */
   unsigned long monnum;           /* number of that monster               */
#ifdef GCWINNT
   int value,gain,amount;                /* healed amount; the rolled strength   */
#else
   int gain,amount;                /* healed amount; the rolled strength   */
#endif
   char success,resisted;          /* roll worked; target resisted         */
   int minv,maxv,modifier;         /* strength range; resistance percent   */
   char told;                      /* 1 = the first message went out       */
   int level;                      /* caster's level, held to the cap      */
   char done;                      /* 1 = no further attempt               */
   int tries;                      /* attempts made so far                 */
   char killed;                    /* 1 = the target died                  */
   int idx;                        /* ability slot of "Remove spell"       */
   struct spell *spl2;             /* a spell found on the target          */
   char rc;                        /* result: 0 failed, 1 cast             */
#ifdef GCWINNT
   USHORT splevel;               /* the spell's level                    */
#else
   unsigned splevel;               /* the spell's level                    */
#endif
   char nonmagic,removed;          /* Non Magical Spell; spell removed     */
   int endspell,endchance;         /* "Cast on ending" spell and chance    */
   char immune;                    /* 1 = target immune to the spell       */
#ifdef GCWINNT
   SHORT oldval;
   int exp,dmg;                      /* the strength of the ability now      */
#else
   int oldval,exp,dmg;             /* ended spell's value; exp; damage     */
   int value;                      /* the strength of the ability now      */
#endif

   /* the caster and the target (another player, or the caster himself) */
   plr=get_player(casternum);
   tplr=get_player(targetnum);
   success=0;
   modifier=0;
   killed=0;
   rc=1;
   nonmagic=0;
   removed=0;
   endspell=0;
   endchance=100;
   immune=0;
   /* nothing to cast, or a record is missing: do nothing */
   if (spl == NULL || plr == NULL || tplr == NULL) {
      return(0);
   }

   /* a confused caster wastes the round (auto-combat keeps fighting) */
   if (check_confusion(casternum,plr)) {
      if (inautocmb) {
         plr->energy=0;
         engage_autocombat(casternum,targetnum,NOMONSTER,1,spl->number);
#ifndef GCWINNT
         return(0);
#endif
      }
      return(0);
   }

   /* knocked out or too afraid to fight: nothing happens */
   if (plr->hp <= 0 || (plr->status2&ST2_AFRAID)) {
      if (inautocmb) {
         display_autocombat_broken(casternum,0);
#ifndef GCWINNT
         return(0);
#endif
      }
      return(0);
   }
   clear_spell_told_flags();

   /* Magebind stops all spell casting */
   if (user_has_ability(ABL_MAGEBIND,-1,plr)) {
      prf(ANSI_LTREDBLK);
      prf("Your spell fails!\r");
      tell_user(casternum);
      return(0);
   }
   /* the caster's class decides whether this is a spell or a Kai power */
   cls=get_class_data(plr->class);
   if (cls == NULL) {
      return(0);
   }

   /* Kai Bind stops a Kai class's powers (but not items' spells) */
   if (cls->magery == MAGERY_KAI && !manual
    && user_has_ability(ABL_KAIBIND,-1,plr)) {
      prf(ANSI_LTREDBLK);
      prf("Your power fails!\r");
      tell_user(casternum);
      return(0);
   }
   /* the room the caster stands in */
   rm=get_room_data(plr->room,plr->map);
   if (rm == NULL) {
      return(0);
   }

   /* no teleport destination until the spell's abilities give one */
   teleportroom=0L;
   teleportmap=0L;

   /*
   casting ends resting and sneaking (the target's too, unless the
   spell is a general one), and brings the caster out of hiding
   */
   plr->status&=~(ST_RESTING|ST_SNEAKING);
   if (spl->type != SPT_GENERAL) {
      tplr->status&=~(ST_RESTING|ST_SNEAKING);
   }
   plr->hidden=0;

   /* an attack spell aimed at oneself */
   if ((spl->type == SPT_POISON || spl->type == SPT_AUTOCOMBAT
     || spl->type == SPT_CHANGEME) && casternum == (int)targetnum) {
      prf(ANSI_CLRLINE);
      prf("Why would you want to attack yourself?\r");
      tell_user(casternum);
      return(0);
   }

   /*
   No attacks in a protected room (outside tournament play, and unless
   the caster is a sysop in debug mode): attack spells, and spells
   that are evil in combat, are called off.
   */
   if (tournament != TOURN_ON
    && (rm->flags&RF_PROTECTED) && !uflags[casternum].debug
    && (spl->type == SPT_POISON || spl->type == SPT_AUTOCOMBAT
     || spl->type == SPT_CHANGEME
     || spell_has_ability(ABL_EVILINCOMBAT,0,spl))) {
      if (inautocmb) {
         kill_autocombat(casternum,1);
         display_autocombat_broken(casternum,0);
#ifdef GCWINNT
         }
         else {
              prf(ANSI_CLRLINE);
              if (!display_protected_reason(plr)) {
              prf("You are overcome with a feeling of guilt and break off "
                   "your attack.\r");
              tell_user(casternum);
              }
         }
#endif
         return(0);
#ifndef GCWINNT
      }
      prf(ANSI_CLRLINE);
      if (!display_protected_reason(plr)) {
         prf("You are overcome with a feeling of guilt and break off "
             "your attack.\r");
         tell_user(casternum);
         return(0);
      }
      return(0);
#endif
   }

   /* aimed at oneself: cast it as a spell with no target instead */
   if (casternum == (int)targetnum && spl->target != TGT_ANY) {
      return(cast_no_target(spl,casternum,manual));
   }

   /*
   An item's spell is checked here, once, against the player level
   range, the magery it needs and the evil points it costs (a normal
   cast does the same checks inside its attempts below).
   */
   if (manual) {
      switch (spl->type) {
      case SPT_GENERAL:
      default:
         break;
      case SPT_AUTOCOMBAT:
      case SPT_POISON:
      case SPT_CHANGEME:
         /* attack spells: level range, unless a safe arena */
         if ((rm->type != ROOM_COLLISEUM || !arenasafe)
          && !pvp_level_range_ok(plr,tplr,casternum,targetnum)
          && !uflags[casternum].debug) {
            prf("Such an attack would result in a very unbalanced "
                "combat round.\r");
            tell_user(casternum);
            return(0);
         }
         break;
      }

      /* the caster's class must have the spell's magery and level */
      if (spl->magery != MAGERY_NONE
       && (cls->magery != spl->magery
        || cls->magelvl < spl->magelvl)) {
         return(0);
      }
      success=1;
      switch (spl->type) {
      case SPT_GENERAL:
      default:
         break;
      case SPT_AUTOCOMBAT:
      case SPT_POISON:
      case SPT_CHANGEME:
         /*
         attacking a player costs evil points, except in a
         safe arena; add_evil_points() may call it off
         */
         if ((rm->type != ROOM_COLLISEUM || !arenasafe)
          && add_evil_points(casternum,targetnum,EVIL_SPELL_PTS,
                             EVIL_TICKS,KIND_ATTACK)) {
            return(0);
         }
         break;
      }
   }

   /* only spells for a single target may be aimed at a player */
   if (spl->target != TGT_SINGLE && spl->target != TGT_SELFORSINGLE
    && spl->target != TGT_MONORSINGLE && spl->target != TGT_ANY) {
      prf(ANSI_CLRLINE ANSI_LTREDBLK);
      prf("You may not cast that spell on a user!\r");
      tell_user(casternum);
      return(0);
   }

   /*
   The target must be in the caster's room.  In auto-combat the fight
   goes on (it notices the target has gone); after a second such
   round against a player who left, auto-combat is broken off.
   */
   if (plr->room != tplr->room || plr->map != tplr->map) {
      if (inautocmb) {
         if (plr->status&ST_TARGETGONE) {
            plr->pvpcnt++;
            if (plr->pvpcnt > 1) {
               kill_autocombat(casternum,1);
               display_autocombat_broken(casternum,0);
               return(0);
            }
         }
         engage_autocombat(casternum,targetnum,NOMONSTER,1,spl->number);
#ifndef GCWINNT
         return(0);
#endif
      }
      return(0);
   }
   /* the target is here after all: forget an earlier "target gone" mark */
   plr->status&=~ST_TARGETGONE;

   /* a spell aimed at a player stops the player leaving the room */
   stop_users_exit(targetnum);
   /* the caster's level must reach the spell's level */
   if (plr->level < spl->level) {
      prf("This spell is too powerful for you to control.\r");
      tell_user(casternum);
      return(0);
   }

   /* first pass over the spell's abilities, before any attempt */
   for (i=0 ; i < NRECABILS ; i++) {
      switch (spl->abilities[i]) {
      case ABL_EVILINCOMBAT:
         /*
         an evil spell: level range check for a general
         spell, then evil points (not in a safe arena)
         */
         if (rm->type != ROOM_COLLISEUM || !arenasafe) {
            if (spl->type == SPT_GENERAL
             && !pvp_level_range_ok(plr,tplr,casternum,targetnum)
             && !uflags[casternum].debug) {
               prf("Such an attack would result in a very "
                   "unbalanced combat round.\r");
               tell_user(casternum);
               return(0);
            }
            if (add_evil_points(casternum,targetnum,EVIL_SPELL_PTS,
                                EVIL_TICKS,KIND_ATTACK)) {
               return(0);
            }
         }
         break;
      case ABL_NONMAGICAL:
         /* not magic: Spell Immunity does not stop it */
         nonmagic=1;
         break;
      case ABL_HOLDPERSON:
      case ABL_PARALYZE:
         /* Freedom protects against being held or paralysed */
         if (user_has_ability(ABL_FREEDOM,targetnum,tplr)) {
            immune=1;
         }
         break;
      case ABL_POISON:
         if (user_has_ability(ABL_POISONIMMUNE,-1,tplr)) {
            immune=1;
         }
         break;
      case ABL_COMPONENT:
         /*
         the material component (an item) must be carried;
         use_spell_component() has said so if it is not
         */
         if (!use_spell_component(plr,casternum,spl,
                        spl->abilvals[i])) {
            return(0);
         }
         break;
      default:
         break;
      }
   }

   /* a poisonous attack spell does nothing to the poison-immune */
   if (!immune && spl->duration != 0 && spl->type == SPT_AUTOCOMBAT
    && spl->element == ELEM_POISON
    && user_has_ability(ABL_POISONIMMUNE,-1,tplr)) {
      immune=1;
   }

   /*
   In auto-combat, a caster without the energy or mana for the spell
   makes no attempt this round (the energy is still used up when
   there is enough of it).
   */
   if (plr->energy >= spl->energy && plr->mana >= spl->mana) {
      done=0;
   }
   else if (inautocmb) {
      if (plr->energy >= spl->energy) {
         plr->energy-=(spl->energy > 0 ? spl->energy : 0);
      }
      done=1;
   }
   else {
      done=0;
   }

   /* Spell Immunity at or above the spell's level stops it */
   if (!inautocmb && !nonmagic) {
      splevel=spl->level;
      if (get_user_ability_value(ABL_SPELLIMMUNE,-1,tplr,0,NULL)
        > splevel) {
         prf("Your spell has no effect on %s.\r",tplr->firstname);
         tell_user(casternum);
         return(0);
      }
   }

   /* the attempts: up to 20 (one for an item), until one is made */
   tries=0;
   while (!done && !killed && tries < MAXTRIES) {
      /*
      each attempt starts afresh; a target that is immune is spared right away
      */
      resisted=immune;
      told=0;
      tries++;
      /*
      an item's spell makes a single attempt; otherwise success is decided anew
      for every attempt
      */
      if (manual) {
         done=1;
      }
      else {
         success=0;
      }

      /* Kai powers never fail their roll */
      if (cls->magery == MAGERY_KAI) {
         success=1;
      }
      /* a new attempt: the caster and the room may be told again */
      clear_spell_told_flags();
      /* the casting roll, 0 to 99 */
      value=genrdn(0,100);
      if (!manual) {
         switch (spl->type) {
         case SPT_GENERAL:
         default:
            /*
            A general spell: one cast per round (the PS_CANCAST
            flag is given back each combat round), and the
            roll is made once.
            */
            done=1;
            if (plr->settings&PS_CANCAST) {
               plr->settings&=~PS_CANCAST;
               if (spl->diff >= DIFF_NOFAIL
                || CAST_CHANCE(plr,spl) > value) {
                  success=1;
               }
            }
            else {
               prf("You have already %s this round!\r",
                   cls->magery == MAGERY_KAI ? "invoked a power"
                   : "cast a spell");
               tell_user(casternum);
               return(0);
            }
            break;
         case SPT_AUTOCOMBAT:
         case SPT_POISON:
         case SPT_CHANGEME:
            /* attack spells: the player level range applies */
            if (!inautocmb
             && (rm->type != ROOM_COLLISEUM || !arenasafe)
             && !pvp_level_range_ok(plr,tplr,casternum,targetnum)
             && !uflags[casternum].debug) {
               prf("Such an attack would result in a very "
                   "unbalanced combat round.\r");
               tell_user(casternum);
               return(0);
            }

            /*
            Outside auto-combat, an attack spell with no
            duration starts combat instead: evil points, the
            "*Combat Engaged*" line, and (with flag) a warning
            to the target, which interrupts the target's input
            if the target has "attack interrupts" set.
            */
            if (!inautocmb && spl->duration == 0) {
               if ((rm->type != ROOM_COLLISEUM || !arenasafe)
                && add_evil_points(casternum,targetnum,EVIL_SPELL_PTS,
                                   EVIL_TICKS,KIND_ATTACK)) {
                  return(0);
               }
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("*Combat Engaged*\r");
               tell_user(casternum);
               if (flag) {
                  if (tplr->settings&PS_ATKINTERRUPT) {
                     btuclo(targetnum);
                     btuinj(targetnum,CRSTG);
                     prf(ANSI_CLRLINE ANSI_BROWN);
                     prf("%s moves to attack you!\r",
                         plr->firstname);
                     prf_prompt(targetnum);
                     btuxmt(targetnum,prfbuf);
                     clrprf();
                     btucli(targetnum);
                  }
                  else {
                     prf(ANSI_CLRLINE ANSI_BROWN);
                     prf("%s moves to attack you!\r",
                         plr->firstname);
                     prf_prompt(targetnum);
                     tell_user(targetnum);
                  }
                  prf(ANSI_CLRLINE ANSI_BROWN);
                  prf("%s moves to attack %s.\r",plr->firstname,
                      tplr->firstname);
                  tell_room(plr->map,plr->room,casternum,
                        targetnum,TRN_ALWAYS,TRB_ALL,
                        TELL_PROMPT,TELL_NOCOLOR);
               }
               plr->energy=0;
               engage_autocombat(casternum,targetnum,NOMONSTER,1,
                           spl->number);
               return(1);
            }

            /* the casting roll */
            if (spl->diff >= DIFF_NOFAIL
             || CAST_CHANCE(plr,spl) > value) {
               success=1;
            }
            break;
         }
      }

      /* a cast that worked: roll the random weakening (percent) */
      if (success) {
         modifier=get_spell_random_modifier(spl,tplr);
      }
      /*
      only a caster with the energy and mana can cast; otherwise nothing
      happens in this attempt
      */
      if (plr->energy >= spl->energy && plr->mana >= spl->mana) {

         /* can the target resist the spell? */
         if (user_item_resists_spell(tplr,spl->number)) {
            resisted=1;
         }
         else if (spl->resmode == SRES_ALWAYS
             || (user_has_ability(ABL_ANTIMAGIC,-1,tplr)
              && spl->resmode == SRES_ANTIMAG)) {
            /* magic resistance: half of it, at most 98, in % */
#ifdef GCWINNT
            if (success && genrdn(1,100)
                    <= (tplr->mr/2 > MAXCHANCE ? MAXCHANCE : tplr->mr/2)) {
#else
            if (success && genrdn(1,100)
                    <= ((int)(tplr->mr>>1) > MAXCHANCE
                      ? MAXCHANCE : (int)(tplr->mr>>1))) {
#endif
               resisted=1;
            }
         }
         if (resisted) {
            /*
            the spell was resisted: tell the caster, the target and the room
            */
            prf(ANSI_CLRLINE ANSI_CYAN);
            prf("You attempt to cast %s at %s, but the spell is "
                "resisted.\r",spl->name,tplr->firstname);
            prf_prompt(casternum);
            tell_user(casternum);
            prf(ANSI_CLRLINE ANSI_CYAN);
            prf("You resisted %s's %s.\r",plr->firstname,
                spl->name);
            prf_prompt(targetnum);
            tell_user(targetnum);
            prf(ANSI_CLRLINE ANSI_CYAN);
            prf("%s resisted %s's %s.\r",tplr->firstname,
                plr->firstname,spl->name);
            tell_room(plr->map,plr->room,casternum,targetnum,
                  TRN_MEDIUM,TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);

            /* a resisted spell costs its energy, half its mana */
            plr->energy-=(spl->energy > 0 ? spl->energy : 0);
            plr->mana-=(spl->mana/2 > 0 ? spl->mana/2 : 0);
         }
         else if (!success) {
            /* the roll failed: tell the caster, the target and the room */
            prf(ANSI_CLRLINE ANSI_CYAN);
            prf("You attempt to cast %s at %s, but fail.\r",
                spl->name,tplr->firstname);
            prf_prompt(casternum);
            tell_user(casternum);
            prf(ANSI_CLRLINE ANSI_CYAN);
            prf("%s attempted to cast %s on you, but failed.\r",
                plr->firstname,spl->name);
            prf_prompt(targetnum);
            tell_user(targetnum);
            prf(ANSI_CLRLINE ANSI_CYAN);
            prf("%s attempted to cast %s at %s, but failed.\r",
                plr->firstname,spl->name,tplr->firstname);
            tell_room(plr->map,plr->room,casternum,targetnum,
                  TRN_MEDIUM,TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);

            /* a failed cast costs its energy, half its mana */
            plr->energy-=(spl->energy > 0 ? spl->energy : 0);
            plr->mana-=(spl->mana/2 > 0 ? spl->mana/2 : 0);
         }
         else {
            /* the spell works: pay for it */
            plr->energy-=spl->energy;
            plr->mana-=(spl->mana > 0 ? spl->mana : 0);

            /*
            Roll its strength.  The minimum and maximum grow
            with the caster's level (capped at the spell's
            level cap): mininc per minlvls levels, maxinc per
            maxlvls levels.  The random modifier then takes its
            percentage off.
            */
#ifdef GCWINNT
            if (spl->levelcap > 0 && plr->level > spl->levelcap) {
                 level=spl->levelcap;
            }
            else {
                 level=plr->level;
            }
#else
            level=(spl->levelcap > 0
                && plr->level > spl->levelcap) ? spl->levelcap
                : plr->level;
#endif
            if (spl->maxlvls > 0) {
               maxadd=(spl->maxinc*level)/spl->maxlvls;
            }
            else {
               maxadd=0;
            }
            if (spl->minlvls > 0) {
               minadd=(spl->mininc*level)/spl->minlvls;
            }
            else {
               minadd=0;
            }
            minv=spl->minval+minadd;
            maxv=spl->maxval+maxadd;
            if (minv > maxv) {
               minv=maxv;
            }
            /*
            roll the strength between the minimum and the maximum, then take
            the target's random resistance off
            */
            value=genrdn(0,maxv-minv+1);
            value+=minv;
            value=(int)(((long)value*(100L-modifier))/100L);
            amount=value;
            if (uflags[casternum].debug == DBG_ON) {
               prf("Min/Max %d/%d -- Spell Min/Max %d/%d  (%d)\r",
                   minv,maxv,spl->minval,spl->maxval,value);
               tell_user(casternum);
            }

            /*
            "Remove spell" and "Terminate Spell" abilities: end
            the spell named by the ability's value (or the
            rolled number) on the target.  When one is ended,
            nothing else of this spell happens.
            */
            for (i=0 ; i < NRECABILS ; i++) {
               if (spl->abilities[i] == ABL_REMOVESPELL
                || spl->abilities[i] == ABL_TERMSPELL) {
                  /* (sic) idx is never -1, so this test can never fail */
                  idx=i;
                  if (idx != -1) {
                     int j;

                     if (spl->abilvals[idx] == 0) {
                        value=amount;
                     }
                     else {
                        value=spl->abilvals[idx];
                     }
                     switch (spl->target) {
                     /* aimed at one target */
                     case TGT_SINGLE:
                     case TGT_SELFORSINGLE:
                     case TGT_ANY:
                     case TGT_MONORSINGLE:
                        for (j=0 ; j < NSPELLCAST ; j++) {
                           if (tplr->spells[j] != 0
                            && tplr->spells[j] == value) {
                              spl2=get_spell_data(
                                 tplr->spells[j]);
                              if (spl2 != NULL) {
                                 if (!told) {
                                    display_spell_success(
                                       casternum,
                                       targetnum,spl,
                                       plr,
                                       tplr->firstname,
                                       value);
                                 }
                                 told=1;
                                 spl2=get_spell_data(
                                    tplr->spells[j]);
                                 oldval=tplr->spellvals[j];
                                 tplr->spells[j]=0;
                                 tplr->spellvals[j]=0;
                                 tplr->spellrnds[j]=0;
#ifdef GCWINNT
                                 perform_spell_termination_player_upkeep(
                                    targetnum,tplr,
                                    spl2,oldval,
                                    spl->abilities[i]
                                    == ABL_REMOVESPELL);
#else
                                 perform_spell_termination_player(
                                    targetnum,tplr,
                                    spl2,oldval,
                                    spl->abilities[i]
                                    == ABL_REMOVESPELL);
#endif
                                 removed=1;
                                 done=1;
                                 break;
                              }
                              /* unknown spell: clear */
                              tplr->spells[j]=0;
                              tplr->spellvals[j]=0;
                              tplr->spellrnds[j]=0;
                           }
                        }
                        break;
                     default:
                        break;
                     }
                  }
               }
            }
            /* a spell was removed from the target: the cast is over */
            if (removed) {
               break;
            }

            /* apply each ability of the spell to the target */
            for (i=0 ; i < NRECABILS && !killed ; i++) {
               if (spl->abilvals[i] == 0) {
                  value=amount;
               }
               else {
                  value=spl->abilvals[i];
               }
               /*
               sysop debug: show the ability's name and strength.  (sic) The
               test lets ability numbers up to 190 through, but abilnames[] has
               only 189 entries (0 to 188)
               */
#ifdef GCWINNT
               if (uflags[casternum].debug == DBG_ON
                && spl->abilities[i] <= 190
                && spl->abilities[i] != 0) {
#else
               if (uflags[casternum].debug == DBG_ON
                && (unsigned)spl->abilities[i] <= 190
                && spl->abilities[i] != 0) {
#endif
                  prf(ANSI_CLRLINE);
                  prf("%s (%d)\r",abilnames[spl->abilities[i]],
                      value);
                  tell_user(casternum);
               }
               switch (spl->abilities[i]) {
               default:
                  /* any other ability: a lasting spell */
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               case ABL_NONE:
               case ABL_KILLDEAD:
               case ABL_DETECTMAGIC:
               case ABL_EVILINCOMBAT:
               case ABL_AFFECTSANIMAL:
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
               case ABL_NONMAGICAL:
               case ABL_TERMSPELL:
                  /* conditions and messages: no effect here */
                  break;
               /*
               Trigger Text Block: run the text block numbered "value" as a
               special command for the target
               */
               case ABL_TEXTBLOCK:
#ifdef GCWINNT
                  perform_text_block_as_special_command(targetnum,
                                       (long)value);
#else
                  perform_text_block_as_special_co(targetnum,
                                       (long)value);
#endif
                  if (!told) {
                     display_spell_success(casternum,targetnum,
                        spl,plr,tplr->firstname,value);
                  }
                  told=1;
                  break;
               /* Clear Item: remove the item numbered "value" from the room */
               case ABL_CLEARITEM:
                  erase_item_from_room(plr->room,plr->map,
                               (long)value);
                  break;
               /*
               Teleport Room and Teleport Map only remember the destination;
               the move happens after all abilities are applied
               */
               case ABL_TELEPORTROOM:
                  teleportroom=(long)value;
                  break;
               case ABL_TELEPORTMAP:
                  teleportmap=(long)value;
                  break;
               /*
               Shatter: a wielded weapon whose quality is lower than the
               spell's strength is destroyed
               */
               case ABL_SHATTER:
                  {
                     struct item *itm;
                     int quality,charges;

                     /*
                     the target must wield a weapon, and the item must exist
                     */
                     if (tplr->weapon != 0L) {
                        itm=get_item_data(tplr->weapon);
                        if (itm != NULL) {
                           /* the item's own quality is what resists it */
                           quality=get_item_ability_value(ABL_QUALITY,
                                      0L,itm);
                           if (value > quality) {
                              /* the weapon is taken off in any case */
                              unequip_apply_item_abilities(
                                 targetnum,tplr,itm);
                              tplr->weapon=0L;

                              /* outside a safe arena it is destroyed */
                              if (rm->type != ROOM_COLLISEUM
                               || !arenasafe) {
                                 if (remove_item_from_inventory(
                                    targetnum,itm->number,
                                    &charges,NULL)) {
                                    prf("You have shattered %s's "
                                        "%s\r",tplr->firstname,
                                        itm->name);
                                    tell_user(casternum);
                                    prf("Your %s has been "
                                        "shattered!\r",itm->name);
                                    prf_prompt(targetnum);
                                    tell_user(targetnum);
                                 }
                              }
                              else {
                                 /* in a safe arena only a message says so */
                                 prf("If this wasn't a combat arena "
                                     "then you would have "
                                     "shattered %s's %s\r",
                                     tplr->firstname,itm->name);
                                 tell_user(casternum);
                                 prf("Your %s would have been "
                                     "shattered if this was not a "
                                     "combat arena!\r",itm->name);
                                 prf_prompt(targetnum);
                                 tell_user(targetnum);
                              }
                              calculate_secondary_stats(targetnum,
                                 CALC_KEEPCUR);
                           }
                        }
                     }
                  }
                  break;
               /*
               Remove Curse: needs a single target; takes off every worn item
               that is cursed, or whose Major Curse level the caster has
               outgrown
               */
               case ABL_REMOVECURSE:
                  switch (spl->target) {
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_NONE);
                     break;
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                     if (spl->duration == 0) {
                        int j;
                        struct item *itm;
                        int curse;

                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                        for (j=0 ; j < NWORN ; j++) {
                           if (tplr->worn[j] != 0L) {
                              itm=get_item_data(tplr->worn[j]);
                              if (itm != NULL) {
                                 curse=get_item_ability_value(
                                    ABL_MAJORCURSE,0L,itm);
                                 if (item_has_ability(
                                    ABL_CURSED,0L,itm)
                                  || (curse > 0
                                   && plr->level > curse)) {
                                    remove_armour(targetnum,
                                       itm->name,1);
                                 }
                              }
                           }
                        }
                     }
                     else {
                        silly_spell(casternum,spl,SK_NONE);
                     }
                     break;
                  }
                  break;
               /* Freedom: frees the target from Hold Person and Paralyze */
               case ABL_FREEDOM:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        int j,k;
                        char found;

                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                        for (j=0 ; j < NSPELLCAST ; j++) {
                           if (tplr->spells[j] != 0) {
                              spl2=get_spell_data(
                                 tplr->spells[j]);
                              if (spl2 != NULL) {
                                 found=0;
                                 for (k=0 ; !found
                                   && k < NRECABILS ; k++) {
                                    switch (spl2->abilities[k]) {
                                    default:
                                       break;
                                    case ABL_HOLDPERSON:
                                    case ABL_PARALYZE:
                                       oldval=tplr->spellvals[j];
                                       tplr->spells[j]=0;
                                       tplr->spellvals[j]=0;
                                       tplr->spellrnds[j]=0;
#ifdef GCWINNT
                                       perform_spell_termination_player_upkeep(
                                          targetnum,tplr,
                                          spl2,oldval,1);
#else
                                       perform_spell_termination_player(
                                          targetnum,tplr,
                                          spl2,oldval,1);
#endif
                                       found=1;
                                       break;
                                    }
                                 }
                              }
                              else {
                                 tplr->spells[j]=0;
                                 tplr->spellvals[j]=0;
                                 tplr->spellrnds[j]=0;
                              }
                           }
                        }
                     }
                     else {
                        silly_spell(casternum,spl,SK_USER);
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Dispel Magic: ends every active spell of the target that has the
               ability numbered "value" (-1 ends all of them)
               */
               case ABL_DISPELMAGIC:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        int j;

                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                        for (j=0 ; j < NSPELLCAST ; j++) {
                           if (tplr->spells[j] != 0) {
                              spl2=get_spell_data(
                                 tplr->spells[j]);
                              if (spl2 != NULL) {
                                 if (value == -1
                                  || spell_has_ability(
                                     value,0,spl2)) {
                                    oldval=tplr->spellvals[j];
                                    tplr->spells[j]=0;
                                    tplr->spellvals[j]=0;
                                    tplr->spellrnds[j]=0;
#ifdef GCWINNT
                                    perform_spell_termination_player_upkeep(
                                       targetnum,tplr,
                                       spl2,oldval,1);
#else
                                    perform_spell_termination_player(
                                       targetnum,tplr,
                                       spl2,oldval,1);
#endif
                                 }
                              }
                              else {
                                 tplr->spells[j]=0;
                                 tplr->spellvals[j]=0;
                                 tplr->spellrnds[j]=0;
                              }
                           }
                        }
                     }
                     else {
                        silly_spell(casternum,spl,SK_USER);
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Damage Ignoring Armour */
               case ABL_DAMAGENOARMOUR:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* no experience is paid for killing a player */
                        exp=0;
                        dmg=scale_spell_amount(value,plr);
                        tplr->hp-=dmg;
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,dmg);
                        }
                        told=1;
                        if (check_kill_user(tplr,targetnum)) {
                           /*
                           the target is dead: no further abilities are applied
                           */
                           killed=1;
                           distribute_experience(casternum,
                              (long)exp,targetnum,NOMONSTER,
                              plr->room,plr->map);
                        }
                        else if (tplr->hp <= 0
                         && tplr->hp+dmg > 0) {
                           knock_out_user(-1,tplr);
                        }
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Slay: takes away exactly the hit points that kill the target
               outright; no experience is paid
               */
               case ABL_SLAY:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* no experience is paid for killing a player */
                        exp=0;
                        if (tplr->hp >= 0) {
                           value=tplr->hp-deathhp+1;
                        }
                        else {
                           value=0-deathhp;
                        }
                        tplr->hp-=value;
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                        if (check_kill_user(tplr,targetnum)) {
                           /*
                           the target is dead: no further abilities are applied
                           */
                           killed=1;
                           distribute_experience(casternum,
                              (long)exp,targetnum,NOMONSTER,
                              plr->room,plr->map);
                        }
                        else if (tplr->hp <= 0
                         && tplr->hp+value > 0) {
                           knock_out_user(-1,tplr);
                        }
                     }
                     else {
                        silly_spell(casternum,spl,SK_USER);
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Inflict Damage on Armour: damage that the target's magic
               resistance can reduce (see cast_no_target() for the arithmetic)
               */
               case ABL_DAMAGEARMOUR:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     value=get_user_ability_value(
                        ABL_SPELLDAMAGE,-1,plr,0,NULL)
                        *value/100+value;
                     dmg=0;
                     if (user_has_ability(ABL_ANTIMAGIC,-1,
                                  tplr)) {
#ifdef GCWINNT
                        dmg=tplr->mr/2;
#else
                        dmg=tplr->mr>>1;
#endif
                        if (dmg > MRCUT_ANTIMAG) {
                           dmg=MRCUT_ANTIMAG;
                        }
                        else if (dmg < 0) {
                           dmg=0;
                        }
                     }
                     else {
                        if (tplr->mr-MR_NEUTRAL > 0) {
#ifdef GCWINNT
                           dmg=(tplr->mr-MR_NEUTRAL)/2;
#else
                           dmg=(tplr->mr-MR_NEUTRAL)>>1;
#endif
                        }
                        if (dmg > MRCUT_MAX) {
                           dmg=MRCUT_MAX;
                        }
                     }
                     if (dmg == 0) {
                        if (user_has_ability(ABL_ANTIMAGIC,-1,
                                     tplr)) {
                           dmg=value;
                        }
                        else {
                           dmg=MR_NEUTRAL-tplr->mr;
                           dmg=value*dmg/100+value;
                        }
                     }
                     else {
                        dmg=value-value*dmg/100;
                     }
                     tplr->hp-=dmg;
                     if (!told) {
                        display_spell_success(casternum,
                           targetnum,spl,plr,
                           tplr->firstname,dmg);
                     }
                     told=1;
                     if (check_kill_user(tplr,targetnum)) {
                        /*
                        the target is dead: no further abilities are applied
                        */
                        killed=1;
                        distribute_experience(casternum,0L,
                           targetnum,NOMONSTER,plr->room,
                           plr->map);
                     }
                     else if (tplr->hp <= 0 && tplr->hp+dmg > 0) {
                        knock_out_user(-1,tplr);
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Enslave Creature has no meaning against a player */
               case ABL_ENSLAVE:
                  silly_spell(casternum,spl,SK_USER);
                  break;
               /*
               Steal Hit Points: the target loses hit points and the caster
               gains them, up to his maximum
               */
               case ABL_STEALHP:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* no experience is paid for killing a player */
                        exp=0;
                        tplr->hp-=value;
                        plr->hp+=value;
                        if (plr->hp > plr->maxhp) {
                           plr->hp=plr->maxhp;
                        }
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                        if (check_kill_user(tplr,targetnum)) {
                           /*
                           the target is dead: no further abilities are applied
                           */
                           killed=1;
                           distribute_experience(casternum,
                              (long)exp,targetnum,NOMONSTER,
                              plr->room,plr->map);
                        }
                        else if (tplr->hp <= 0
                         && tplr->hp+value > 0) {
                           knock_out_user(-1,tplr);
                        }
                     }
                     else {
                        silly_spell(casternum,spl,SK_USER);
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Energy Level */
               case ABL_ENERGY:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        tplr->energy+=value;
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Summon Creature: a monster (number "value") appears in the room
               and follows the target as an enemy
               */
               case ABL_SUMMON:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        monnum=generate_monster(plr->room,
                           plr->map,-1,(long)value,0,ANYGENIDX,
                           -1,0,1);
                        if (monnum > 0) {
                           mon=get_monster_data(monnum);
                           if (mon != NULL) {
                              strcpy(mon->following,
                                   tplr->firstname);
                              mon->friendly=0;
                           }
                        }
                     }
                     else {
                        silly_spell(casternum,spl,SK_USER);
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Hunger */
               case ABL_HUNGER:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        tplr->hunger+=value;
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Thirst */
               case ABL_THIRST:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        tplr->thirst+=value;
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Heal */
               case ABL_HEAL:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        if (tplr->hp+value > tplr->maxhp) {
                           gain=tplr->maxhp-tplr->hp;
                        }
                        else {
                           gain=value;
                        }
                        tplr->hp+=gain;
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,amount);
                        }
                        told=1;
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Heal Mana */
               case ABL_HEALMANA:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        if (tplr->mana+value > tplr->maxmana) {
                           gain=tplr->maxmana-tplr->mana;
                        }
                        else {
                           gain=value;
                        }
                        tplr->mana+=gain;
                        if (tplr->mana < 0) {
                           tplr->mana=0;
                        }
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,gain);
                        }
                        told=1;
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Poison: a target that is immune to poison is not affected at all
               */
               case ABL_POISON:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (!user_has_ability(ABL_POISONIMMUNE,-1,
                                   tplr)) {
                        if (spl->duration == 0) {
                           if (tplr->poison < value) {
                              tplr->poison=value;
                           }
                           if (!told) {
                              display_spell_success(
                                 casternum,targetnum,
                                 spl,plr,
                                 tplr->firstname,value);
                           }
                           told=1;
                        }
                        else {
                           if (tplr->poison < value) {
                              tplr->poison=value;
                           }
                           if (!told) {
                              add_cast_spell_to_user(
                                 targetnum,spl->number,
                                 spl->duration,value,
                                 spl,casternum,plr,1);
                           }
                           told=1;
                        }
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /* Cure Poison */
               case ABL_CUREPOISON:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        terminate_user_poison_spell(targetnum,
                                          tplr);
                        tplr->poison-=value;
                        if (tplr->poison < 0) {
                           tplr->poison=0;
                        }
                        if (!told) {
                           display_spell_success(casternum,
                              targetnum,spl,plr,
                              tplr->firstname,value);
                        }
                        told=1;
                     }
                     else {
                        if (!told) {
                           add_cast_spell_to_user(targetnum,
                              spl->number,
                              spl->duration,value,
                              spl,casternum,plr,1);
                        }
                        told=1;
                     }
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Give Spell (temporarily): the target learns the spell named by
               "value" for as long as this spell lasts
               */
               case ABL_GIVESPELL:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        add_spell_to_spellbook(targetnum,value);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Alter HP: lasting only; the maximum and the current hit points
               rise
               */
               case ABL_ALTERHP:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->maxhp=tplr->maxhp+value;
                        tplr->hp+=value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Intellect (same pattern) */
               case ABL_INTELLECT:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->intel=tplr->intel+value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Wisdom (same pattern; the stat is called wil) */
               case ABL_WISDOM:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->wil=tplr->wil+value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Strength (same pattern) */
               case ABL_STRENGTH:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->str=tplr->str+value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Health (same pattern) */
               case ABL_HEALTH:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->hea=tplr->hea+value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Agility (same pattern) */
               case ABL_AGILITY:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->agi=tplr->agi+value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /* Alter Charm (same pattern) */
               case ABL_CHARM:
                  switch (spl->target) {
                  /* aimed at one target */
                  case TGT_SINGLE:
                  case TGT_SELF:
                  case TGT_SELFORSINGLE:
                  case TGT_ANY:
                  case TGT_MONORSINGLE:
                     if (spl->duration == 0) {
                        /* an instant version of this ability makes no sense */
                        silly_spell(casternum,spl,SK_USER);
                     }
                     else if (told
                         || add_cast_spell_to_user(targetnum,
                            spl->number,spl->duration,
                            value,spl,casternum,plr,0)
                         >= 0) {
                        told=1;
                        tplr->cha=tplr->cha+value;
                        calculate_secondary_stats(targetnum,CALC_KEEPCUR);
                     }
                     break;
                  /* an area spell cannot be aimed at one player */
                  case TGT_DIVAREA:
                  case TGT_DIVAREAINCL:
                  case TGT_DIVATTACK:
                  case TGT_DIVPARTY:
                  case TGT_FULLAREA:
                  case TGT_FULLATTACK:
                  case TGT_FULLPARTY:
                     silly_spell(casternum,spl,SK_USER);
                     break;
                  default:
                     break;
                  }
                  break;
               /*
               Cast on ending: an instant spell chains the spell named by
               "value" once this one has finished
               */
               case ABL_ENDCAST:
                  if (spl->duration == 0) {
                     endspell=value;
                  }
                  break;
               /*
               Cast on ending chance: percent chance of that chain, 100 if
               not given
               */
               case ABL_ENDCASTCHANCE:
                  endchance=value;
                  break;
               }
            }

            /* a teleport, if the spell named a room and map */
            if (!killed && teleportroom != 0L && teleportmap != 0L
             && is_addon_activated(teleportmap)) {
               /*
               tell everyone about the teleport.  (sic) The target's number
               passed to display_spell_success() is the caster's, so the
               caster is shown the target's line
               */
               if (!told) {
                  display_spell_success(casternum,casternum,spl,
                     plr,tplr->firstname,value);
               }
               /*
               the target stops dragging anybody and following anybody, then is
               moved
               */
               tplr->dragging=-1;
               stop_following(targetnum,-1);
               set_user_location(targetnum,teleportroom,
                           teleportmap,0);
            }
         }
      }
      else {
         /* not enough energy or mana */
         if (!inautocmb) {
            prf(ANSI_CLRLINE ANSI_LTREDBLK);
            if (plr->energy < spl->energy) {
               prf("You have already %s this round!\r",
                   cls->magery == MAGERY_KAI ? "invoked a power"
                   : "cast a spell");
               tell_user(casternum);
            }
            else if (plr->mana < spl->mana) {
               cls=get_class_data(plr->class);
               if (cls == NULL) {
                  return(0);
               }
               prf("You do not have enough %s.\r",
                   cls->magery == MAGERY_KAI
                   ? "kai to invoke that power"
                   : "mana to cast that spell");
            }
            tell_user(casternum);
         }
         else {
            if (plr->energy >= spl->energy) {
               plr->energy-=(spl->energy > 0 ? spl->energy : 0);
            }
            done=1;
         }
         /*
         a lack on the very first attempt makes the whole cast count as failed
         (return value 0)
         */
         if (tries == 1) {
            rc=0;
         }
      }

      /* "Cast on ending": maybe chain a second spell at the target */
      if (!killed && endspell != 0 && genrdn(0,100) < endchance) {
         /*
         the chained spell is cast by this same engine, at the same target
         */
         spl2=alloc_get_spell_data(endspell);
         cast_user_target(spl2,casternum,targetnum,manual,flag);
         free_spell_data(&spl2);
         /* the chain happens only once */
         endspell=0;
         endchance=100;
         done=1;
      }
   }
   if (!killed) {
      /*
      auto-combat carries on with this spell; a lack of mana empties the combat
      energy
      */
      if (inautocmb) {
         if (plr->mana < spl->mana) {
            plr->energy=0;
         }
         engage_autocombat(casternum,targetnum,NOMONSTER,1,spl->number);
      }
      /* work out the target's stats again */
      calculate_secondary_stats(targetnum,CALC_KEEPCUR);
      return(rc);
   }
   /* the target was killed */
   return(2);
}

/*
Copy propagation (-Op) is switched on again for cast_monster_target() and
the rest of the file.  This function keeps the caster's energy
(plr->energy) and the value magres-50 in temporaries instead of reading
them again, which only the optimiser does; with -O-p it differs from its
first instruction on.
*/
#ifndef GCWINNT
#pragma option -Op
#endif
/*
Casts a spell on a monster: the CAST command with a monster as the target
(cmd_cast, 23:0ACC), autocombat casting (restart_autocombat, 15:09B4, and
do_autocombat_for_user, 15:0D09), all with manual 0, and items that cast
such a spell when used (use_monster_target, 14:0D59, with manual 1).

The order of events:
  1. the caster must be able to act: alive, not confused, not too afraid
     to fight, not under "Magebind" (or "Kai Bind" for a Kai power), and
     the spell must be one that may be aimed at a monster ("Monster",
     "Monster or Single" or "Any" target);
  2. the monster must still exist and stand in the caster's room, the
     caster must be of the spell's level, and a protected room stops the
     attack (unless a tournament is running or the caster is a sysop in
     debug mode); some monsters can only be hit by certain spells;
  3. a cast from an item needs a spell of no magery at all; attacking a
     good monster from an item costs evil points;
  4. if the caster has the energy and the mana, the spell's abilities are
     checked first: some spells only work on undead, animals or living
     things, a spell component may be used up, "Enslave Creature" is
     resisted with the monster's charm resistance instead of its magic
     resistance, and so on.  A monster with "Spell Immunity" above the
     spell's level is not affected at all;
  5. then the cast itself, tried up to MAXTRIES (20) times while the
     caster has the energy (autocombat keeps trying until it runs out):
     the success roll (spellcasting plus difficulty, at most MAXCHANCE),
     the monster's resistance to the spell's element, and its magic
     resistance roll; on success
     the strength is rolled between the spell's minimum and maximum
     (raised with the caster's level), reduced by the element resistance,
     and each ability of the spell is applied to the monster (damage,
     healing, poison, enslaving, summoning, ...).  An instant attack
     spell (type Auto-Combat, Poison or "Change me") cast by hand,
     outside autocombat, does not fire yet: it starts combat
     ("*Combat Engaged*") and hands the spell to autocombat, and a
     monster that has a guard in the room may be protected by it;
  6. a spell with a "Cast on ending" ability casts that spell on the
     monster afterwards, with the chance from "Cast on ending chance".

Returns 1 when the cast happened (or started combat), and 0 when it was
refused or failed at the first attempt.  The caster's prompt and the
room are told everything that happens.
*/
char EXPORT
cast_monster_target(               /* cast a spell on a monster            */
struct spell *spl,                 /*   spell being cast                   */
int casternum,                     /*   user number of the caster          */
unsigned long monnum,              /*   active-monster number of the target */
char manual)                       /*   1 = cast from an item when used    */
{
     struct player *plr;           /* the caster                           */
     struct actmon *mon;           /* the target monster                   */
     struct monster *kmon;         /* its known-monster record             */
     struct class *cls;            /* the caster's class                   */
     struct room *rm;              /* the caster's room                    */
     int i;                        /* ability slot, then monster slot      */
     int maxadd;                   /* rise of the maximum with level       */
     int minadd;                   /* rise of the minimum with level       */
     int heal;                     /* hit points a Heal adds               */
     int power;                    /* strength rolled for the cast         */
     int minval;                   /* minimum strength after level bonus   */
     int maxval;                   /* maximum strength after level bonus   */
     int level;                    /* caster's level, held to the cap      */
     char success;                 /* 1 = the casting roll worked          */
     int amount;                   /* the roll, then a slot's strength     */
     int resval;                   /* monster's resistance to the element  */
     int magres;                   /* monster's magic resistance           */
     char resisted;                /* 1 = the monster resisted             */
     char told;                    /* 1 = the first message went out       */
     char done;                    /* 1 = no further attempt               */
     int tries;                    /* attempts made so far                 */
     char killed;                  /* 1 = the monster died                 */
     char result;                  /* result: 0 failed, 1 cast             */
#ifdef GCWINNT
     USHORT splevel;             /* the spell's level                    */
#else
     unsigned splevel;             /* the spell's level                    */
#endif
     char nonmagical;              /* Non Magical Spell                    */
     long protnum;                 /* guard that steps in for the target   */
#ifdef GCWINNT
     SHORT guardnum;                 /* known number of the target's guards  */
#else
     int guardnum;                 /* known number of the target's guards  */
#endif
     int endspell;                 /* "Cast on ending" spell number        */
     int endchance;                /* its chance in percent                */
     struct spell *endspl;         /* that spell's record                  */
     int damage;                   /* damage or healing worked out         */
     char tgtname[32];             /* the target's name for the messages   */

     /* the caster's record and the target monster */
     plr=get_player(casternum);
     mon=get_monster_data(monnum);
     /* nothing rolled, applied or killed yet; the result starts as 1 (cast) */
     success=0;
     resval=0;
     magres=0;
     killed=0;
     result=1;
     nonmagical=0;
     protnum=0L;
     guardnum=0;
     endspell=0;
     endchance=100;
     /* without a spell or a caster record there is nothing to do */
     if (spl == NULL || plr == NULL) {
          return(0);
     }

     /*
     A confused caster does something else (check_confusion() has said
     what).  In autocombat the round is used up and combat goes on.
     */
     if (check_confusion(casternum,plr)) {
          if (inautocmb) {
               plr->energy=0;
               engage_autocombat(casternum,NOUSER,monnum,1,spl->number);
#ifndef GCWINNT
               return(0);
#endif
          }
          return(0);
     }

     /*
     A dead caster, or one too afraid to fight (the "Flee" ability), cannot
     cast.  If this cast came from autocombat, autocombat is ended.
     */
     if (plr->hp <= 0 || (plr->status2&ST2_AFRAID)) {
          if (inautocmb) {
               display_autocombat_broken(casternum,0);
#ifndef GCWINNT
               return(0);
#endif
          }
          return(0);
     }

     /* a new cast: the "already told" message flags start clear */
     clear_spell_told_flags();

     /* "Magebind" stops all spells */
     if (user_has_ability(ABL_MAGEBIND,-1,plr)) {
          prf(ANSI_LTREDBLK);
          prf("Your spell fails!\r");
          tell_user(casternum);
          return(0);
     }

     /* the caster's class; "Kai Bind" stops the powers of a Kai class */
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return(0);
     }
     if (cls->magery == MAGERY_KAI && !manual
      && user_has_ability(ABL_KAIBIND,-1,plr)) {
          prf(ANSI_LTREDBLK);
          prf("Your power fails!\r");
          tell_user(casternum);
          return(0);
     }

     /* only "Monster", "Monster or Single" and "Any" spells may be used */
     if (spl->target != TGT_MONSTER && spl->target != TGT_MONORSINGLE
      && spl->target != TGT_ANY) {
          prf(ANSI_LTREDBLK);
          prf("You may not cast that spell on a monster!\r");
          tell_user(casternum);
          return(0);
     }

     /*
     The monster is gone (killed or moved on since the command was
     typed).  The test of the autocombat flags has an empty body; whatever
     it once did is gone.  A sysop in debug mode is told.
     */
     if (mon == NULL) {
          if (!inautocmb && !autocasting) {
          }
          if (uflags[casternum].debug) {
               prf("DEBUG : LOST MONSTER TARGET.\r");
               tell_user(casternum);
#ifndef GCWINNT
               return(0);
#endif
          }
          return(0);
     }

     /* the monster's known-monster (master) record */
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          return(0);
     }

     /* the monster must be in the caster's room */
     if (mon->room != plr->room || mon->map != plr->map) {
          if (!inautocmb) {
               prf("%s is not in this room!\r",mon->name);
               tell_user(casternum);
#ifndef GCWINNT
               return(0);
#endif
          }
          return(0);
     }

     /* the caster must be of the spell's level */
     if (plr->level < spl->level) {
          prf("You are not of a high enough level to cast that spell.\r");
          tell_user(casternum);
          return(0);
     }

     /* the caster's room */
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return(0);
     }
     /* the target is in view again (inferred from the status name) */
     plr->status&=~ST_TARGETGONE;

     /*
     No attacks in a protected room, except during a tournament
     (TOURN_ON) or by a sysop in debug mode.  display_protected_reason()
     shows the room's own reason when it has one; otherwise the standard
     message is shown.
     */
     if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)
      && !uflags[casternum].debug) {
          /*
          clear the prompt line, then give the room's own reason if it has one
          */
          prf(ANSI_CLRLINE);
          if (!display_protected_reason(plr)) {
               prf("You are overcome with a feeling of guilt and break off"
                   " your attack.\r");
               tell_user(casternum);
#ifndef GCWINNT
               return(0);
#endif
          }
          return(0);
     }

     /* some monsters can only be hit by certain spells */
     if (!spell_can_hit_monster(mon,kmon,spl)) {
          prf("You are not using the required spell to hit this"
              " monster!\r");
          tell_user(casternum);
          return(0);
     }

     /*
     A cast from an item: the spell must belong to no magery (a spell of a
     magery cannot be cast from an item at all; a sysop in debug mode is
     told when the caster's class could not have cast it either).  Such a
     cast never fails the success roll.
     */
     if (manual) {
          if (spl->magery != MAGERY_NONE) {
               if (cls->magery != spl->magery
                || cls->magelvl < spl->magelvl) {
                    /* a sysop in debug mode is told why the cast is refused */
                    if (uflags[casternum].debug) {
                         prf("DEBUG : INCORRECT MAGERY GROUP/LEVEL. FAIL"
                             " CAST.\r");
#ifdef GCWINNT
                             tell_user(casternum);
                        }
                   }
                   return(0);
#else
                         tell_user(casternum);
                         return(0);
                    }
               }
               return(0);
#endif
          }
          /* a cast from an item never fails the success roll */
          success=1;
          /* attack spells can be an evil act; general spells cannot */
          switch (spl->type) {
          case SPT_GENERAL:
          default:
               break;
          case SPT_AUTOCOMBAT:
          case SPT_POISON:
          case SPT_CHANGEME:
               /*
               Attacking a good monster (Good or Lawful Good) that is not
               following the caster is an evil act, except in a safe
               arena.  add_evil_points() returns 1 when the caster backs
               off (he asked to be warned first).
               */
               if (rm->type != ROOM_COLLISEUM || !arenasafe) {
                    if (mon->alignment == ALIGN_GOOD
                     || mon->alignment == ALIGN_LAWFULGOOD) {
                         if (!sameas(mon->following,plr->firstname)) {
                              if (add_evil_points(casternum,-1,EVIL_SPELL_PTS,
                                                  EVIL_TICKS,KIND_ATTACK)) {
                                   return(0);
                              }
                              /*
                              The monster may turn on the caster: unless
                              it is charmed or an angel, it follows him
                              (as an enemy) when a roll of 1 to 99 is below its
                              follow chance, or always when it is Neutral,
                              Good or Lawful Good.  A guard only does so
                              when it follows no one yet.
                              */
                              if (!(mon->flags&AMF_CHARMED)
                               && mon->montype != MTYPE_ANGEL) {
                                   if ((genrdn(1,100) < mon->followpct
                                     || mon->alignment == ALIGN_NEUTRAL
                                     || mon->alignment == ALIGN_GOOD
                                     || mon->alignment == ALIGN_LAWFULGOOD)
                                    && (mon->montype != MTYPE_GUARD
                                     || mon->following[0] == '\0')) {
                                        mon->dirty=1;
                                        strcpy(mon->following,
                                               plr->firstname);
                                        mon->friendly=0;
                                   }
                              }
                         }
                    }
               }
               break;
          }
     }

     /* casting ends sneaking and resting, and reveals a hidden caster */
     plr->status&=~(ST_SNEAKING|ST_RESTING);
     plr->hidden=0;

     /*
     With enough energy left this round and enough mana (kai), look at the
     spell's abilities before casting.
     */
     if (plr->energy >= spl->energy && plr->mana >= spl->mana) {
          /* check each of the spell's ability slots before casting */
          for (i=0 ; i < NRECABILS ; i++) {
               switch (spl->abilities[i]) {
               case ABL_NONMAGICAL:
                    /* "Non Magical Spell": no Spell Immunity check below */
                    nonmagical=1;
                    break;
               case ABL_KILLDEAD:
                    /* "Kill Dead" only works on undead monsters */
                    if (!kmon->undead) {
                         prf("Your spell has no effect on %s.\r",mon->name);
                         tell_user(casternum);
                         return(0);
                    }
                    break;
               case ABL_AFFECTSANIMAL:
                    /* "Affects Animal" only works on animals */
                    if (!monster_has_ability(ABL_ANIMAL,0,mon,kmon)) {
                         prf("Your spell has no effect on %s.\r",mon->name);
                         tell_user(casternum);
                         return(0);
                    }
                    break;
               case ABL_AFFECTSLIVING:
                    /* "Affects Living" does not work on "Non Living" ones */
                    if (monster_has_ability(ABL_NONLIVING,0,mon,kmon)) {
                         prf("Your spell has no effect on %s.\r",mon->name);
                         tell_user(casternum);
                         return(0);
                    }
                    break;
               case ABL_ENSLAVE:
                    /* enslaving is resisted with the charm resistance */
                    magres=kmon->charmres;
                    break;
               case ABL_EVILINCOMBAT:
                    /*
                    "Evil in Combat": the same evil-act rule as an attack
                    spell cast from an item (see above).
                    */
                    if (rm->type != ROOM_COLLISEUM || !arenasafe) {
                         if (mon->alignment == ALIGN_GOOD
                          || mon->alignment == ALIGN_LAWFULGOOD) {
                              if (!sameas(mon->following,plr->firstname)) {
                                   if (add_evil_points(casternum,-1,
                                            EVIL_SPELL_PTS,EVIL_TICKS,
                                            KIND_ATTACK)) {
                                        return(0);
                                   }
                                   if (!(mon->flags&AMF_CHARMED)
                                    && mon->montype != MTYPE_ANGEL) {
                                        if ((genrdn(1,100) < mon->followpct
                                          || mon->alignment
                                             == ALIGN_NEUTRAL
                                          || mon->alignment == ALIGN_GOOD
                                          || mon->alignment
                                             == ALIGN_LAWFULGOOD)
                                         && (mon->montype != MTYPE_GUARD
                                          || mon->following[0] == '\0')) {
                                             mon->dirty=1;
                                             strcpy(mon->following,
                                                    plr->firstname);
                                             mon->friendly=0;
                                        }
                                   }
                              }
                         }
                    }
                    break;
               case ABL_COMPONENT:
                    /*
                    "Spell Component": the item whose number is the slot's
                    value is used up; without it the cast does not happen
                    (use_spell_component() has said why).
                    */
                    if (!use_spell_component(plr,casternum,spl,
                                             spl->abilvals[i])) {
                         if (uflags[casternum].debug) {
                              prf("SPELL COMPONENTS NOT CONFIRMED.\r FAIL"
                                  " CAST.\r");
                              tell_user(casternum);
#ifndef GCWINNT
                              return(0);
#endif
                         }
                         return(0);
                    }
                    break;
               /* every other ability needs no check before the cast */
               default:
                    break;
               }
          }
          /* all checks passed: the cast may be tried */
          done=0;
     }
     else if (inautocmb) {
          /*
          Not enough energy or mana in autocombat: the energy of the
          attempt is spent when there is enough of it, and the cast ends.
          */
          if (plr->energy >= spl->energy) {
               plr->energy-=(spl->energy > 0 ? spl->energy : 0);
          }
          done=1;
     }
     else {
          /* by hand, a lack of energy or mana is reported by the cast loop */
          done=0;
     }

     /*
     "Spell Immunity": a monster whose immunity value is above the spell's
     level is not affected (outside autocombat, and unless the spell is
     "Non Magical Spell").
     */
     if (!inautocmb && !nonmagical) {
          splevel=spl->level;
          if (get_monster_ability_value(ABL_SPELLIMMUNE,0L,mon,kmon)
              > splevel) {
               prf("Your spell has no effect on %s.\r",mon->name);
               tell_user(casternum);
               return(0);
          }
     }

     /*
     The monster's magic resistance: its "Magic Resistance" ability plus
     the known monster's own value, at least 1 ("Enslave Creature" has
     already put the charm resistance here).
     */
     if (magres == 0) {
          magres=get_monster_ability_value(ABL_MAGICRESIST,0L,mon,kmon)
                +kmon->magicres;
          magres=(magres < 1 ? 1 : magres);
     }
     /* keep the target's name for the messages (mon may be re-aimed later) */
     strcpy(tgtname,mon->name);

     /*
     The cast.  A combat spell is tried again (up to 20 times) while
     nothing stops it, as long as the caster has energy; a general spell
     and a cast from an item are tried once.
     */
     tries=0;
     while (!done && !killed && tries < MAXTRIES) {
          /* each attempt starts with nothing told and nothing resisted */
          told=0;
          resisted=0;
          /* an item cast is a single attempt; otherwise the roll decides */
          if (manual) {
               done=1;
          }
          else {
               success=0;
          }
          /*
          a Kai power starts out successful (the roll can only set success)
          */
          if (cls->magery == MAGERY_KAI) {
               success=1;
          }
          tries++;
          /* every attempt tells its messages afresh */
          clear_spell_told_flags();

          /*
          The success roll, 0 to 99.  The caster succeeds when it is below
          his spellcasting plus the spell's difficulty, capped at 98 so that
          even the best caster fails now and then.  A difficulty of 200 or
          more never fails.  A cast from an item needs no roll.
          */
          amount=genrdn(0,100);
          if (!manual) {
               switch (spl->type) {
               case SPT_GENERAL:
               default:
                    /*
                    General spells are cast once, and take the caster's one
                    cast of this round (PS_CANCAST is set again at the
                    start of every round).
                    */
                    done=1;
                    /*
                    only one general spell per round: PS_CANCAST says it is
                    still free
                    */
                    if (plr->settings&PS_CANCAST) {
                         plr->settings&=~PS_CANCAST;
                         if (spl->diff >= DIFF_NOFAIL
                          || CAST_CHANCE(plr,spl) > amount) {
                              success=1;
                         }
                    }
                    else {
                         /*
                         already cast this round: refused (the cast ends here)
                         */
                         prf("You have already %s this round!\r",
                             cls->magery == MAGERY_KAI ? "invoked a power"
                                                       : "cast a spell");
                         tell_user(casternum);
                         return(0);
                    }
                    break;
               case SPT_AUTOCOMBAT:
               case SPT_POISON:
               case SPT_CHANGEME:
                    /* attacking a good monster is an evil act (see above) */
                    if (!inautocmb) {
                         if (mon->alignment == ALIGN_GOOD
                          || mon->alignment == ALIGN_LAWFULGOOD) {
                              if (!sameas(mon->following,plr->firstname)) {
                                   if (add_evil_points(casternum,-1,
                                            EVIL_SPELL_PTS,EVIL_TICKS,
                                            KIND_ATTACK)) {
                                        return(0);
                                   }
                              }
                         }
                    }

                    /*
                    An instant combat spell cast by hand starts combat with
                    the monster instead: the caster's energy for this round
                    is used up, autocombat goes on with the spell, and the
                    room is told.
                    */
                    if (!inautocmb && spl->duration == 0) {
                         prf(ANSI_CLRLINE ANSI_BROWN);
                         prf("*Combat Engaged*\r");
                         tell_user(casternum);

                         /*
                         "Guarded by Monster": another monster of the
                         known-monster number given as the value steps in
                         and takes the attack instead.  Every such guard in
                         the room starts following the caster; the last one
                         found becomes the target.
                         */
                         for (i=0 ; i < NRECABILS ; i++) {
                              switch (kmon->abilities[i]) {
                              case ABL_GUARDED:
                                   guardnum=kmon->abilvals[i];
                                   break;
                              default:
                                   break;
                              }
                         }
                         /*
                         the target is guarded: look for its guards in this
                         room
                         */
                         if (guardnum != 0) {
                              strcpy(protectedname,mon->name);
                              strcpy(mon->following,plr->firstname);
                              for (i=0 ; i < NROOMMONS ; i++) {
                                   if (rm->monsters[i] != 0) {
                                        mon=get_monster_data(rm->monsters[i]);
                                        if (mon != NULL
                                         && mon->knownnum == guardnum
                                         && mon->number != monnum) {
                                             protnum=mon->number;
                                             strcpy(mon->following,
                                                    plr->firstname);
                                        }
                                   }
                              }
                              /*
                              a guard was found: it takes the attack in the
                              target's place
                              */
                              if (protnum != 0) {
                                   monnum=protnum;
#ifdef GCWINNT
                                   mon=get_monster_data(monnum);
#else
                                   mon=get_monster_data((unsigned)protnum);
#endif
                                   if (mon != NULL) {
                                        prf("%s moves to protect %s\r",
                                            mon->name,protectedname);
                                        tell_user(casternum);
                                   }
                              }
                              else {
                                   /*
                                   no guard found: the attack stays with the
                                   original target
                                   */
                                   mon=get_monster_data((unsigned)monnum);
                              }
                              /* the new target has vanished */
                              if (mon == NULL) {
                                   return(0);
                              }
                         }
                         /*
                         tell the room that the caster moves to cast the spell
                         */
                         prf(ANSI_CLRLINE ANSI_BROWN);
                         prf("%s moves to cast %s upon %s.\r",plr->firstname,
                             spl->name,mon->name);
                         tell_room(plr->map,plr->room,casternum,-1,
                                   TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                   TELL_NOCOLOR);
                         /*
                         this round's energy is used up; autocombat carries on
                         with the spell
                         */
                         plr->energy=0;
                         engage_autocombat(casternum,NOUSER,monnum,1,
                                           spl->number);

                         /* the monster may turn on the caster (see above) */
                         if (!(mon->flags&AMF_CHARMED)
                          && mon->montype != MTYPE_ANGEL) {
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
                         return(1);
                    }

                    /* combat spells do not use up the cast of the round */
                    if (spl->diff >= DIFF_NOFAIL
                     || CAST_CHANCE(plr,spl) > amount) {
                         success=1;
                    }
                    break;
               }
          }

          /*
          On success, an attack spell is weakened by the monster's
          resistance to its element (cold, heat, stone, lightning, water,
          poison); the percentage is taken off the strength below.
          */
          if (success) {
               switch (spl->type) {
               case SPT_GENERAL:
               default:
                    break;
               case SPT_AUTOCOMBAT:
               case SPT_POISON:
               case SPT_CHANGEME:
                    /*
                    look up the target's resistance to the spell's element
                    */
                    switch (spl->element) {
                    case ELEM_COLD:
                         resval=get_monster_ability_value(ABL_COLDDEFENCE,0L,
                                                          mon,kmon);
                         break;
                    case ELEM_HOT:
                         resval=get_monster_ability_value(ABL_HOTDEFENCE,0L,
                                                          mon,kmon);
                         break;
                    case ELEM_STONE:
                         resval=get_monster_ability_value(ABL_RESISTSTONE,
                                                          0L,mon,kmon);
                         break;
                    case ELEM_POISON:
                         resval=get_monster_ability_value(ABL_POISONIMMUNE,
                                                          0L,mon,kmon);
                         break;
                    case ELEM_WATER:
                         resval=get_monster_ability_value(ABL_RESISTWATER,
                                                          0L,mon,kmon);
                         break;
                    case ELEM_LIGHTNING:
                         resval=get_monster_ability_value(
                                ABL_RESISTLIGHTNING,0L,mon,kmon);
                         break;
                    /* normal (and unknown) elements: no resistance */
                    case ELEM_NORMAL:
                    default:
                         break;
                    }
                    break;
               }
          }

          /* the caster must still have the energy and the mana (kai) */
          if (plr->energy >= spl->energy
           && plr->mana >= spl->mana) {
               /*
               The magic resistance roll: always for some spells, only
               against a monster with "Anti Magic" for others.  A
               successful cast is resisted when a roll of 1 to 99 is at
               most half the resistance (capped at 98).
               */
               if ((spl->resmode == SRES_ALWAYS
                 || (monster_has_ability(ABL_ANTIMAGIC,0,mon,kmon)
                  && spl->resmode == SRES_ANTIMAG))
                && success
                && genrdn(1,100) <= (magres/2 > MAXCHANCE ? MAXCHANCE
                                         : magres/2)) {
                    resisted=1;
               }
               if (resisted) {
                    /*
                    Resisted: the energy is spent and half the mana; the
                    caster and the room are told.
                    */
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("You attempt to cast %s at %s, but the spell is"
                        " resisted.\r",spl->name,mon->name);
                    prf_prompt(casternum);
                    tell_user(casternum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("%s resisted %s's %s.\r",mon->name,plr->firstname,
                        spl->name);
                    tell_room(plr->map,plr->room,casternum,-1,TRN_MEDIUM,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    plr->energy-=(spl->energy > 0 ? spl->energy : 0);
                    plr->mana-=(spl->mana/2 > 0 ? spl->mana/2 : 0);
               }
               else if (success) {
                    /* spend the energy and the mana (kai) of the spell */
                    plr->energy-=(spl->energy > 0 ? spl->energy : 0);
                    if (plr->mana > 0) {
                         plr->mana-=(spl->mana > 0 ? spl->mana : 0);
                    }

                    /*
                    The caster's level for the spell's level bonuses, no
                    higher than the spell's level cap when it has one.
                    */
#ifdef GCWINNT
                    if (spl->levelcap > 0 && plr->level > spl->levelcap) {
                         level=spl->levelcap;
                    }
                    else {
                         level=plr->level;
                    }
#else
                    level=(spl->levelcap > 0 && plr->level > spl->levelcap)
                         ? spl->levelcap : plr->level;
#endif

                    /*
                    Level bonuses: the maximum rises by maxinc for every
                    maxlvls levels, the minimum by mininc for every
                    minlvls levels.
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

                    /*
                    Roll the strength between the raised minimum and
                    maximum (a minimum above the maximum is taken as the
                    maximum), then take off the element resistance in
                    percent.
                    */
                    minval=spl->minval+minadd;
                    maxval=spl->maxval+maxadd;
                    if (minval > maxval) {
                         minval=maxval;
                    }
                    amount=genrdn(0,maxval-minval+1);
                    amount+=minval;
                    amount=(long)amount*(100L-resval)/100L;
                    power=amount;

                    /* SYSOP DEBUG on: show the ranges and the roll */
                    if (uflags[casternum].debug == DBG_ON) {
                         prf("Min/Max %d/%d -- Spell Min/Max %d/%d  (%d)\r",
                             minval,maxval,spl->minval,spl->maxval,amount);
                         tell_user(casternum);
                    }

                    /*
                    Apply each of the spell's abilities to the monster,
                    until one of them kills it.
                    */
                    for (i=0 ; i < NRECABILS && !killed ; i++) {
                         /* a slot with its own value uses it, not the roll */
#ifdef GCWINNT
                         if (spl->abilvals[i] == 0) {
                              amount=power;
                         }
                         else {
                              amount=spl->abilvals[i];
                         }
#else
                         amount=(spl->abilvals[i] == 0) ? power
                                                        : spl->abilvals[i];
#endif

                         /*
                         SYSOP DEBUG on: show the ability's name and
                         amount.  (sic) The test lets ability numbers up to
                         190 through, but abilnames[] has 189 entries (0 to
                         188).
                         */
#ifdef GCWINNT
                         if (uflags[casternum].debug == DBG_ON
                          && spl->abilities[i] <= 190
                          && spl->abilities[i] != ABL_NONE) {
#else
                         if (uflags[casternum].debug == DBG_ON
                          && (unsigned)spl->abilities[i] <= 190
                          && spl->abilities[i] != ABL_NONE) {
#endif
                              prf(ANSI_CLRLINE);
                              prf("%s (%d)\r",abilnames[spl->abilities[i]],
                                  amount);
                              tell_user(casternum);
                         }

                         /* apply the ability; checks and markers do nothing */
                         switch (spl->abilities[i]) {
                         default:
                              /*
                              Any other ability is a lasting effect: an
                              instant spell of it makes no sense ("silly
                              spell"); a lasting one is put into the
                              monster's spell slots, once per cast.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        silly_spell(casternum,spl,SK_MONSTER);
                                   }
                                   else {
                                        if (!told) {
                                             add_cast_spell_to_monster(
                                                  (unsigned)monnum,
                                                  spl->number,spl->duration,
                                                  amount,spl,casternum,plr);
                                        }
                                        told=1;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_NONE:
                         case ABL_KILLDEAD:
                         case ABL_DETECTMAGIC:
                         case ABL_EVILINCOMBAT:
                         case ABL_AFFECTSANIMAL:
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
                         case ABL_NONMAGICAL:
                         case ABL_TEXTBLOCK:
                         case ABL_TERMSPELL:
                              /* checks and markers, nothing to apply */
                              break;
                         case ABL_CLEARITEM:
                              /*
                              "Clear Item": remove the item whose number is
                              the slot's value from the caster's room.
                              */
                              erase_item_from_room(plr->room,plr->map,amount);
                              break;
                         case ABL_DAMAGENOARMOUR:
                              /*
                              "Inflict Damage Ignoring Armour": the damage,
                              scaled by the caster's "Alter spell damage",
                              is taken off the monster's hit points.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   mon->dirty=1;
                                   damage=scale_spell_amount(amount,plr);
                                   mon->hp-=damage;
                                   if (!told) {
                                        display_spell_success(casternum,-1,
                                             spl,plr,tgtname,damage);
                                   }
                                   told=1;
                                   if (check_kill_monster(mon,casternum)) {
                                        /*
                                        Killed: the experience (the
                                        monster's exp times its level) is
                                        shared out and every autocombat
                                        against it ends.
                                        */
                                        killed=1;
                                        distribute_experience(casternum,
                                             kmon->exp*kmon->level,NOUSER,
                                             monnum,plr->room,plr->map);
                                        kill_autocombat_against_monster(
                                             (int)monnum);
                                   }
                                   else if (kmon != NULL
                                         && kmon->montype != MTYPE_ANGEL) {
                                        /*
                                        It may turn on the caster: a roll
                                        of 1 to 99 below its follow chance.
                                        */
                                        if (genrdn(1,100) < kmon->followpct) {
                                             mon->dirty=1;
                                             strcpy(mon->following,
                                                    plr->firstname);
                                             mon->friendly=0;
                                        }
                                   }
                                   else if (sameas(mon->following,
                                                   plr->firstname)) {
                                        /* a follower stops being friendly */
                                        mon->friendly=0;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_SLAY:
                              /*
                              "Slay": an instant spell takes off two hit
                              points more than the monster has.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        mon->dirty=1;
                                        amount=mon->hp+2;
                                        mon->hp-=amount;
                                        if (!told) {
                                             display_spell_success(
                                                  casternum,-1,spl,plr,
                                                  tgtname,amount);
                                        }
                                        told=1;
                                        /* did that kill the monster? */
                                        if (check_kill_monster(mon,
                                                               casternum)) {
                                             killed=1;
                                             distribute_experience(
                                                  casternum,
                                                  kmon->exp*kmon->level,NOUSER,
                                                  monnum,plr->room,
                                                  plr->map);
                                             kill_autocombat_against_monster(
                                                  (int)monnum);
                                        }
                                   }
                                   else {
                                        silly_spell(casternum,spl,SK_MONSTER);
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_DAMAGEARMOUR:
                              /*
                              "Inflict Damage on Armour": the damage is
                              raised by the caster's "Alter spell damage"
                              percentage, then the monster's magic
                              resistance takes a share off: half of it, at
                              most 75%, against a monster with "Anti
                              Magic"; otherwise half of what is above 50, at
                              most 50%.  When that share is 0, an "Anti
                              Magic" monster takes the full damage and any
                              other gets more, by (50 - resistance)
                              percent.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   amount=amount+get_user_ability_value(
                                        ABL_SPELLDAMAGE,-1,plr,0,NULL)
                                        *amount/100;
                                   damage=0;
                                   if (monster_has_ability(ABL_ANTIMAGIC,0,
                                                           mon,kmon)) {
                                        damage=magres/2;
                                        if (damage > MRCUT_ANTIMAG) {
                                             damage=MRCUT_ANTIMAG;
                                        }
                                        else if (damage < 0) {
                                             damage=0;
                                        }
                                   }
                                   else {
                                        /*
                                        half of the resistance above 50 (the
                                        original works out magres-50 twice)
                                        */
                                        if (magres-MR_NEUTRAL > 0) {
                                             damage=(magres-MR_NEUTRAL)/2;
                                        }
                                        if (damage > MRCUT_MAX) {
                                             damage=MRCUT_MAX;
                                        }
                                   }
                                   if (damage == 0) {
                                        if (monster_has_ability(
                                            ABL_ANTIMAGIC,0,mon,kmon)) {
                                             damage=amount;
                                        }
                                        else {
                                             damage=MR_NEUTRAL-magres;
                                             damage=amount*damage/100
                                                   +amount;
                                        }
                                   }
                                   else {
                                        damage=amount-amount*damage/100;
                                   }
                                   mon->dirty=1;
                                   mon->hp-=damage;
                                   if (!told) {
                                        display_spell_success(casternum,-1,
                                             spl,plr,tgtname,damage);
                                   }
                                   told=1;
                                   /* did that kill the monster? */
                                   if (check_kill_monster(mon,casternum)) {
                                        killed=1;
                                        distribute_experience(casternum,
                                             kmon->exp*kmon->level,NOUSER,
                                             monnum,plr->room,plr->map);
                                        kill_autocombat_against_monster(
                                             (int)monnum);
                                   }
                                   else if (kmon != NULL
                                         && kmon->montype != MTYPE_ANGEL) {
                                        /*
                                        it may turn on the caster, as above
                                        */
                                        if (genrdn(1,100) < kmon->followpct) {
                                             mon->dirty=1;
                                             strcpy(mon->following,
                                                    plr->firstname);
                                             mon->friendly=0;
                                        }
                                   }
                                   else if (sameas(mon->following,
                                                   plr->firstname)) {
                                        mon->friendly=0;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_ENSLAVE:
                              /*
                              "Enslave Creature": a caster of at least the
                              monster's charm level makes it a friendly,
                              charmed follower; a lasting spell is also put
                              into its spell slots.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (plr->level >= kmon->charmlvl) {
                                        if (spl->duration == 0) {
#ifdef GCWINNT
                                                  mon->dirty=1;
                                                  strcpy(mon->following,plr->firstname);
                                                  mon->friendly=1;
                                                  mon->flags|=AMF_CHARMED;
                                             }
                                             else {
                                                  if (!told) {
#else
                                             /*
                                             An instant spell has nothing more
                                             to do here (the original has an
                                             empty branch).
                                             */
                                        }
                                        else {
                                             if (!told) {
#endif
                                                  add_cast_spell_to_monster(
                                                       (unsigned)monnum,
                                                       spl->number,
                                                       spl->duration,amount,
                                                       spl,casternum,plr);
                                             }
                                             told=1;
#ifdef GCWINNT
                                             mon->dirty=1;
                                             strcpy(mon->following,plr->firstname);
                                             mon->friendly=1;
                                             mon->flags|=AMF_CHARMED;
#endif
                                        }
#ifndef GCWINNT
                                        /*
                                        the monster becomes a friendly, charmed
                                        follower of the caster
                                        */
                                        mon->dirty=1;
                                        strcpy(mon->following,plr->firstname);
                                        mon->friendly=1;
                                        mon->flags|=AMF_CHARMED;
#endif
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_STEALHP:
                              /*
                              "Steal Hit Points": the monster loses them and
                              the caster gains them (up to his maximum).
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        /*
                                        take the hit points from the monster
                                        and give them to the caster
                                        */
                                        mon->dirty=1;
                                        mon->hp-=amount;
                                        plr->hp+=amount;
                                        /* never above the caster's maximum */
                                        if (plr->hp > plr->maxhp) {
                                             plr->hp=plr->maxhp;
                                        }
                                        if (!told) {
                                             display_spell_success(
                                                  casternum,-1,spl,plr,
                                                  tgtname,amount);
                                        }
                                        told=1;
                                        /* did that kill the monster? */
                                        if (check_kill_monster(mon,
                                                               casternum)) {
                                             killed=1;
                                             distribute_experience(
                                                  casternum,
                                                  kmon->exp*kmon->level,NOUSER,
                                                  monnum,plr->room,
                                                  plr->map);
                                             kill_autocombat_against_monster(
                                                  (int)monnum);
                                        }
                                        else if (kmon != NULL
                                              && kmon->montype
                                                 != MTYPE_ANGEL) {
                                             /*
                                             it may turn on the caster, as
                                             above
                                             */
                                             if (genrdn(1,100)
                                                 < kmon->followpct) {
                                                  mon->dirty=1;
                                                  strcpy(mon->following,
                                                         plr->firstname);
                                                  mon->friendly=0;
                                             }
                                        }
                                        else if (sameas(mon->following,
                                                        plr->firstname)) {
                                             mon->friendly=0;
                                        }
                                   }
                                   else {
                                        /*
                                        a lasting spell is put into the
                                        monster's spell slots
                                        */
                                        if (!told) {
                                             add_cast_spell_to_monster(
                                                  (unsigned)monnum,
                                                  spl->number,spl->duration,
                                                  amount,spl,casternum,plr);
                                        }
                                        told=1;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_ENERGY:
                              /*
                              "Alter Energy Level": an instant spell changes
                              the monster's energy for this round.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        /*
                                        an instant spell changes the monster's
                                        energy at once
                                        */
                                        mon->dirty=1;
                                        mon->energy+=amount;
                                   }
                                   else {
                                        /*
                                        a lasting spell is put into the
                                        monster's spell slots
                                        */
                                        if (!told) {
                                             add_cast_spell_to_monster(
                                                  (unsigned)monnum,
                                                  spl->number,spl->duration,
                                                  amount,spl,casternum,plr);
                                        }
                                        told=1;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_SUMMON:
                              /*
                              "Summon Creature": a monster of the known
                              number given as the value appears in the room
                              and hunts the target.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        unsigned long newnum;
                                        struct actmon *newmon;

                                        if (!told) {
                                             display_spell_success(
                                                  casternum,-1,spl,plr,
                                                  tgtname,amount);
                                        }
                                        /*
                                        summon the monster named by the value
                                        into the caster's room (arguments as
                                        for the summon in cast_no_target():
                                        any type, any generation index, no
                                        owner, not an ally, force)
                                        */
                                        newnum=generate_monster(plr->room,
                                             plr->map,-1,(long)amount,0,
                                             ANYGENIDX,-1,0,1);
                                        /*
                                        it came into being: make it hunt the
                                        target
                                        */
                                        if (newnum > 0) {
                                             newmon=get_monster_data(newnum);
                                             if (newmon != NULL
                                              && mon != NULL) {
                                                  int j;

                                                  newmon->dirty=1;
                                                  newmon->hunting=mon->number;
                                                  /*
                                                  (sic) The new monster is
                                                  put into every free hunter
                                                  slot of the target, not
                                                  only the first.
                                                  */
                                                  for (j=0 ; j < 10 ; j++) {
                                                       if (mon->hunters[j]
                                                           == 0) {
                                                            mon->hunters[j]=
                                                               newmon->number;
                                                            mon->dirty=1;
                                                       }
                                                  }
                                                  newmon->friendly=0;
                                             }
                                        }
                                   }
                                   else {
                                        silly_spell(casternum,spl,SK_MONSTER);
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_USERLIGHT:
                         case ABL_ROOMLIGHT:
                         case ABL_HUNGER:
                         case ABL_THIRST:
                         case ABL_BLINDINGLIGHT:
                         case ABL_HEALMANA:
                              /* no effect on a monster */
                              break;
                         case ABL_HEAL:
                              /*
                              "Heal": the monster gains hit points up to its
                              maximum; it may then follow the caster as a
                              friend.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        /*
                                        heal only up to the monster's maximum
                                        hit points
                                        */
#ifdef GCWINNT
                                        if (mon->hp+amount > kmon->maxhp) {
                                             heal=kmon->maxhp-mon->hp;
                                        }
                                        else {
                                             heal=amount;
                                        }
#else
                                        heal=(mon->hp+amount > kmon->maxhp)
                                            ? kmon->maxhp-mon->hp : amount;
#endif
                                        /*
                                        only a real healing is told, and may
                                        make the monster a friend
                                        */
                                        if (heal != 0) {
                                             mon->dirty=1;
                                             mon->hp+=heal;
                                             if (!told) {
                                                  display_spell_success(
                                                       casternum,-1,spl,plr,
                                                       tgtname,amount);
                                             }
                                             told=1;
                                             if (kmon != NULL
                                              && kmon->montype != MTYPE_ANGEL
                                              && genrdn(1,100)
                                                 > kmon->followpct) {
                                                  mon->dirty=1;
                                                  strcpy(mon->following,
                                                         plr->firstname);
                                                  mon->friendly=1;
                                             }
                                        }
                                   }
                                   else {
                                        /*
                                        a lasting spell is put into the
                                        monster's spell slots
                                        */
                                        if (!told) {
                                             add_cast_spell_to_monster(
                                                  (unsigned)monnum,
                                                  spl->number,spl->duration,
                                                  amount,spl,casternum,plr);
                                        }
                                        told=1;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_POISON:
                              /*
                              "Poison": unless the monster has "Poison
                              Immunity", its poison level rises to the
                              value.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (!monster_has_ability(ABL_POISONIMMUNE,
                                                            0,mon,kmon)) {
                                        if (spl->duration == 0) {
                                             /*
                                             an instant poison sets the poison
                                             level at once
                                             */
                                             mon->dirty=1;
                                             if (mon->poison < amount) {
                                                  mon->poison=amount;
                                             }
                                             if (!told) {
                                                  display_spell_success(
                                                       casternum,-1,spl,plr,
                                                       tgtname,amount);
                                             }
                                             told=1;
                                             if (kmon != NULL
                                              && kmon->montype
                                                 != MTYPE_ANGEL) {
                                                  /*
                                                  it may turn on the caster, as
                                                  above
                                                  */
                                                  if (genrdn(1,100)
                                                      < kmon->followpct) {
                                                       mon->dirty=1;
                                                       strcpy(mon->following,
                                                              plr->firstname);
                                                       mon->friendly=0;
                                                  }
                                             }
                                             else if (sameas(mon->following,
                                                          plr->firstname)) {
                                                  mon->friendly=0;
                                             }
                                        }
                                        else {
                                             /*
                                             a lasting poison acts now and is
                                             also put into the spell slots
                                             */
                                             mon->dirty=1;
                                             if (mon->poison < amount) {
                                                  mon->poison=amount;
                                             }
                                             if (kmon != NULL
                                              && kmon->montype
                                                 != MTYPE_ANGEL) {
                                                  /*
                                                  it may turn on the caster, as
                                                  above
                                                  */
                                                  if (genrdn(1,100)
                                                      < kmon->followpct) {
                                                       mon->dirty=1;
                                                       strcpy(mon->following,
                                                              plr->firstname);
                                                       mon->friendly=0;
                                                  }
                                             }
                                             else if (sameas(mon->following,
                                                          plr->firstname)) {
                                                  mon->friendly=0;
                                             }
                                             if (!told) {
                                                  add_cast_spell_to_monster(
                                                       (unsigned)monnum,
                                                       spl->number,
                                                       spl->duration,amount,
                                                       spl,casternum,plr);
                                             }
                                             told=1;
                                        }
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_CUREPOISON:
                              /*
                              "Cure Poison": the monster's poison level
                              drops by the value (not below 0); it may then
                              follow the caster as a friend.
                              */
                              switch (spl->target) {
                              case TGT_MONSTER:
                              case TGT_ANY:
                              case TGT_MONORSINGLE:
                                   if (spl->duration == 0) {
                                        /*
                                        lower the poison level, never below 0
                                        */
                                        mon->dirty=1;
                                        mon->poison-=amount;
                                        if (mon->poison < 0) {
                                             mon->poison=0;
                                        }
                                        if (!told) {
                                             display_spell_success(
                                                  casternum,-1,spl,plr,
                                                  tgtname,amount);
                                        }
                                        told=1;
                                        /*
                                        cured: the monster may become a friend
                                        of the caster
                                        */
                                        if (kmon != NULL
                                         && kmon->montype != MTYPE_ANGEL
                                         && genrdn(1,100) > kmon->followpct) {
                                             mon->dirty=1;
                                             strcpy(mon->following,
                                                    plr->firstname);
                                             mon->friendly=1;
                                        }
                                   }
                                   else {
                                        /*
                                        a lasting spell is put into the
                                        monster's spell slots
                                        */
                                        if (!told) {
                                             add_cast_spell_to_monster(
                                                  (unsigned)monnum,
                                                  spl->number,spl->duration,
                                                  amount,spl,casternum,plr);
                                        }
                                        told=1;
                                   }
                                   break;
                              /*
                              other target kinds were refused at the top of the
                              function
                              */
                              default:
                                   break;
                              }
                              break;
                         case ABL_ENDCAST:
                              /*
                              "Cast on ending": an instant spell casts the
                              spell of this number afterwards (below).
                              */
                              if (spl->duration == 0) {
                                   endspell=amount;
                              }
                              break;
                         case ABL_ENDCASTCHANCE:
                              /* "Cast on ending chance", in percent */
                              endchance=amount;
                              break;
                         }
                    }
               }
               else {
                    /*
                    The spell failed: the energy is spent, and half the
                    mana (kai).  The caster and the room are told.
                    */
                    plr->energy-=(spl->energy > 0 ? spl->energy : 0);
                    plr->mana-=(spl->mana/2 > 0 ? spl->mana/2 : 0);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("You attempt to cast %s, but fail.\r",spl->name);
                    prf_prompt(casternum);
                    tell_user(casternum);
                    prf(ANSI_CLRLINE ANSI_CYAN);
                    prf("%s attempted to cast %s, but failed.\r",
                        plr->firstname,spl->name);
                    tell_room(plr->map,plr->room,casternum,-1,TRN_MEDIUM,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
          }
          else {
               if (!inautocmb) {
                    /* tell the caster what he is missing */
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    if (plr->energy < spl->energy) {
                         prf("You have already %s this round!\r",
                             cls->magery == MAGERY_KAI ? "invoked a power"
                                                       : "cast a spell");
                         tell_user(casternum);
                    }
                    else if (plr->mana < spl->mana) {
                         cls=get_class_data(plr->class);
                         if (cls == NULL) {
                              return(0);
                         }
                         prf("You do not have enough %s.\r",
                             cls->magery == MAGERY_KAI
                             ? "kai to invoke that power"
                             : "mana to cast that spell");
                    }
                    tell_user(casternum);
               }
               else {
                    /*
                    Autocombat: the energy of the attempt is spent when
                    there is enough of it, and the cast ends.
                    */
                    if (plr->energy >= spl->energy) {
                         plr->energy-=(spl->energy > 0 ? spl->energy : 0);
                    }
                    done=1;
               }
               /* out of energy or mana at the first attempt: a failure */
               if (tries == 1) {
                    result=0;
               }
          }

          /*
          "Cast on ending": with the chance given (100% when none is), the
          spell of that number is cast on the monster as well, and this
          cast ends.
          */
          if (!killed && endspell != 0 && genrdn(0,100) < endchance) {
               endspl=alloc_get_spell_data(endspell);
               cast_monster_target(endspl,casternum,monnum,manual);
               free_spell_data(&endspl);
               endspell=0;
               endchance=100;
               done=1;
          }
     }

     /*
     Autocombat goes on against the monster while it lives; a caster
     without the mana for another cast has no energy left this round.
     */
     if (!killed && inautocmb) {
          if (plr->mana < spl->mana) {
               plr->energy=0;
          }
          engage_autocombat(casternum,NOUSER,monnum,1,spl->number);
     }
     return(result);
}

/*
Casts a spell on an item: the CAST command with an item as the target
(cmd_cast, 23:0B38, with manual 0) and items that cast such a spell when
used (use_item_target, 14:0F01, with manual 1).

The order of events:
  1. the spell must be one that may be aimed at an item ("Item" or "Any"
     target), and the caster must be able to act (not confused, alive,
     not too afraid to fight);
  2. the caster's class decides whether the spell is a power (Kai) or a
     spell, which only changes the wording of the messages; a Kai class,
     and any cast from an item, never fails the success roll; a cast from
     an item still requires a class of the spell's magery at its magery
     level, and stops silently otherwise;
  3. the caster needs enough energy left this round, enough mana (kai)
     and a high enough level; if not, he is told which one is missing;
  4. the success roll: genrdn(0,100), a number from 0 to 99, against the
     caster's spellcasting plus the spell's difficulty (at most MAXCHANCE,
     so a spell can fail), unless the difficulty is DIFF_NOFAIL (200) or
     more, which never fails.  General spells also need the caster not to
     have cast already this round;
  5. a material component, if the spell names one, is used up;
  6. on success the energy and mana are spent, the strength is rolled
     between the spell's minimum and maximum (both raised with the
     caster's level), and each of the spell's abilities is applied to
     the item.  Only "Detect Magic", "Lore" and "Clear Item" do anything
     here; the abilities that make no sense on an item report a "silly
     spell"; on failure half the mana is spent and the room is told.

Returns 1 when the cast was attempted (whatever the outcome) or refused
for lack of energy, mana or level, and 0 when it was refused for any
other reason (the caller then treats the command as not done).

Quirks (sic): the item record is fetched with get_item_data() and used
without a NULL check by the "Detect Magic" and "Lore" abilities; and
"Clear Item" removes the item whose number is the spell's value from
the caster's room, not the item the spell was aimed at.
*/
char EXPORT
cast_item_target(                  /* cast a spell on an item              */
struct spell *spl,                 /*   spell being cast                   */
int casternum,                     /*   user number of the caster          */
unsigned long itemnum,             /*   item number of the target          */
char manual)                       /*   1 = cast from an item when used    */
{
     struct player *plr;           /* the caster                           */
     struct item *itm;             /* the item the spell is aimed at       */
     struct class *cls;            /* the caster's class                   */
     int maxadd;                   /* rise of the maximum with level       */
     int minadd;                   /* rise of the minimum with level       */
     char success;                 /* 1 = the casting roll worked          */
     int minval;                   /* minimum strength after level bonus   */
     int maxval;                   /* maximum strength after level bonus   */
     int level;                    /* caster's level, held to the cap      */
     int i;                        /* ability slot of the spell            */

     /* the caster's record; no success decided yet */
     plr=get_player(casternum);
     success=0;
     if (spl == NULL || plr == NULL) {
          return(0);
     }

     /* only "Item" and "Any" spells may be aimed at an item */
     if (spl->target != TGT_ITEM && spl->target != TGT_ANY) {
          prf(ANSI_LTREDBLK);
          prf("You may not cast that spell on an item!\r");
          tell_user(casternum);
          return(0);
     }

     /* a confused caster does something else (check_confusion() says) */
     if (check_confusion(casternum,plr)) {
          return(0);
     }

     /*
     A dead caster, or one too afraid to fight (the "Flee" ability), cannot
     cast.  If this cast came from autocombat, autocombat is ended.
     */
     if (plr->hp <= 0 || (plr->status2&ST2_AFRAID)) {
          if (inautocmb) {
               display_autocombat_broken(casternum,0);
#ifndef GCWINNT
               return(0);
#endif
          }
          return(0);
     }

     /* a new cast: the "already told" message flags start clear */
     clear_spell_told_flags();

     /* the caster's class: a Kai class's powers never fail the roll */
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return(0);
     }
     if (cls->magery == MAGERY_KAI) {
          success=1;
     }

     /*
     A spell cast from an item never fails the roll, but if the spell
     belongs to a magery the caster's class must be of the same magery and
     at least the spell's magery level; otherwise nothing happens.
     */
     if (manual) {
          if (spl->magery != MAGERY_NONE) {
               if (cls->magery != spl->magery
                || cls->magelvl < spl->magelvl) {
                    return(0);
               }
          }
          success=1;
     }

     /* the caster must have the energy, the mana (kai) and the level */
     if (plr->energy >= spl->energy && plr->mana >= spl->mana
      && plr->level >= spl->level) {
          int amount;                   /* the roll, then a slot's amount  */
          int power;                    /* strength rolled for the cast    */

          /*
          The success roll, 0 to 99.  The caster succeeds when it is below
          his spellcasting plus the spell's difficulty, capped at MAXCHANCE
          so that even the best caster fails now and then.  A difficulty of
          DIFF_NOFAIL or more never fails.
          */
          amount=genrdn(0,100);
          switch (spl->type) {
          case SPT_GENERAL:
          default:
               /*
               General spells take the caster's one cast of this round
               (PS_CANCAST is set again at the start of every round).
               */
               if (plr->settings&PS_CANCAST) {
                    plr->settings&=~PS_CANCAST;
                    if (spl->diff >= DIFF_NOFAIL
                     || CAST_CHANCE(plr,spl) > amount) {
                         success=1;
                    }
               }
               else {
                    prf("You have already %s this round!\r",
                        cls->magery == MAGERY_KAI ? "invoked a power"
                                                  : "cast a spell");
                    tell_user(casternum);
                    return(0);
               }
               break;
          case SPT_AUTOCOMBAT:
          case SPT_POISON:
          case SPT_CHANGEME:
               /* combat spells do not use up the cast of the round */
               if (spl->diff >= DIFF_NOFAIL
                || CAST_CHANCE(plr,spl) > amount) {
                    success=1;
               }
               break;
          }

          /*
          A spell that needs a material component ("Spell Component",
          the slot's value is the item number) uses one up now; without it
          the cast does not happen (use_spell_component() has said why).
          */
          for (i=0 ; i < NRECABILS ; i++) {
               switch (spl->abilities[i]) {
               case ABL_COMPONENT:
                    if (!use_spell_component(plr,casternum,spl,
                                             spl->abilvals[i])) {
                         return(0);
                    }
                    break;
               default:
                    break;
               }
          }

          if (success) {
               /*
               Spend the energy and the mana (kai) of the spell.  A negative
               mana cost is not given back as mana.
               */
               plr->energy-=spl->energy;
               plr->mana-=(spl->mana > 0 ? spl->mana : 0);

               /*
               The caster's level for the spell's level bonuses, no higher
               than the spell's level cap when it has one.
               */
#ifdef GCWINNT
               if (spl->levelcap > 0 && plr->level > spl->levelcap) {
                    level=spl->levelcap;
               }
               else {
                    level=plr->level;
               }
#else
               level=(spl->levelcap > 0 && plr->level > spl->levelcap)
                    ? spl->levelcap : plr->level;
#endif

               /*
               Level bonuses: the maximum rises by maxinc for every maxlvls
               levels, the minimum by mininc for every minlvls levels.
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

               /* the target item (not checked for NULL, see above) */
               itm=get_item_data(itemnum);

               /*
               Roll the strength between the raised minimum and maximum (a
               minimum above the maximum is taken as the maximum).
               */
               minval=spl->minval+minadd;
               maxval=spl->maxval+maxadd;
               if (minval > maxval) {
                    minval=maxval;
               }
               amount=genrdn(0,maxval-minval+1);
               amount+=minval;
               power=amount;

               /* SYSOP DEBUG on: show the ranges and the roll */
               if (uflags[casternum].debug == DBG_ON) {
                    prf("Min/Max %d/%d -- Spell Min/Max %d/%d  (%d)\r",
                        minval,maxval,spl->minval,spl->maxval,amount);
                    tell_user(casternum);
               }

               /* apply each of the spell's abilities to the item */
               for (i=0 ; i < NRECABILS ; i++) {
                    /* a slot with its own value uses it, not the roll */
#ifdef GCWINNT
                    if (spl->abilvals[i] == 0) {
                         amount=power;
                    }
                    else {
                         amount=spl->abilvals[i];
                    }
#else
                    amount=(spl->abilvals[i] == 0) ? power
                                                   : spl->abilvals[i];
#endif

                    /*
                    SYSOP DEBUG on: show the ability's name and amount.
                    (sic) The test lets ability numbers up to 190 through,
                    but abilnames[] has 189 entries (0 to 188).
                    */
#ifdef GCWINNT
                    if (uflags[casternum].debug == DBG_ON
                     && spl->abilities[i] <= 190
                     && spl->abilities[i] != ABL_NONE) {
#else
                    if (uflags[casternum].debug == DBG_ON
                     && (unsigned)spl->abilities[i] <= 190
                     && spl->abilities[i] != ABL_NONE) {
#endif
                         prf(ANSI_CLRLINE);
                         prf("%s (%d)\r",abilnames[spl->abilities[i]],
                             amount);
                         tell_user(casternum);
                    }

                    switch (spl->abilities[i]) {
                    default:
                    case ABL_NONE:
                    case ABL_REMOVESPELL:
                    case ABL_TERMSPELL:
                         /* nothing to do on an item */
                         break;
                    case ABL_DAMAGENOARMOUR:
                    case ABL_DEFENCE:
                    case ABL_COLDDEFENCE:
                    case ABL_DAMAGERESIST:
                    case ABL_STEALHP:
                    case ABL_SHADOWSTEALTH:
                    case ABL_SHIELD:
                    case ABL_DAMAGEARMOUR:
                    case ABL_SHADOWFORM:
                         /*
                         These make no sense on an item: report a "silly
                         spell" (SK_ITEM: the target was an item).
                         */
                         silly_spell(casternum,spl,SK_ITEM);
                         break;
                    case ABL_CLEARITEM:
                         /*
                         "Clear Item": remove the item whose number is the
                         slot's value from the caster's room.
                         */
                         erase_item_from_room(plr->room,plr->map,amount);
                         break;
                    case ABL_DAMAGE:
                    case ABL_HOTDEFENCE:
                    case ABL_ENSLAVE:
                    case ABL_ENERGY:
                    case ABL_SUMMON:
                    case ABL_USERLIGHT:
                    case ABL_ROOMLIGHT:
                    case ABL_HUNGER:
                    case ABL_THIRST:
                    case ABL_HEAL:
                    case ABL_POISON:
                    case ABL_CUREPOISON:
                    case ABL_POISONIMMUNE:
                    case ABL_AVBLESS:
                    case ABL_KILLDEAD:
                    case ABL_DEFVSEVIL:
                    case ABL_BLINDINGLIGHT:
                    case ABL_AVCURSE:
                    case ABL_AVTHIRD:
                    case ABL_HEALMANA:
                         /*
                         Effects meant for creatures do nothing on an item.
                         The original tests the target kind and the
                         duration here but both branches are empty: they
                         compile to jumps only (13:B7BD-B7E2).  Whatever
                         they once held was removed *(inferred)*.
                         */
                         switch (spl->target) {
                         case TGT_ANY:
                         case TGT_ITEM:
                              if (spl->duration == 0) {
                              }
                              else {
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    case ABL_DETECTMAGIC:
                         /*
                         "Detect Magic": the item's "Magical" ability value
                         says how strongly it glows: 1 faintly, 2-3 softly,
                         4-5 brightly, 6 and up blindingly; anything else
                         (0 or less) means no magic.
                         */
                         switch (spl->target) {
                         case TGT_ANY:
                         case TGT_ITEM:
                              if (spl->duration == 0) {
                                   /*
                                   The "Magical" value is looked up again
                                   for every test, as the original does.
                                   */
                                   if (get_item_ability_value(ABL_MAGICAL,
                                       0L,itm) == 1) {
                                        prf(ANSI_CLRLINE ANSI_BOLD
                                            ANSI_FGGREY);
                                        prf("%s glows faintly, indicating"
                                            " a small amount of magic"
                                            " within.\r",itm->name);
                                        tell_user(casternum);
                                   }
                                   else if (get_item_ability_value(
                                            ABL_MAGICAL,0L,itm) > 1
                                         && get_item_ability_value(
                                            ABL_MAGICAL,0L,itm) <= 3) {
                                        prf(ANSI_CLRLINE ANSI_BOLD
                                            ANSI_FGGREY);
                                        prf("%s glows softly, indicating"
                                            " a good amount of magic"
                                            " within.\r",itm->name);
                                        tell_user(casternum);
                                   }
                                   else if (get_item_ability_value(
                                            ABL_MAGICAL,0L,itm) > 3
                                         && get_item_ability_value(
                                            ABL_MAGICAL,0L,itm) <= 5) {
                                        prf(ANSI_CLRLINE ANSI_BOLD
                                            ANSI_FGGREY);
                                        prf("%s glows brightly, indicating"
                                            " a large amount of magic"
                                            " within.\r",itm->name);
                                        tell_user(casternum);
                                   }
                                   else if (get_item_ability_value(
                                            ABL_MAGICAL,0L,itm) > 5) {
                                        prf(ANSI_CLRLINE ANSI_BOLD
                                            ANSI_FGGREY);
                                        prf("You are almost blinded by the"
                                            " aura from %s, indicating"
                                            " immense magical"
                                            " properties!\r",itm->name);
                                        tell_user(casternum);
                                   }
                                   else {
                                        /* 0 (or a negative value) */
                                        prf(ANSI_CLRLINE ANSI_GREY);
                                        prf("You detect no magic in that"
                                            " item!\r");
                                        tell_user(casternum);
                                   }

                                   /* the room sees the cast */
                                   prf(ANSI_CLRLINE);
                                   prf("%s casts %s on %s.\r",
                                       plr->firstname,spl->name,itm->name);
                                   tell_room(plr->map,plr->room,casternum,
                                             -1,TRN_MEDIUM,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                              else {
                                   /* a lasting detect makes no sense */
                                   silly_spell(casternum,spl,SK_ITEM);
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    case ABL_LORE:
                         /*
                         "Lore": the caster recalls the item's hidden
                         description (up to three lines) when the strength
                         reaches the item's lore level.
                         */
                         switch (spl->target) {
                         case TGT_ANY:
                         case TGT_ITEM:
                              if (spl->duration == 0) {
                                   prf(ANSI_CLRLINE ANSI_GREY);

                                   /*
                                   A strong enough spell on an item that
                                   has a hidden description shows its
                                   lines; otherwise the caster recalls
                                   nothing (the original writes that
                                   message twice; the compiler merged the
                                   two copies, 13:B9DE).
                                   */
                                   if (itm->level <= amount) {
                                        if (itm->hiddesc[0][0] != '\0') {
                                             prf("%s\r",itm->hiddesc[0]);
                                             if (itm->hiddesc[1][0]
                                                 != '\0') {
                                                  prf("%s\r",
                                                      itm->hiddesc[1]);
                                             }
                                             if (itm->hiddesc[2][0]
                                                 != '\0') {
                                                  prf("%s\r",
                                                      itm->hiddesc[2]);
                                             }
                                        }
                                        else {
                                             prf("Despite your best"
                                                 " efforts, you do not"
                                                 " recall anything"
                                                 " special.\r");
                                        }
                                   }
                                   else {
                                        prf("Despite your best efforts,"
                                            " you do not recall anything"
                                            " special.\r");
                                   }
                                   tell_user(casternum);

                                   /* the room sees the cast */
                                   prf(ANSI_CLRLINE);
                                   prf("%s casts %s on %s.\r",
                                       plr->firstname,spl->name,itm->name);
                                   tell_room(plr->map,plr->room,casternum,
                                             -1,TRN_MEDIUM,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                              else {
                                   /* a lasting lore makes no sense */
                                   silly_spell(casternum,spl,SK_ITEM);
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    }
               }
          }
          else {
               /*
               The spell failed: the energy is spent, and half the mana
               (kai).  The caster and the room are told.
               */
               plr->energy-=(spl->energy > 0 ? spl->energy : 0);
               plr->mana-=(spl->mana/2 > 0 ? spl->mana/2 : 0);

               /* the caster's line, then the room's */
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("You attempt to cast %s, but fail.\r",spl->name);
               prf_prompt(casternum);
               tell_user(casternum);
               prf(ANSI_CLRLINE ANSI_CYAN);
               prf("%s attempted to cast %s, but failed.\r",plr->firstname,
                   spl->name);
               tell_room(plr->map,plr->room,casternum,-1,TRN_MEDIUM,
                         TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
          }
     }
     else {
          /*
          Tell the caster what he is missing.  (sic) The energy message is
          sent with tell_user() twice, the second time with nothing left
          to send *(inferred)*.
          */
          prf(ANSI_CLRLINE ANSI_LTREDBLK);
          if (plr->energy < spl->energy) {
               /* energy is per round: he has used it up */
               prf("You have already %s this round!\r",
                   cls->magery == MAGERY_KAI ? "invoked a power"
                                             : "cast a spell");
               tell_user(casternum);
          }
          else if (plr->mana < spl->mana) {
               /* the class is fetched again for the kai/mana wording */
               cls=get_class_data(plr->class);
               if (cls == NULL) {
                    return(0);
               }
               prf("You do not have enough %s.\r",
                   cls->magery == MAGERY_KAI ? "kai to invoke that power"
                                             : "mana to cast that spell");
          }
          else if (plr->level < spl->level) {
               prf("This spell is too powerful for you to control.\r");
          }
          tell_user(casternum);
     }
     return(1);
}

/*
Applies the per-round effects of one spell in effect on a player.  The
background cycle (medium_update_character, 6:25EA) calls it for each of
the player's active spells, with the strength the spell was cast with.

Each of the spell's ability slots is looked at; a slot with its own value
uses it, the others use the cast strength.  The abilities that act every
round are:
  Flee            when genrdn(0,100) comes up below the strength (about
                  that many chances in 100), the player runs out of the
                  room in a random direction;
  Damage / Steal  the player loses that many hit points, and is knocked
  Hit Points      out if this takes him from alive to 0 or below;
  Energy          the player's energy for this round rises (no higher
                  than his maximum);
  Hunger, Thirst  food and drink levels change;
  Heal            hit points rise, no higher than the maximum;
  Heal Mana       mana rises (or falls, never below 0), no higher than
                  the maximum;
  Cure Poison     the poison level falls, never below 0.
All other abilities do nothing per round.

Quirk: a player who drops to 0 hit points is knocked out with
knock_out_user(-1,plr), i.e. with no user number of an attacker.
*/
void EXPORT
#ifdef GCWINNT
perform_routine_spell_player_upkeep(  /* per-round effects of a player spell  */
int usernum,                       /*   user the spell is on               */
struct player *plr,                /*   his player record                  */
struct spell *spl,                 /*   the spell in effect                */
int power)                         /*   strength it was cast with          */
#else
perform_routine_spell_player_upk(  /* per-round effects of a player spell  */
int usernum,                       /*   user the spell is on               */
struct player *plr,                /*   his player record                  */
struct spell *spl,                 /*   the spell in effect                */
int power)                         /*   strength it was cast with          */
#endif
{
     int i;
     int dir;
     int val;

     if (plr == NULL || spl == NULL) {
          return;
     }
     for (i=0 ; i < NRECABILS ; i++) {
          /* a slot with its own value uses it instead of the strength */
          if (spl->abilvals[i] == 0) {
               val=power;
          }
          else {
               val=spl->abilvals[i];
          }
          /*
          What the ability does each round.  The abilities whose case only
          breaks have no per-round effect (the "No ability" slot and any
          number not listed included).
          */
          switch (spl->abilities[i]) {
          default:
          case ABL_NONE:                                   /* "No ability" */
               break;
          case ABL_FLEE:
               /*
               "Flee": about a strength-in-100 chance that the player
               panics and runs out through a random usable exit.
               */
               if (genrdn(0,100) < val) {
                    dir=pick_valid_random_direction(plr->map,plr->room);
                    if (dir != -1) {
                         move_user(usernum,dir,HOW_SPELL);
                    }
               }
               break;
          case ABL_DAMAGENOARMOUR:
               /* damage over time; knocked out when it takes him to 0 */
               plr->hp-=val;
               prf_prompt(usernum);
               tell_user(usernum);
               if (plr->hp <= 0 && plr->hp+val > 0) {
                    knock_out_user(-1,plr);
                    break;
               }
               break;
          case ABL_DEFENCE:                       /* "Alter Defence Value" */
               break;
          case ABL_COLDDEFENCE:    /* "Alter Cold Attack Damage (Defence)" */
               break;
          case ABL_DAMAGE:                   /* "Alter Damage (Attacking)" */
               break;
          case ABL_HOTDEFENCE:      /* "Alter Hot Attack Damage (Defence)" */
               break;
          case ABL_ENSLAVE:                          /* "Enslave Creature" */
               break;
          case ABL_DAMAGERESIST:        /* "Alter Damage Resistance Value" */
               break;
          case ABL_STEALHP:
               /* the same as above for "Steal Hit Points" */
               plr->hp-=val;
               prf_prompt(usernum);
               tell_user(usernum);
               if (plr->hp <= 0 && plr->hp+val > 0) {
                    knock_out_user(-1,plr);
                    break;
               }
               break;
          case ABL_SHADOWSTEALTH:                      /* "Shadow Stealth" */
          case ABL_SHADOWFORM:                             /* "Shadowform" */
               break;
          case ABL_SHIELD:                          /* "Protective Shield" */
               break;
          case ABL_ENERGY:
               /* more (or less) energy this round, up to his maximum */
               plr->energy+=val;
               if (plr->energy > plr->maxenergy) {
                    plr->energy=plr->maxenergy;
                    break;
               }
               break;
          case ABL_SUMMON:                            /* "Summon Creature" */
               break;
          case ABL_BLINDINGLIGHT:                      /* "Blinding Light" */
               break;
          case ABL_USERLIGHT:                        /* "Alter User Light" */
               break;
          case ABL_ROOMLIGHT:                        /* "Alter Room Light" */
               break;
          case ABL_HUNGER:
               /* food level changes by the strength */
               plr->hunger+=val;
               break;
          case ABL_THIRST:
               /* drink level changes by the strength */
               plr->thirst+=val;
               break;
          case ABL_DAMAGEARMOUR:             /* "Inflict Damage on Armour" */
               break;
          case ABL_HEAL:
               /* healing over time, up to his maximum hit points */
               plr->hp+=val;
               if (plr->hp > plr->maxhp) {
                    plr->hp=plr->maxhp;
               }
               prf_prompt(usernum);
               tell_user(usernum);
               break;
          case ABL_HEALMANA:
               /* mana over time, kept between 0 and his maximum */
               plr->mana+=val;
               if (plr->mana < 0) {
                    plr->mana=0;
               }
               if (plr->mana > plr->maxmana) {
                    plr->mana=plr->maxmana;
               }
               prf_prompt(usernum);
               tell_user(usernum);
               break;
          case ABL_POISON:                                     /* "Poison" */
               break;
          case ABL_CUREPOISON:
               /*
               The poison level falls by the strength (a negative strength
               is ignored), and never below 0.
               */
               if (plr->poison-val < plr->poison) {
                    plr->poison-=val;
               }
               if (plr->poison < 0) {
                    plr->poison=0;
                    break;
               }
               break;
          case ABL_POISONIMMUNE:                      /* "Poison Immunity" */
               break;
          case ABL_AVBLESS:                          /* "Alter AV (Bless)" */
          case ABL_AVCURSE:                          /* "Alter AV (Curse)" */
          case ABL_AVTHIRD:                    /* "3rd Alter Attack Value" */
               break;
          case ABL_KILLDEAD:                                /* "Kill Dead" */
               break;
          case ABL_DEFVSEVIL:              /* "Alter defence against Evil" */
               break;
          case ABL_DETECTMAGIC:                          /* "Detect Magic" */
               break;
          }
     }
}

/*
Ends one spell in effect on a player: undoes what the spell changed while
it lasted, shows its ending message and, for a chained spell, may cast
the next spell.  Called when a spell's rounds run out (the background
cycle, 6:2648), when a player dies or is reloaded (load_player,
check_kill_user, commit_suicide), when a monster's or a room's spell
removes it (monster_cast, apply_room_spell_effect), when an item is
bought (buy_item) and by the "Remove spell", "Terminate Spell", Freedom
and Dispel Magic abilities of the engines in this file.

Steps:
  1. the spell's "Descriptive Message" ability names a WCCMSG record; its
     first text is shown to the player, used as the format with the
     spell's name for a %s;
  2. each ability slot is undone with the slot's value, or the cast
     strength for a slot without one:
       Give Spell (temporarily)   the spell is taken out of his
                       spellbook again;
       Poison          the poison level falls again (never below 0);
       Alter HP        maximum and current hit points fall again;
       Alter Intellect .. Alter Charm   the stat falls again;
       Cast on ending  names the spell to cast when this one ends;
       Cast on ending chance   the chance of that, against
                       genrdn(0,100) (100 if not given);
  3. if chain is set and there is a "Cast on ending" spell, the chance is
     rolled and that spell is cast with the player as the caster by
     cast_no_target() (MODE_CHAIN: neither the CAST command nor an item);
  4. the player's derived stats are worked out again.
*/
void EXPORT
#ifdef GCWINNT
perform_spell_termination_player_upkeep(  /* end a spell in effect on a player    */
int usernum,                       /*   user the spell is on               */
struct player *plr,                /*   his player record                  */
struct spell *spl,                 /*   the spell that ends                */
int power,                         /*   strength it was cast with          */
char chain)                        /*   1 = may cast its chain spell    */
#else
perform_spell_termination_player(  /* end a spell in effect on a player    */
int usernum,                       /*   user the spell is on               */
struct player *plr,                /*   his player record                  */
struct spell *spl,                 /*   the spell that ends                */
int power,                         /*   strength it was cast with          */
char chain)                        /*   1 = may cast its chain spell    */
#endif
{
     long msgnum;
     struct mudmsg *msg=NULL;
#ifdef GCWINNT
     USHORT endspell=0;
#else
     int endspell=0;
#endif
     int chance=100;
     struct spell *endspl;
     int i;
     int val;
#ifndef GCWINNT

#endif
     if (plr == NULL || spl == NULL) {
          return;
     }
#ifndef GCWINNT

#endif
     /*
     The spell's ending message, if it has one.  The colour code is put
     in the output buffer either way.  The message text is the sysop's
     WCCMSG data and is used as the prf() format: a stray % sequence in
     it would print garbage (sysop data only, no player input).
     */
     prf(ANSI_CLRLINE ANSI_BROWN);
     msgnum=get_spell_ability_value(ABL_DESCMSG,0,spl);
     if (msgnum != 0L) {
          msg=get_message_data(msgnum);
     }
     if (msg != NULL && msg->msgs[0][0] != '\0') {
          prf(msg->msgs[0],spl->name);
          prf("\r");
          prf_prompt(usernum);
          tell_user(usernum);
     }
#ifndef GCWINNT

#endif
     /* undo each of the spell's abilities */
     for (i=0 ; i < NRECABILS ; i++) {
          /* a slot with its own value uses it instead of the strength */
          if (spl->abilvals[i] == 0) {
               val=power;
          }
          else {
               val=spl->abilvals[i];
          }
          /*
          Undo the ability.  The abilities whose case only breaks need
          nothing undone here; the stats are worked out again at the end
          (calculate_secondary_stats()).
          */
          switch (spl->abilities[i]) {
          default:
          case ABL_NONE:                                   /* "No ability" */
               break;
          case ABL_GIVESPELL:
               /* the spell this one gave him leaves his spellbook */
               purge_spell_from_spellbook(plr,val);
               break;
          case ABL_DAMAGENOARMOUR:     /* "Inflict Damage Ignoring Armour" */
               break;
          case ABL_DEFENCE:                       /* "Alter Defence Value" */
               break;
          case ABL_COLDDEFENCE:    /* "Alter Cold Attack Damage (Defence)" */
               break;
          case ABL_DAMAGE:                   /* "Alter Damage (Attacking)" */
               break;
          case ABL_HOTDEFENCE:      /* "Alter Hot Attack Damage (Defence)" */
               break;
          case ABL_ENSLAVE:                          /* "Enslave Creature" */
               break;
          case ABL_DAMAGERESIST:        /* "Alter Damage Resistance Value" */
               break;
          case ABL_STEALHP:                          /* "Steal Hit Points" */
               break;
          case ABL_SHADOWSTEALTH:                      /* "Shadow Stealth" */
          case ABL_SHADOWFORM:                             /* "Shadowform" */
               break;
          case ABL_SHIELD:                          /* "Protective Shield" */
               break;
          case ABL_ENERGY:                         /* "Alter Energy Level" */
               break;
          case ABL_SUMMON:                            /* "Summon Creature" */
               break;
          case ABL_BLINDINGLIGHT:                      /* "Blinding Light" */
               break;
          case ABL_USERLIGHT:                        /* "Alter User Light" */
               break;
          case ABL_ROOMLIGHT:                        /* "Alter Room Light" */
               break;
          case ABL_HUNGER:                               /* "Alter Hunger" */
               break;
          case ABL_THIRST:                               /* "Alter Thirst" */
               break;
          case ABL_DAMAGEARMOUR:             /* "Inflict Damage on Armour" */
               break;
          case ABL_HEAL:                                         /* "Heal" */
          case ABL_HEALMANA:                                /* "Heal Mana" */
               break;
          case ABL_POISON:
               /* the poison the spell added wears off (never below 0) */
               plr->poison-=val;
               if (plr->poison < 0) {
                    plr->poison=0;
                    break;
               }
               break;
          case ABL_CUREPOISON:                            /* "Cure Poison" */
               break;
          case ABL_POISONIMMUNE:                      /* "Poison Immunity" */
               break;
          case ABL_AVBLESS:                          /* "Alter AV (Bless)" */
          case ABL_AVCURSE:                          /* "Alter AV (Curse)" */
          case ABL_AVTHIRD:                    /* "3rd Alter Attack Value" */
               break;
          case ABL_KILLDEAD:                                /* "Kill Dead" */
               break;
          case ABL_DEFVSEVIL:              /* "Alter defence against Evil" */
               break;
          case ABL_DETECTMAGIC:                          /* "Detect Magic" */
               break;
          case ABL_ALTERHP:
               /* the extra hit points go again */
               plr->maxhp=plr->maxhp-val;
               plr->hp=plr->hp-val;
               break;
          case ABL_INTELLECT:
               /* the stat boosts go again */
               plr->intel=plr->intel-val;
               break;
          case ABL_WISDOM:
               plr->wil=plr->wil-val;
               break;
          case ABL_STRENGTH:
               plr->str=plr->str-val;
               break;
          case ABL_HEALTH:
               plr->hea=plr->hea-val;
               break;
          case ABL_AGILITY:
               plr->agi=plr->agi-val;
               break;
          case ABL_CHARM:
               plr->cha=plr->cha-val;
               break;
          case ABL_STEALTH:                                   /* "Stealth" */
               break;
          case ABL_ENDCAST:
               /* the spell to cast when this one ends */
               endspell=val;
               break;
          case ABL_ENDCASTCHANCE:
               /* the chance of casting it, against genrdn(0,100) */
               chance=val;
               break;
          }
     }
#ifndef GCWINNT

#endif
     /* a chained spell: maybe cast its "Cast on ending" spell */
     if (chain && endspell != 0 && genrdn(0,100) < chance) {
          endspl=alloc_get_spell_data(endspell);
          if (endspl != NULL) {
               cast_no_target(endspl,usernum,MODE_CHAIN);
               free_spell_data(&endspl);
          }
     }
#ifndef GCWINNT

#endif
     /* his stats without the spell */
     calculate_secondary_stats(usernum,CALC_KEEPCUR);
}

#ifdef GCWINNT
/*
Applies the per-round effects of one spell in effect on an active
monster.  The background cycle (medium_update_monster, 6:13CF) calls it
for each spell in the monster's spell slots, with the strength the spell
was cast with.  It is the monster version of
perform_routine_spell_player_upkeep():
  Flee          about a strength-in-100 chance that the monster runs
                out of the room in a random direction;
  Damage        the monster loses that many hit points;
  Energy        its energy for this round rises (no higher than its
                maximum);
  Heal          its hit points rise (this function does not cap them
                at the monster's maximum);
  Cure Poison   its poison falls, never below 0.
Every change marks the monster's cache slot as modified, so that it is
saved.
*/
#else
/*
Applies the per-round effects of one spell in effect on an active
monster.  The background cycle (medium_update_monster, 6:13CF) calls it
for each spell in the monster's spell slots, with the strength the spell
was cast with.  It is the monster version of
perform_routine_spell_player_upk():
  Flee          about a strength-in-100 chance that the monster runs
                out of the room in a random direction;
  Damage        the monster loses that many hit points;
  Energy        its energy for this round rises (no higher than its
                maximum);
  Heal          its hit points rise (this function does not cap them
                at the monster's maximum);
  Cure Poison   its poison falls, never below 0.
Every change marks the monster's cache slot as modified, so that it is
saved.
*/
#endif
void EXPORT
#ifdef GCWINNT
perform_routine_spell_monster_upkeep(  /* per-round effects of a monster spell */
struct actmon *mon,                /*   active monster the spell is on     */
struct spell *spl,                 /*   the spell in effect                */
int power)                         /*   strength it was cast with          */
#else
perform_routine_spell_monster_up(  /* per-round effects of a monster spell */
struct actmon *mon,                /*   active monster the spell is on     */
struct spell *spl,                 /*   the spell in effect                */
int power)                         /*   strength it was cast with          */
#endif
{
     int i;
     int dir;
     int val;
#ifndef GCWINNT

#endif
     if (mon == NULL || spl == NULL) {
          return;
     }
     for (i=0 ; i < NRECABILS ; i++) {
          /* a slot with its own value uses it instead of the strength */
          if (spl->abilvals[i] == 0) {
               val=power;
          }
          else {
               val=spl->abilvals[i];
          }
          /*
          What the ability does to the monster each round.  The abilities
          whose case only breaks have no per-round effect on monsters.
          */
          switch (spl->abilities[i]) {
          default:
          case ABL_NONE:                                   /* "No ability" */
               break;
          case ABL_FLEE:
               /*
               "Flee": about a strength-in-100 chance that the monster
               runs out through a random usable exit (moved for no user:
               user -1, not following anyone).
               */
               if (genrdn(0,100) < val) {
                    dir=pick_valid_random_direction(mon->map,mon->room);
                    if (dir != -1) {
                         move_monster(mon->number,dir,-1,0);
                         break;
                    }
               }
               break;
          case ABL_DAMAGENOARMOUR:
               /* damage over time */
               mon->dirty=1;
               mon->hp-=val;
               break;
          case ABL_DEFENCE:                       /* "Alter Defence Value" */
               break;
          case ABL_COLDDEFENCE:    /* "Alter Cold Attack Damage (Defence)" */
               break;
          case ABL_DAMAGE:                   /* "Alter Damage (Attacking)" */
               break;
          case ABL_HOTDEFENCE:      /* "Alter Hot Attack Damage (Defence)" */
               break;
          case ABL_ENSLAVE:                          /* "Enslave Creature" */
               break;
          case ABL_DAMAGERESIST:        /* "Alter Damage Resistance Value" */
               break;
          case ABL_STEALHP:                          /* "Steal Hit Points" */
               break;
          case ABL_SHADOWSTEALTH:                      /* "Shadow Stealth" */
          case ABL_SHADOWFORM:                             /* "Shadowform" */
               break;
          case ABL_SHIELD:                          /* "Protective Shield" */
               break;
          case ABL_ENERGY:
               /*
               More (or less) energy this round, up to its maximum.  The
               cast makes the comparison unsigned (13:C41E jbe), as the
               player's energy fields are; the background code compares
               the same two fields signed (6:05C0 jge).
               */
               mon->energy+=val;
#ifdef GCWINNT
               if (mon->energy > mon->maxenergy) {
#else
               if ((unsigned)mon->energy > mon->maxenergy) {
#endif
                    mon->energy=mon->maxenergy;
                    break;
               }
               break;
          case ABL_SUMMON:                            /* "Summon Creature" */
               break;
          case ABL_BLINDINGLIGHT:                      /* "Blinding Light" */
               break;
          case ABL_USERLIGHT:                        /* "Alter User Light" */
               break;
          case ABL_ROOMLIGHT:                        /* "Alter Room Light" */
               break;
          case ABL_HUNGER:                               /* "Alter Hunger" */
               break;
          case ABL_THIRST:                               /* "Alter Thirst" */
               break;
          case ABL_DAMAGEARMOUR:             /* "Inflict Damage on Armour" */
               break;
          case ABL_HEAL:
               /* healing over time */
               mon->dirty=1;
               mon->hp+=val;
               break;
          case ABL_POISON:
          case ABL_HEALMANA:
               /* monsters have no mana */
               break;
          case ABL_CUREPOISON:
               /*
               The poison falls by the strength (a negative strength is
               ignored), and never below 0.
               */
               if (mon->poison-val < mon->poison) {
                    mon->dirty=1;
                    mon->poison-=val;
                    if (mon->poison < 0) {
                         mon->poison=0;
                         break;
                    }
               }
               break;
          case ABL_POISONIMMUNE:                      /* "Poison Immunity" */
               break;
          case ABL_AVBLESS:                          /* "Alter AV (Bless)" */
          case ABL_AVCURSE:                          /* "Alter AV (Curse)" */
          case ABL_AVTHIRD:                    /* "3rd Alter Attack Value" */
               break;
          case ABL_KILLDEAD:                                /* "Kill Dead" */
               break;
          case ABL_DEFVSEVIL:              /* "Alter defence against Evil" */
               break;
          case ABL_DETECTMAGIC:                          /* "Detect Magic" */
               break;
          }
     }
}

/*
Ends one spell in effect on an active monster and undoes what it changed.
Called when the spell's rounds run out (medium_update_monster 6:1415,
fast_update_monster 6:194B) and from combat (attack_user_monster 9:49FE,
do_charmed_monster_combat 15:1499).  Only two abilities need undoing:
  Enslave    the monster stops following its master: it forgets whom it
             followed, is no longer the master's friend and loses its
             charmed flag;
  Poison     the poison the spell added wears off (never below 0).
Every change marks the monster's cache slot as modified.

The name is 32 characters long, the compiler's limit for identifiers:
the author probably wrote perform_spell_termination_monster() and the
compiler kept only the first 32 characters, which the export shows
*(inferred)*.
*/
void EXPORT
#ifdef GCWINNT
perform_spell_termination_monster_upkeep(  /* end a spell in effect on a monster   */
struct actmon *mon,                /*   active monster the spell is on     */
struct spell *spl,                 /*   the spell that ends                */
int power)                         /*   strength it was cast with          */
#else
perform_spell_termination_monste(  /* end a spell in effect on a monster   */
struct actmon *mon,                /*   active monster the spell is on     */
struct spell *spl,                 /*   the spell that ends                */
int power)                         /*   strength it was cast with          */
#endif
{
     int i;
     int val;

     if (mon == NULL || spl == NULL) {
          return;
     }
     for (i=0 ; i < NRECABILS ; i++) {
          /* a slot with its own value uses it instead of the strength */
          if (spl->abilvals[i] == 0) {
               val=power;
          }
          else {
               val=spl->abilvals[i];
          }
          /*
          Undo the ability.  Only Enslave and Poison need undoing on a
          monster; the other cases only break.
          */
          switch (spl->abilities[i]) {
          default:
          case ABL_NONE:                                   /* "No ability" */
               break;
          case ABL_DAMAGENOARMOUR:     /* "Inflict Damage Ignoring Armour" */
               break;
          case ABL_DEFENCE:                       /* "Alter Defence Value" */
               break;
          case ABL_COLDDEFENCE:    /* "Alter Cold Attack Damage (Defence)" */
               break;
          case ABL_DAMAGE:                   /* "Alter Damage (Attacking)" */
               break;
          case ABL_HOTDEFENCE:      /* "Alter Hot Attack Damage (Defence)" */
               break;
          case ABL_ENSLAVE:
               /* the enslaved monster goes free */
               mon->dirty=1;
               mon->following[0]='\0';
               mon->friendly=0;
               mon->flags&=~AMF_CHARMED;
               break;
          case ABL_DAMAGERESIST:        /* "Alter Damage Resistance Value" */
               break;
          case ABL_STEALHP:                          /* "Steal Hit Points" */
               break;
          case ABL_SHADOWSTEALTH:                      /* "Shadow Stealth" */
          case ABL_SHADOWFORM:                             /* "Shadowform" */
               break;
          case ABL_SHIELD:                          /* "Protective Shield" */
               break;
          case ABL_ENERGY:                         /* "Alter Energy Level" */
               break;
          case ABL_SUMMON:                            /* "Summon Creature" */
               break;
          case ABL_BLINDINGLIGHT:                      /* "Blinding Light" */
               break;
          case ABL_USERLIGHT:                        /* "Alter User Light" */
               break;
          case ABL_ROOMLIGHT:                        /* "Alter Room Light" */
               break;
          case ABL_HUNGER:                               /* "Alter Hunger" */
               break;
          case ABL_THIRST:                               /* "Alter Thirst" */
               break;
          case ABL_DAMAGEARMOUR:             /* "Inflict Damage on Armour" */
               break;
          case ABL_HEAL:                                         /* "Heal" */
          case ABL_HEALMANA:                                /* "Heal Mana" */
               break;
          case ABL_POISON:
               /* the poison the spell added wears off (never below 0) */
               mon->dirty=1;
               mon->poison-=val;
               if (mon->poison < 0) {
                    mon->poison=0;
                    break;
               }
               break;
          case ABL_CUREPOISON:                            /* "Cure Poison" */
               break;
          case ABL_POISONIMMUNE:                      /* "Poison Immunity" */
               break;
          case ABL_AVBLESS:                          /* "Alter AV (Bless)" */
          case ABL_AVCURSE:                          /* "Alter AV (Curse)" */
          case ABL_AVTHIRD:                    /* "3rd Alter Attack Value" */
               break;
          case ABL_KILLDEAD:                                /* "Kill Dead" */
               break;
          case ABL_DEFVSEVIL:              /* "Alter defence against Evil" */
               break;
          case ABL_DETECTMAGIC:                          /* "Detect Magic" */
               break;
          }
     }
}

/*
Tells the CAST command which kinds of name a spell may be aimed at.  The
answer is a set of SRCH_ search flags that cmd_cast() (LJNCMDB) passes to
the target search find_action_target() (LJNFIND), which looks only for the
kinds of thing the flags allow.  By the spell's target kind:
  area spells (Divided Area, Divided Attack/Party Area, Full Area,
  Full Attack/Party Area)           0, no target name is wanted;
  Single, Self, Self or Single      players: SRCH_USERS, and for combat
                                    spells (Auto-Combat, Poison, "Change
                                    me") also SRCH_NOTSELF, so that a
                                    player cannot attack himself;
  Monster                           monsters, the charmed ones last;
  Item                              what he carries and what lies in the
                                    room;
  Monster or Single                 monsters (charmed ones last) and
                                    players;
  Any, or any other value           everything: monsters, players, items,
                                    spells in the spell book, and the
                                    unused high bits.
A missing spell gives the same set without the "charmed last" bit.
The high bits (SRCH_HIGHBITS) are set in the original's answers for
"Any" and for a missing spell; the search never tests them, so their
purpose is not known.
*/
unsigned EXPORT
get_spell_match_type(              /* what names a spell may be aimed at   */
struct spell *spl)                 /*   the spell                          */
{
     /* no spell record: a fixed answer */
     if (spl == NULL) {
          return(SRCH_HIGHBITS|SRCH_SPELLS|SRCH_FLOOR|SRCH_INVENTORY
               |SRCH_USERS|SRCH_MONSTERS);
     }
     switch (spl->target) {
     case TGT_DIVAREA:
     case TGT_DIVAREAINCL:
     case TGT_DIVATTACK:
     case TGT_DIVPARTY:
     case TGT_FULLAREA:
     case TGT_FULLATTACK:
     case TGT_FULLPARTY:
          /* area spells take no target name */
          return(0);
     case TGT_SINGLE:
     case TGT_SELF:
     case TGT_SELFORSINGLE:
          /* a player; a combat spell may not be aimed at oneself */
          switch (spl->type) {
          case SPT_AUTOCOMBAT:
          case SPT_POISON:
          case SPT_CHANGEME:
               return(SRCH_NOTSELF|SRCH_USERS);
          case SPT_GENERAL:
          default:
               return(SRCH_USERS);
          }
     case TGT_MONSTER:
          /* a monster */
          return(SRCH_CHARMLAST|SRCH_MONSTERS);
     case TGT_ANY:
#ifdef GCWINNT
          return(SRCH_HIGHBITS|SRCH_CHARMLAST|SRCH_SPELLS|SRCH_FLOOR
          |SRCH_INVENTORY|SRCH_USERS|SRCH_MONSTERS);
#else
          /* anything: falls through to the full set below */
          break;
#endif
     case TGT_ITEM:
          /* an item, carried or lying in the room */
          return(SRCH_FLOOR|SRCH_INVENTORY);
     case TGT_MONORSINGLE:
          /* a monster or a player */
          return(SRCH_CHARMLAST|SRCH_USERS|SRCH_MONSTERS);
     default:
          break;
     }

     /* "Any" and unknown target kinds may match every kind of name */
     return(SRCH_HIGHBITS|SRCH_CHARMLAST|SRCH_SPELLS|SRCH_FLOOR
          |SRCH_INVENTORY|SRCH_USERS|SRCH_MONSTERS);
}
