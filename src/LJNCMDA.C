/***************************************************************************
 *                                                                         *
 *   LJNCMDA.C                                                             *
 *                                                                         *
 *   Player commands, first part (attack .. demote).  Each cmd_...()       *
 *   function here carries out one command a player types in the game.     *
 *   The command dispatcher handle_commands() (LJNCMDS) calls them with    *
 *   the player's record and the command's table number after the input    *
 *   has been parsed into margc/margv.  The file covers fighting (attack,  *
 *   backstab, smash, bash, kick, jumpkick, punch), looking around         *
 *   (look, track, search, map), shops (stock, unstock, markup, list,      *
 *   buy, sell), parties (follow, join, leave, invite, uninvite),          *
 *   thieving and doors (rob, sneak, picklock, open, close, lock, drag),   *
 *   talking (broadcast, whisper, direct messages, ask, greet), gangs      *
 *   (create, broadgang, disband, promote, demote), and personal           *
 *   commands (train, aid, forgive, topten, set, experience, share).       *
 *   Two helpers at the end, calc_percent() and calc_exp_percent(), work   *
 *   out the percentage of the way to the next level for EXPERIENCE.       *
 *   Most of the game rules behind these commands live in the other        *
 *   objects; the functions here check the player's input, report what     *
 *   happened to the player and the room, and call into those objects.     *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/*
This file has no variables of its own.  Its data segment (seg55, 0x34E5
bytes) holds nothing but the string literals of the functions below,
from offset 0000 on (the first one is ANSI_LTREDBLK, used by
cmd_any_attack()).  No instruction in seg19:0000-ACF3 reads or writes
seg55 except to pass the address of a string, no other segment refers
to seg55 at all, and the segment has no relocations.  So there are also
no function-static variables in this file.
*/

/* blue text, intensity kept (if-ANSI string as in MAJORMUD.H); used     */
/* only here, after ANSI_CLRLINE ANSI_BOLD (seg55:16F8)                  */
#define ANSI_FGBLUE    "\x1B[[\x1B[34m| \b \b \b]"

/*
atkmove and atktype (LJNACMB): the kind of blow an attack command asks
for.  Each command sets both before it calls cmd_any_attack(), and the
combat code reads them.  The values are those the commands below store
(cmd_punch 1, cmd_kick 2, cmd_jumpkick 3, cmd_backstab 4, cmd_attack 5,
cmd_bash 6, cmd_smash 7); LJNACMB.C calls 4 and 5 ATK_BACKSTAB and
ATK_NORMAL.
*/
#define MOVE_PUNCH     1           /* punch                                */
#define MOVE_KICK      2           /* kick                                 */
#define MOVE_JUMPKICK  3           /* jumpkick                             */
#define MOVE_BACKSTAB  4           /* backstab                             */
#define MOVE_NORMAL    5           /* plain attack, no special move        */
#define MOVE_BASH      6           /* bash                                 */
#define MOVE_SMASH     7           /* smash                                */

/*
What the caller asks find_action_target() (LJNFIND) to search for (its
flags argument).  The same names and values are used in LJNFIND.C and
LJNACTS.C.  This file uses only some of them: the others are listed so
that the flag combinations below can be read in full.
*/
#define SRCH_MONSTERS  0x0001      /* active monsters in the room          */
#define SRCH_USERS     0x0002      /* players in the room                  */
#define SRCH_INVENTORY 0x0004      /* anything the player carries          */
#define SRCH_FLOOR     0x0010      /* items in the room                    */
#define SRCH_SPELLS    0x0020      /* spells in the player's spell book    */
#define SRCH_NOTSELF   0x0080      /* players: leave out the searcher      */
#define SRCH_CHARMLAST 0x0800      /* monsters: charmed ones only after    */
                                   /*   all the others                     */

/* find_action_target(): what it found (its *type result) */
#define FTT_NONE       0x00        /* nothing matched the name             */
#define FTT_USER       0x01        /* a player (the result is a channel)   */
#define FTT_MONSTER    0x02        /* an active monster                    */
#define FTT_FLOOR      0x04        /* an item on the room floor            */
#define FTT_INVENTORY  0x08        /* an item the player carries           */
#define FTT_SPELL      0x10        /* a spell in the player's spell book   */
#define FTT_MULTIPLE   0x20        /* added when more than one matched     */

/* tournament (LJNLOG): the TOURNAMENT_PLAY option */
#define TOURN_ON       2           /* tournament play is on                */

/*
Result of a cmd_...() function for handle_commands() (LJNCMDS) and so
for execute_input() (LJNPEND).  0 means "not a game command" and any
other value means "handled", after which execute_input() shows the
prompt.  The value 2 is handled too, but execute_input() then returns
at once without a prompt, because the command has arranged its own
follow-up: a move still to be made, a command delay to be waited out,
or text that already carries its own prompt.
*/
#define RC_NOPROMPT    2           /* handled; do not show the prompt      */

/*
Gang shops (cmd_stock(), cmd_unstock(), cmd_markup()).  A shop record
has NSHOPITEMS (20) stock slots, but a gang shop uses only the first
ten, with at most 20 copies of an item in each.
*/
#define GANGSLOTS      10          /* stock slots a gang shop uses         */
#define GANGMAXQTY     20          /* most copies of an item in one slot   */
#define GANGMAXPRICE   9999        /* highest asking price that can be set */
#define MAXMARKUP      1000        /* highest markup percentage            */

/*
State of a door, gate or key exit that can be opened, closed and locked.
A Door or Gate keeps it in exitpar1s[dir], a Key exit in exitpar2s[dir]
(read from the messages and from the order in which OPEN, CLOSE, LOCK
and PICKLOCK change it).  PICKLOCK sets LOCK_CLOSED to unlock an exit
and LOCK sets LOCK_LOCKED, so "unlocked" and "closed" are one state.
*/
#define LOCK_OPEN      0           /* open: can be walked through          */
#define LOCK_CLOSED    1           /* shut but not locked                  */
#define LOCK_LOCKED    2           /* shut and locked                      */

/* highest broadcast channel number (JOIN {number}) */
#define MAXCHAN        255         /* channels are numbered 1 to MAXCHAN   */

/* SET MAXPAGES, MAXGOSSIP and MAXAUCTION: the player fields are bytes */
#define MAXLIMIT       255         /* largest limit that can be stored     */

/*
Status line modes for set_user_statline() (player.statline).  The header
names 0 off, 1 on and 2 full (SL_OFF, SL_ON, SL_FULL); the two custom
modes are the values this file stores for SET STATLINE [FULL] CUSTOM.
*/
#define SL_CUSTOM      3           /* the player's own text                */
#define SL_FULLCUSTOM  4           /* the player's own text, full mode     */
#define STATLINELEN    60          /* longest custom status line text      */

/* CREATE GANG */
#define GANG_MINEXP    100000L     /* experience needed to found a gang    */
#define GANGNAMELEN    19          /* longest gang name (the field holds   */
                                   /*   20 with its end mark)              */

/* experience is kept as billions plus a remainder below one billion */
#define BILLION        1000000000L /* experience points in one billion     */

/* TOPTEN */
#define TOPTEN_DEFAULT 10          /* lines shown when no count is typed   */

/* MAP: the map file is sent at most this far */
#define MAPMAXLINES    500         /* lines of the map file sent           */
#define MAPLINEBUF     500         /* size of the line buffer for one line */

/*
Conventions used by the commands below, explained once here.

  * Replies: a command builds its reply text with prf() and sends it to
    the player with tell_user(usrnum).  tell_room(map,room,x1,x2,...)
    sends the text to everyone in that room except the channels x1 and
    x2 (-1 for nobody); tell_group() does the same for a broadcast
    channel and tell_gang() for a gang.  prf_prompt(n) adds a fresh game
    prompt for player n after the text.
  * Command delay: add_delay(usrnum,n) makes the player wait n ticks
    before the next command is accepted; the fast background cycle
    (LJNBKGND) counts them down.  A command that has queued a delay or a
    move returns RC_NOPROMPT.
  * Name searches: find_action_target(), find_item_in_inventory() and the
    other name searches put every name that fits what the player typed
    into a "which one did you mean?" list.  terminate_multiple_matches(0)
    sends that list to the player (the command then ends);
    terminate_multiple_matches(1) throws it away.
  * Dice: genrdn(0,100) is the module's percentile roll (a random number
    from 0 to 100).  A skill or door check succeeds when the roll is
    below the chance in percent, e.g. genrdn(0,100) < chance.
  * Almost every action ends resting and meditating (ST_RESTING,
    ST2_MEDITATING); a visible one also ends sneaking and hiding.
*/

/* experience display (cmd_experience) */
STATIC int calc_percent(unsigned long part,unsigned long whole);
STATIC unsigned long calc_exp_percent(unsigned long have_hi,
                                      unsigned long have_lo,
                                      unsigned long need_hi,
                                      unsigned long need_lo);

/*
The shared second half of every attack command (ATTACK, BACKSTAB, SMASH,
BASH, JUMPKICK, KICK and PUNCH).  Each of those commands first decides
what kind of blow the player is making, stores it in atkmove and atktype
(the MOVE_ values), and then calls this function to find the target and
start the fight.  The command table does not call it directly.

When the player named a target (ATTACK ORC), the name is looked up among
the players and the monsters in the room.  The attacker is never matched,
and charmed monsters are only matched when nothing else is.  A name that
fits several things gets the "which one did you mean?" list instead.
  - A player target: nobody may attack himself (a sysop in debug mode
    may, for testing), and nobody may attack in a protected room unless
    tournament play is on.  Otherwise the player's running autocombat
    is broken off and attack_user_user() (LJNCOMBT) makes the attack.
  - A monster target: the same protected-room rule applies, then
    attack_user_monster() (LJNCOMBT) makes the attack.
Making an attack always ends resting and meditating, and every attack
except a backstab also brings a hidden or sneaking player out into the
open.  A player who is too afraid (ability Flee) cannot attack at all.

With no target named (just ATTACK), the player's autocombat is restarted
against the target it had before.

Returns 1 when the command was dealt with (also when it was refused with
a message), and 0 when no target of that name is here or the target is
hidden from the attacker.  handle_commands() passes the value on, and 0
there means "not a game command" (LJNCMDS.C).
*/
int EXPORT
cmd_any_attack(                    /* find the target and start a fight    */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code (not used here)       */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the fight is in             */
     long target;                  /* channel or monster number found      */
     int type;                     /* what kind of target (FTT_)           */
     struct player *tplr;          /* the player being attacked            */
     char announce;                /* let attack_user_user() announce it   */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* candidates found (unused)            */
     char ok;                      /* result of the attack call            */
#ifndef GCWINNT

#endif
     rc=1;
     announce=1;
#ifndef GCWINNT

#endif
     /* sysop debug mode: say that we got here */
     if (uflags[usrnum].debug) {
          prf(ANSI_LTREDBLK);
          prf("Entering cmd_any_attack!\r");
          tell_user(usrnum);
     }
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* bring the stats up to date (abilities, items, spells) first */
     update_dynamic_stats(plr);
#ifndef GCWINNT

#endif
     /* a player under the Flee ability is too scared to start a fight */
     if (plr->status2&ST2_AFRAID) {
          plr->status&=~ST_JUSTARRIVED;
          plr->status&=~ST_RESTING;
          plr->status2&=~ST2_MEDITATING;
          prf("You are too afraid!\r");
          tell_user(usrnum);
          return(rc);
     }
#ifndef GCWINNT

#endif
     if (margc >= 2) {
          /*
          A target was named.  rstrin() puts the parsed words back into
          one string, so that a monster name of several words can be
          matched.  The encumbrance call only brings the player's
          encumbrance percentage (plr->encumpct) up to date; its result
          is not used.
          */
          rstrin();
          get_encumbrance_percent(-1,plr);
          target=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                    &count,SRCH_CHARMLAST|SRCH_NOTSELF
                                    |SRCH_USERS|SRCH_MONSTERS);
#ifndef GCWINNT

#endif
          /* an ambiguous name: the "which one?" list has been shown */
          if (type&FTT_MULTIPLE) {
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
#ifndef GCWINNT

#endif
          if (type == FTT_NONE) {
               /* nothing of that name here */
               return(0);
          }
          else if (type == FTT_USER) {
               /*
               Attacking another player.  Starting a fight ends resting
               and meditating, and anything but a backstab also ends
               hiding and sneaking.
               */
               rm=get_room_data(plr->room,plr->map);
               if (rm == NULL) {
                    return(rc);
               }
               plr->status&=~ST_JUSTARRIVED;
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               if (atkmove != MOVE_BACKSTAB) {
                    plr->hidden=0;
                    plr->status&=~ST_SNEAKING;
               }
#ifndef GCWINNT

#endif
               /* no attacking yourself, except for a sysop testing */
               if (usrnum == (int)target && !uflags[usrnum].debug) {
                    prf(ANSI_LTREDBLK);
                    prf("You cannot attack yourself!\r");
                    tell_user(usrnum);
#ifndef GCWINNT
                    return(rc);
#endif
               }
#ifdef GCWINNT
               else {
                    /*
                    In a protected room (a town square, say) players may not
                    fight, unless the sysop has turned tournament play on.
                    A sysop in debug mode is not stopped.  The room's own
                    reason is shown if it has one, otherwise a standard
                    "feeling of guilt" message.
                    */
                    if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)
                     && !uflags[usrnum].debug) {
                         prf(ANSI_CLRLINE);
                         if (!display_protected_reason(plr)) {
                              prf("You are overcome with a feeling of guilt and "
                                  "break off your attack.\r");
                              tell_user(usrnum);
                         }
#else

               /*
               In a protected room (a town square, say) players may not
               fight, unless the sysop has turned tournament play on.
               A sysop in debug mode is not stopped.  The room's own
               reason is shown if it has one, otherwise a standard
               "feeling of guilt" message.
               */
               if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)
                && !uflags[usrnum].debug) {
                    prf(ANSI_CLRLINE);
                    if (!display_protected_reason(plr)) {
                         prf("You are overcome with a feeling of guilt and "
                             "break off your attack.\r");
                         tell_user(usrnum);
#endif
                    }
#ifdef GCWINNT
                    else {
                         /*
                         (sic) If the two are already fighting each other (and not
                         by backstab), announce is set to 1, but it is 1 already.
                         The original probably meant 0 here, so that a fight going
                         on is not announced again.
                         */
                         if (is_combatting_user(usrnum,(int)target)) {
                              if (get_my_attack_type(usrnum) != MOVE_BACKSTAB) {
                                   announce=1;
                              }
                         }
                         /* a manual attack replaces any autocombat in progress */
                         if (is_inside_autocombat(usrnum)) {
                              display_autocombat_broken(usrnum,0);
                         }
                         kill_autocombat(usrnum,1);
                         /* a hidden target can only be attacked by one who sees it */
                         tplr=get_player((int)target);
                         if (tplr->hidden && !(plr->status&ST_SEEHIDDEN)) {
                              return(0);
                         }
                         /* being attacked wakes the target from rest or meditation */
                         tplr->status&=~ST_RESTING;
                         tplr->status2&=~ST2_MEDITATING;
                         /*
                         Make the attack.  (sic) Its result is tested, but both
                         ways end in return(rc): there is nothing in between.
                         */
                         ok=attack_user_user(usrnum,target,announce);
                         if (!ok) {
                         }
#else
                    return(rc);
               }

               /*
               (sic) If the two are already fighting each other (and not
               by backstab), announce is set to 1, but it is 1 already.
               The original probably meant 0 here, so that a fight going
               on is not announced again.
               */
               if (is_combatting_user(usrnum,(int)target)) {
                    if (get_my_attack_type(usrnum) != MOVE_BACKSTAB) {
                         announce=1;
#endif
                    }
#ifndef GCWINNT
               }

               /* a manual attack replaces any autocombat in progress */
               if (is_inside_autocombat(usrnum)) {
                    display_autocombat_broken(usrnum,0);
               }
               kill_autocombat(usrnum,1);

               /* a hidden target can only be attacked by one who sees it */
               tplr=get_player((int)target);
               if (tplr->hidden && !(plr->status&ST_SEEHIDDEN)) {
                    return(0);
               }

               /* being attacked wakes the target from rest or meditation */
               tplr->status&=~ST_RESTING;
               tplr->status2&=~ST2_MEDITATING;

               /*
               Make the attack.  (sic) Its result is tested, but both
               ways end in return(rc): there is nothing in between.
               */
               ok=attack_user_user(usrnum,target,announce);
               if (!ok) {
                    return(rc);
#endif
               }
          }
          else if (type == FTT_MONSTER) {
               /*
               Attacking a monster: the same preparations as for a
               player, without the self and debug checks.
               */
               rm=get_room_data(plr->room,plr->map);
               if (rm == NULL) {
                    return(rc);
               }
               plr->status&=~ST_JUSTARRIVED;
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               if (atkmove != MOVE_BACKSTAB) {
                    plr->hidden=0;
                    plr->status&=~ST_SNEAKING;
               }
#ifndef GCWINNT

#endif
               /* protected rooms protect the monsters too */
               if (tournament != TOURN_ON && (rm->flags&RF_PROTECTED)
                && !uflags[usrnum].debug) {
                    prf(ANSI_CLRLINE);
#ifdef GCWINNT
                    if (!display_protected_reason(plr)) {
                         prf("You are overcome with a feeling of guilt and break "
                             "off your attack.\r");
                         tell_user(usrnum);
#else
                    if (display_protected_reason(plr)) {
                         return(rc);
#endif
                    }
#ifndef GCWINNT
                    prf("You are overcome with a feeling of guilt and break "
                        "off your attack.\r");
                    tell_user(usrnum);
                    return(rc);
#endif
               }
#ifdef GCWINNT
               else {
                    /* a manual attack replaces any autocombat in progress */
                    if (is_inside_autocombat(usrnum)) {
                         display_autocombat_broken(usrnum,0);
                    }
                    kill_autocombat(usrnum,1);
                    /*
                    Make the attack.  Active monster numbers fit in a word, so
                    only the low word of the result is passed on, widened
                    again as unsigned.  (sic) As above, the result is tested
                    but both ways end in return(rc).
                    */
                    ok=attack_user_monster(usrnum,(unsigned)target);
                    if (!ok) {
                    }
#else

               /* a manual attack replaces any autocombat in progress */
               if (is_inside_autocombat(usrnum)) {
                    display_autocombat_broken(usrnum,0);
               }
               kill_autocombat(usrnum,1);

               /*
               Make the attack.  Active monster numbers fit in a word, so
               only the low word of the result is passed on, widened
               again as unsigned.  (sic) As above, the result is tested
               but both ways end in return(rc).
               */
               ok=attack_user_monster(usrnum,(unsigned)target);
               if (!ok) {
                    return(rc);
#endif
               }
          }
          else {
               /* an item or a spell: not something to attack */
               return(0);
          }
     }
     else {
          /*
          No target named: carry on fighting.  The same preparations as
          above, then autocombat is stopped and started again against
          the target it had (restart_autocombat(), LJNACMB).
          */
          plr->status&=~ST_JUSTARRIVED;
          plr->status&=~ST_RESTING;
          plr->status2&=~ST2_MEDITATING;
          if (atkmove != MOVE_BACKSTAB) {
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
          }
          if (is_inside_autocombat(usrnum)) {
               display_autocombat_broken(usrnum,0);
          }
          kill_autocombat(usrnum,1);
          if (!restart_autocombat(usrnum,0) && uflags[usrnum].debug) {
               /* there was nothing to restart: tell a sysop in debug mode */
               prf(ANSI_NORMAL);
               prf("DEBUG : COULD NOT RESTART AUTOCOMBAT.\r");
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The ATTACK command (CMD_ATTACK, called by handle_commands() in LJNCMDS
at 4:01EF): ATTACK {target}, a plain attack with the wielded weapon.  A
player with no weapon who knows how to punch (ability Punch, as a
martial artist does) punches instead, or backstabs when hiding or
sneaking.  The attack itself is made by cmd_any_attack().  Returns what
that returns, or 0 when there is no player.
*/
int EXPORT
cmd_attack(                        /* ATTACK: attack someone or something  */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* cmd_any_attack()'s result            */

     if (plr == NULL) {
          return(0);
     }
     atktype=atkmove=MOVE_NORMAL;

     /* bare hands and the Punch ability: fight with the fists */
     if (plr->weapon == 0 && user_has_ability(ABL_PUNCH,-1,plr)) {
          if (plr->hidden || (plr->status&ST_SNEAKING)) {
               atktype=atkmove=MOVE_BACKSTAB;
          }
          else {
               atktype=atkmove=MOVE_PUNCH;
          }
     }
     rc=cmd_any_attack(plr,cmd);
     return(rc);
}

/*
The BACKSTAB command (CMD_BACKSTAB, called by handle_commands() in
LJNCMDS at 4:01DE): BACKSTAB {target} (BS), an attack from hiding.  It
only counts as a backstab when the player is hidden or sneaking;
otherwise it is an ordinary attack.  A wielded weapon must be one made
for backstabbing (it carries the ability "Alter Backstab Attack Value");
with any other weapon the player is told so and the blow is struck as a
normal attack (atkmove), although atktype still says backstab.  An
unarmed backstab is allowed.  The attack itself is made by
cmd_any_attack().

Returns what cmd_any_attack() returns, 1 when the wielded weapon's
record cannot be loaded, or 0 when there is no player.
*/
int EXPORT
cmd_backstab(                      /* BACKSTAB: attack from hiding         */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* value returned to the dispatcher     */
     struct item *itm;             /* the wielded weapon                   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (plr->hidden || (plr->status&ST_SNEAKING)) {
          if (plr->weapon != 0) {
               itm=get_item_data(plr->weapon);
#ifdef GCWINNT
               if (itm != NULL) {
                    if (!item_has_ability(ABL_BACKSTABAV,0L,itm)) {
                         /* not a backstab weapon: strike a normal blow */
                         prf("You cannot backstab with this weapon.\r");
                         tell_user(usrnum);
                         atktype=MOVE_BACKSTAB;
                         atkmove=MOVE_NORMAL;
                         rc=cmd_any_attack(plr,cmd);
                    }
                    else {
                         atktype=atkmove=MOVE_BACKSTAB;
                         rc=cmd_any_attack(plr,cmd);
                    }
#else
               if (itm == NULL) {
                    return(rc);
               }
               if (!item_has_ability(ABL_BACKSTABAV,0L,itm)) {
                    /* not a backstab weapon: strike a normal blow */
                    prf("You cannot backstab with this weapon.\r");
                    tell_user(usrnum);
                    atktype=MOVE_BACKSTAB;
                    atkmove=MOVE_NORMAL;
                    rc=cmd_any_attack(plr,cmd);
               }
               else {
                    atktype=atkmove=MOVE_BACKSTAB;
                    rc=cmd_any_attack(plr,cmd);
#endif
               }
          }
          else {
               /* unarmed backstab */
               atktype=atkmove=MOVE_BACKSTAB;
               rc=cmd_any_attack(plr,cmd);
          }
     }
     else {
          /* not hidden: an ordinary attack */
          atktype=atkmove=MOVE_NORMAL;
          rc=cmd_any_attack(plr,cmd);
     }
     return(rc);
}

/*
The KILLBLOW command (CMD_KILLBLOW, called by handle_commands() in
LJNCMDS at 4:01CD): a command word without an effect.  Always returns 0,
so the word is treated as not being a game command.
*/
int EXPORT
cmd_killblow(                      /* KILLBLOW: not implemented            */
struct player *plr,                /*   the player (not used)              */
int cmd)                           /*   command code (not used)            */
{
     return(0);
}

/*
The SMASH command (CMD_SMASH, called by handle_commands() in LJNCMDS at
4:01BC): SMASH {target}, a smashing blow (ability Smash).  A player
without the ability is told so; otherwise cmd_any_attack() makes the
attack. Returns what cmd_any_attack() returns, 1 when the player lacks
the ability, or 0 when there is no player.
*/
int EXPORT
cmd_smash(                         /* SMASH: attack with a smashing blow   */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* value returned to the dispatcher     */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (user_has_ability(ABL_SMASH,usrnum,NULL)) {
          atktype=atkmove=MOVE_SMASH;
          rc=cmd_any_attack(plr,cmd);
     }
     else {
          prf(ANSI_CLRLINE ANSI_BOLD ANSI_FGRED);
          prf("You don't know the first thing about smashing!\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
The BASH command (CMD_BASH, called by handle_commands() in LJNCMDS at
4:01AB): BASH {direction} or BASH {target}.  Followed by a direction
with a door or a gate in it, the player tries to break it open by force;
followed by anything else, it is an attack with the bash move (ability
Bash and a wielded weapon needed).  BASH alone restarts autocombat.

Breaking a door: the chance in 100 is the player's strength plus the
exit's second parameter, exitpar2s (a difficulty bonus, inferred from
this use).  A try costs a short delay, the room sees it, and a
successful one opens the door (with open_door_by_force() of LJNSUPP).
Either way there is a 1 in 4 chance of taking 1 to 4 points of damage.
A door that is already open only gets a message, but (a quirk of the
original) the damage roll is made for it as well.

Without a door to bash the word is taken as a target to attack.  The
ability check is then made in two forms with the same outcome: the
ability is looked up by channel number when there is an exit that way,
and by player record otherwise (user_has_ability() takes either).

There is a branch for key exits that walks the player through the door
and slams it shut behind him, but it can never run (see the (sic) note
below).

Returns 1 when the command was dealt with, what cmd_any_attack()
returns for an attack, or 0 when there is no player.  The unreachable
walk-through branch would return RC_NOPROMPT (2); no prompt is wanted
there because move_user() has already shown the new room (inferred).
*/
int EXPORT
cmd_bash(                          /* BASH: bash a door open, or attack    */
struct player *plr,                /*   the bashing player                 */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* value returned to the dispatcher     */
     int found;                    /* parse_command() matched a word       */
     int dir;                      /* command code of the word: direction  */
     struct room *rm;              /* the player's room                    */
     int chance;                   /* chance in 100 to break the door      */
     int dmg;                      /* damage from a bash                   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          /* BASH alone: go on fighting the autocombat target */
          kill_autocombat(usrnum,1);
          /* (sic) tested, but both ways end in return(rc) */
#ifdef GCWINNT
          if (restart_autocombat(usrnum,0)) {
#else
          if (!restart_autocombat(usrnum,0)) {
               return(rc);
#endif
          }
#ifdef GCWINNT
          return(rc);
#endif
     }
     else {
          /* is the word after BASH a direction (command codes 0-9)? */
          found=parse_command(&dir,margv[1]);
          if (found != 0 && dir < NDIRS) {
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL && rm->exits[dir] != 0) {
                    /*
                    There is an exit that way.  The chance to break
                    through is the player's strength plus the exit's
                    second parameter.  Bashing is noisy: it ends sneaking
                    and hiding, and breaks off autocombat.
                    */
                    chance=plr->str;
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
                    chance+=rm->exitpar2s[dir];
                    if (is_inside_autocombat(usrnum)) {
                         display_autocombat_broken(usrnum,0);
                    }
                    kill_autocombat(usrnum,1);

                    if (rm->exittypes[dir] == EXIT_DOOR
                     || rm->exittypes[dir] == EXIT_GATE) {
                         /*
                         (sic) The type has just been found to be a door
                         or a gate, so it can never be EXIT_KEY here and
                         this walk-through branch never runs.
                         */
                         if (rm->exittypes[dir] == EXIT_KEY) {
                              chance+=(int)rm->exitpar3s[dir];
                              if (delay_done(usrnum)) {
                                   if (genrdn(0,100) < chance) {
                                        prf(ANSI_CLRLINE);
                                        prf("You bash the door open and walk "
                                            "through\r");
                                        tell_user(usrnum);
                                        /* through the door; move kind 5 */
                                        /* is "bashed the door" (LJNUTIL) */
                                        move_user(usrnum,dir,5);
                                        prf("The door slams shut behind "
                                            "you!\r");
                                        tell_user(usrnum);
                                        add_delay(usrnum,1);
                                        rc=RC_NOPROMPT;
                                   }
                                   else {
                                        prf("Your attempts to bash through "
                                            "fail!\r");
                                        tell_user(usrnum);
                                   }
                              }
                              else {
                                   prf(ANSI_CLRLINE);
                                   prf("You must wait before you may do "
                                       "that!\r");
                                   tell_user(usrnum);
                              }
                         }
                         else {
                              /* an ordinary door or gate: bash it */
                              if (rm->exitpar1s[dir] == LOCK_OPEN) {
                                   /* LOCK_OPEN: the door stands open */
                                   prf("The %s is already open.\r",
                                       rm->exittypes[dir] == EXIT_DOOR
                                       ? "door" : "gate");
                              }
                              else {
                                   /* a try takes time: 2 delay ticks */
                                   add_delay(usrnum,2);
                                   if (genrdn(0,100) < chance) {
                                        /* it gives way: open it, tell all */
                                        open_door_by_force(rm,dir,usrnum);

                                        /* the room sees it (up and down  */
                                        /* have their own wording) ...    */
                                        prf(ANSI_CLRLINE);
                                        if (dir == DIR_UP) {
                                             prf("You see %s bash the %s "
                                                 "above you.\r",
                                                 plr->firstname,
                                                 rm->exittypes[dir]
                                                 == EXIT_DOOR
                                                 ? "door" : "gate");
                                        }
                                        else if (dir == DIR_DOWN) {
                                             prf("You see %s bash the %s "
                                                 "below you.\r",
                                                 plr->firstname,
                                                 rm->exittypes[dir]
                                                 == EXIT_DOOR
                                                 ? "door" : "gate");
                                        }
                                        else {
                                             prf("You see %s bash the %s "
                                                 "to the %s.\r",
                                                 plr->firstname,
                                                 rm->exittypes[dir]
                                                 == EXIT_DOOR
                                                 ? "door" : "gate",
                                                 dirnames[dir]);
                                        }
                                        tell_room(plr->map,plr->room,usrnum,
                                                  -1,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                        /* ... and the basher is told */
                                        prf("You bashed the %s open.\r",
                                            rm->exittypes[dir] == EXIT_DOOR
                                            ? "door" : "gate");
                                   }
                                   else {
                                        /* it holds: the room sees the try, */
                                        /* worded for up, down or a side    */
                                        prf(ANSI_CLRLINE);
                                        if (dir == DIR_UP) {
                                             prf("You see %s attempt to bash "
                                                 "the %s above you.\r",
                                                 plr->firstname,
                                                 rm->exittypes[dir]
                                                 == EXIT_DOOR
                                                 ? "door" : "gate");
                                        }
                                        else if (dir == DIR_DOWN) {
                                             prf("You see %s attempt to bash "
                                                 "the %s below you.\r",
                                                 plr->firstname,
                                                 rm->exittypes[dir]
                                                 == EXIT_DOOR
                                                 ? "door" : "gate");
                                        }
                                        else {
                                             prf("You see %s attempt to bash "
                                                 "the %s to the %s.\r",
                                                 plr->firstname,
                                                 rm->exittypes[dir]
                                                 == EXIT_DOOR
                                                 ? "door" : "gate",
                                                 dirnames[dir]);
                                        }
                                        tell_room(plr->map,plr->room,usrnum,
                                                  -1,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                        /* ... and the basher is told */
                                        prf("Your attempts to bash through "
                                            "fail!\r");
                                   }
                              }

                              /*
                              1 time in 4 the bash hurts: 1-4 damage.
                              (sic) This is rolled for an already open
                              door as well.
                              */
                              if (genrdn(0,100) < 25) {
                                   dmg=genrdn(1,4);
                                   plr->hp-=dmg;
                                   prf("You take %d damage for bashing the "
                                       "door!\r",dmg);
                              }
                              tell_user(usrnum);
                         }
                    }
                    else {
                         /* not a door or a gate: BASH {target} attack */
                         if (user_has_ability(ABL_BASH,usrnum,NULL)) {
                              if (plr->weapon != 0) {
                                   atktype=atkmove=MOVE_BASH;
                                   rc=cmd_any_attack(plr,cmd);
                              }
                              else {
                                   prf(ANSI_CLRLINE ANSI_LTRED);
                                   prf("You need a weapon to bash with!\r");
                                   tell_user(usrnum);
                              }
                         }
                         else {
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("You don't know the first thing about "
                                  "bashing!\r");
                              tell_user(usrnum);
                         }
                    }
               }
               else {
                    /* no exit that way: BASH {target} attack */
                    if (user_has_ability(ABL_BASH,-1,plr)) {
                         if (plr->weapon != 0) {
                              atktype=atkmove=MOVE_BASH;
                              rc=cmd_any_attack(plr,cmd);
                         }
                         else {
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("You need a weapon to bash with!\r");
                              tell_user(usrnum);
                         }
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You don't know the first thing about "
                             "bashing!\r");
                         tell_user(usrnum);
                    }
               }
          }
          else {
               /*
               Not a direction: BASH {target}, an attack with the bash
               move.  It needs the Bash ability and a wielded weapon.
               */
               if (user_has_ability(ABL_BASH,-1,plr)) {
                    if (plr->weapon != 0) {
                         atktype=atkmove=MOVE_BASH;
                         rc=cmd_any_attack(plr,cmd);
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You need a weapon to bash with!\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("You don't know the first thing about bashing!\r");
                    tell_user(usrnum);
               }
          }
     }
     return(rc);
}

/*
The JUMPKICK command (CMD_JUMPKICK, called by handle_commands() in
LJNCMDS at 4:019A): JUMPKICK {target}, a flying kick (ability Jumpkick).
Without the ability the command does nothing and returns 0 (not a game
command); otherwise cmd_any_attack() makes the attack and its result is
returned.
*/
int EXPORT
cmd_jumpkick(                      /* JUMPKICK: attack with a jumpkick     */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* value returned to the dispatcher     */

     if (plr == NULL) {
          return(0);
     }
     if (user_has_ability(ABL_JUMPKICK,-1,plr)) {
          atktype=atkmove=MOVE_JUMPKICK;
          rc=cmd_any_attack(plr,cmd);
     }
     else {
          rc=0;                          /* no such ability: not a command */
     }
     return(rc);
}

/*
The KICK command (CMD_KICK, called by handle_commands() in LJNCMDS at
4:0189): KICK {target}, a kick (ability Kick).  Without the ability the
command does nothing and returns 0 (not a game command); otherwise the
attack is made by cmd_any_attack() and its result is returned.
*/
int EXPORT
cmd_kick(                          /* KICK: attack with a kick             */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* value returned to the dispatcher     */

     if (plr == NULL) {
          return(0);
     }
     if (user_has_ability(ABL_KICK,-1,plr)) {
          atktype=atkmove=MOVE_KICK;
          rc=cmd_any_attack(plr,cmd);
     }
     else {
          rc=0;                          /* no such ability: not a command */
     }
     return(rc);
}

/*
The PUNCH command (CMD_PUNCH, called by handle_commands() in LJNCMDS at
4:0178): PUNCH {target}, a punch (ability Punch).  Without the ability
the command does nothing and returns 0 (not a game command).  A hidden
or sneaking player with no weapon backstabs instead; otherwise it is a
punch, even with a weapon in hand.  cmd_any_attack() makes the attack
and its result is returned.
*/
int EXPORT
cmd_punch(                         /* PUNCH: attack with the fists         */
struct player *plr,                /*   the attacking player               */
int cmd)                           /*   command code, passed on            */
{
     int rc;                       /* value returned to the dispatcher     */

     if (plr == NULL) {
          return(0);
     }
     if (user_has_ability(ABL_PUNCH,-1,plr)) {
          if ((plr->hidden || (plr->status&ST_SNEAKING))
           && plr->weapon == 0) {
               atktype=atkmove=MOVE_BACKSTAB;
          }
          else {
               atktype=atkmove=MOVE_PUNCH;
          }
          rc=cmd_any_attack(plr,cmd);
     }
     else {
          rc=0;                          /* no such ability: not a command */
     }
     return(rc);
}

/*
The LOOK command (CMD_LOOK, called by handle_commands() in LJNCMDS at
4:0286, and by cmd_use() in LJNCMDB at 23:042B).  It has three forms:

  LOOK              shows the current room again in full, and tells the
                    room that the player is looking around;
  LOOK {direction}  peeks into the neighbouring room through that exit:
                    the player is moved there for a moment, shown the
                    room, and moved back;
  LOOK {name}       describes a player, monster, item or spell, a coin
                    pile or shop item, or runs the room's own command
                    text when the room has one.

A player who cannot see (dark room, blinded) gets can_see()'s message
and nothing else.  Players who are hidden look around without the room
being told.  Returns 1 when the command was handled, 0 when there is no
player record or no words were typed at all.
*/
int EXPORT
cmd_look(                          /* LOOK, LOOK {direction}, LOOK {name}  */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_LOOK, unused)    */
{
     int rc;                       /* value returned to the dispatcher     */
     int found;                    /* parse_command() recognised a word    */
     int dir;                      /* the command code it gave (direction) */
     long oldroom;                 /* room the player is really in         */
     struct room *rm;              /* that room, or the room looked at     */
     struct player *tplr;          /* the player being looked at           */
     long target;                  /* what find_action_target() found      */
     int type;                     /* its kind (FTT_)                      */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* number of matches, unused            */
     int light;                    /* can_see(): light level, unused       */
     char *lightdesc;              /* can_see(): light message, unused     */
     struct mudmsg *msg;           /* message of a "Cast" exit             */
     long destmap;                 /* map of the room looked into          */
     long savemap;                 /* map the player is really on          */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* nothing can be looked at in the dark or while blinded */
     if (!can_see(usrnum,plr,&light,&lightdesc)) {
          return(1);
     }
     if (margc == 1) {
          /*
          LOOK on its own: show the room again with its long description
          (longdesc 1, skipmove 0, not entered through an exit: -1).
          */
          display_room_desc(usrnum,1,0,-1,0);
          if (!plr->hidden) {
               prf(ANSI_CLRLINE);
               prf("%s is looking around the room.\r",plr->firstname);
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
     }
     else if (margc >= 2) {
          /* is the word after LOOK a direction (command codes 0-9)? */
          found=parse_command(&dir,margv[1]);
          if (found != 0 && dir < NDIRS) {
               /* LOOK {direction}: is there an exit that way at all? */
               oldroom=get_user_room(usrnum);
               rm=get_room_data(oldroom,plr->map);
               if (rm != NULL && rm->exits[dir] != 0) {
                    /*
                    Some exit types cannot be looked through: a locked
                    or closed door, an exit not yet found, and a few
                    special kinds that are shown as no exit at all.  A
                    "Map Change" exit leads into another map, so the
                    room looked into is on that map.
                    */
                    destmap=plr->map;
                    switch (rm->exittypes[dir]) {
#ifndef GCWINNT
                    case EXIT_NORMAL:
                         break;
#endif
                    case EXIT_KEY:
#ifdef GCWINNT
                         /* exitpar2s is not LOCK_OPEN while the exit is  */
                         /* closed or locked                              */
#else
                         /*
                         A shut exit: exitpar2s is not LOCK_OPEN while it
                         is closed or locked.  The message is
                         the closed-door one of EXIT_DOOR below; the jump
                         to it reproduces the original code, in which this
                         case has no copy of its own.
                         */
#endif
                         if (rm->exitpar2s[dir] != LOCK_OPEN) {
#ifdef GCWINNT
                              prf("The door is closed in that direction!\r");
                              tell_user(usrnum);
                              goto done;
#else
                              goto closed;
#endif
                         }
                         break;
#ifndef GCWINNT

                         /*
                         (sic) Unreachable.  The compiler gives a string
                         its place in the data segment where the string
                         first appears in the source, and in the original
                         program "The door is closed in that direction!"
                         comes before the "no exits" messages that follow
                         in this switch, although the only code that uses
                         it is under EXIT_DOOR further down.  The original
                         therefore had an earlier copy of the message that
                         the compiler threw away as dead code.  This
                         copy keeps the strings in the original order.
                         */
                         prf("The door is closed in that direction!\r");
#endif
                    case EXIT_HIDDEN:
                         /*
                         A hidden exit can only be looked through when
                         its EXF_VISBLOCKED flag is set; otherwise the
                         player is told there is no exit that way.  (sic)
                         The original tests the same flag twice.
                         */
                         if ((rm->exitpar1s[dir]&EXF_VISBLOCKED) != 0) {
                              break;
                         }
                         if ((rm->exitpar1s[dir]&EXF_VISBLOCKED) != 0) {
                              break;
                         }
                         /* not visible: fall into the "no exit" message */
                    case EXIT_TEXT:
                    case EXIT_REMOTE:
                         prf(ANSI_LTREDBLK);
                         if (dir == DIR_UP) {
                              prf("There are no exits upwards!\r");
                         }
                         else if (dir == DIR_DOWN) {
                              prf("There are no exits downwards!\r");
                         }
                         else {
                              prf("There are no exits to the %s!\r",
                                  dirnames[dir]);
                         }
                         tell_user(usrnum);
#ifdef GCWINNT
                         goto done;
#else
                         return(rc);
#endif
                    case EXIT_DOOR:
                         /* exitpar1s: LOCK_OPEN = the door is open */
                         if (rm->exitpar1s[dir] != LOCK_OPEN) {
#ifndef GCWINNT
closed:
#endif
                              prf("The door is closed in that direction!\r");
                              tell_user(usrnum);
#ifdef GCWINNT
                              goto done;
#else
                              return(rc);
#endif
                         }
                         break;
                    case EXIT_MAPCHANGE:
                         /* exitpar1s: the map the exit leads into */
                         destmap=rm->exitpar1s[dir];
                         break;
                    case EXIT_CAST:
                         /*
                         exitpar4s: a WCCMSG message shown instead of
                         the room beyond.  Without one, the room can be
                         looked into as usual.
                         */
                         if (rm->exitpar4s[dir] != 0) {
                              msg=get_message_data(rm->exitpar4s[dir]);
                              if (msg != NULL) {
                                   prf("%s\r",msg->msgs[0]);
                                   tell_user(usrnum);
                              }
#ifdef GCWINNT
                              goto done;
#else
                              return(rc);
#endif
                         }
                         break;
                    case EXIT_TRAP:
                         /* a trap exit with exitpar2s 2 is reported as   */
                         /* no exit (what the value 2 means is unknown)  */
                         if (rm->exitpar2s[dir] == 2) {
                              prf(ANSI_LTREDBLK);
                              if (dir == DIR_UP) {
                                   prf("There are no exits upwards!\r");
                              }
                              else if (dir == DIR_DOWN) {
                                   prf("There are no exits downwards!\r");
                              }
                              else {
                                   prf("There are no exits to the %s!\r",
                                       dirnames[dir]);
                              }
                              tell_user(usrnum);
#ifdef GCWINNT
                              goto done;
#else
                              return(rc);
#endif
                         }
#ifdef GCWINNT
                         break;
                    case EXIT_NORMAL:
                    case EXIT_SPELL:
                    case EXIT_ITEM:
                    case EXIT_TOLL:
                    case EXIT_ACTION:
                    case EXIT_GATE:
#endif
                         break;
                    }

                    /* tell the room which way the player is looking */
                    savemap=plr->map;
                    if (!plr->hidden) {
                         prf(ANSI_CLRLINE);
                         if (dir == DIR_UP) {
                              prf("%s is looking up.\r",plr->firstname);
                         }
                         else if (dir == DIR_DOWN) {
                              prf("%s is looking down.\r",plr->firstname);
                         }
                         else {
                              prf("%s is looking to the %s.\r",
                                  plr->firstname,dirnames[dir]);
                         }
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }

                    /*
                    Move the player into the room beyond for a moment
                    (without recording it in the trail), let the room's
                    entry checks run in look-only mode, and show the room
                    as if the player had just walked in.
                    */
                    set_user_location(usrnum,rm->exits[dir],destmap,1);
                    user_allowed_in_room(usrnum,plr->room,plr->map,rm->type,
                                         1);
                    display_room_desc(usrnum,1,1,-1,1);   /* long, no move */

                    /* the people over there see the player peek in from */
                    /* the opposite direction                            */
                    if (!plr->hidden) {
                         prf(ANSI_CLRLINE ANSI_MAGENTA);
                         if (revdir[dir] == DIR_UP) {
                              prf("%s peeks in from above!\r",plr->firstname);
                         }
                         else if (revdir[dir] == DIR_DOWN) {
                              prf("%s peeks in from below!\r",plr->firstname);
                         }
                         else {
                              prf("%s peeks in from the %s!\r",
                                  plr->firstname,dirnames[revdir[dir]]);
                         }
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }

                    /* and back to the room the player is really in */
                    set_user_location(usrnum,oldroom,savemap,1);
               }
               else {
                    /* no exit in that direction */
                    prf(ANSI_LTREDBLK);
                    if (dir == DIR_UP) {
                         prf("There are no exits upwards!\r");
                    }
                    else if (dir == DIR_DOWN) {
                         prf("There are no exits downwards!\r");
                    }
                    else {
                         prf("There are no exits to the %s!\r",dirnames[dir]);
                    }
                    tell_user(usrnum);
#ifndef GCWINNT
                    return(rc);
#endif
               }
#ifdef GCWINNT
done:
               return(rc);
#endif
          }
          else {
               /*
               LOOK {name}: put the typed words back together and find
               what they name.  The flags ask for monsters, players,
               anything carried, items in the room and the player's
               spells; what the high bits 0xF000 select is not known.
               */
               rstrin();
               count=0;
               target=find_action_target(plr->room,plr->map,margv[1],&type,
                                         &extra,&count,
                                         SRCH_MONSTERS|SRCH_USERS
                                         |SRCH_INVENTORY|SRCH_FLOOR
                                         |SRCH_SPELLS|0xF000);
               if ((type&FTT_MULTIPLE) != 0) {
                    /*
                    The name matched more than one thing (FTT_MULTIPLE
                    was added to the kind).  In auto-combat,
                    match_combat_target() picks among the player's
                    opponents (inferred from its name); otherwise, or
                    when that finds nothing, the player is shown the
                    "which one did you mean?" list and the command ends
                    here.
                    */
                    if (is_inside_autocombat(usrnum)) {
                         target=match_combat_target(usrnum,margv[1],&type);
                         if (type == FTT_NONE) {
                              terminate_multiple_matches(0);
                              return(1);
                         }
                    }
                    else {
                         terminate_multiple_matches(0);
                         return(1);
                    }
               }
               terminate_multiple_matches(1);
               if (type == FTT_NONE) {
                    /*
                    Nothing in the room by that name.  Try, in turn: an
                    item for sale in this shop, a pile of coins, the
                    room's command text (a WCCTEXT block the room record
                    names; perform_special_command() returns non-zero
                    when it handled the words), and the player's own
                    name.
                    */
#ifdef GCWINNT
                    if (!display_item_in_shop(usrnum,margv[1])
                     && !display_coin_description(usrnum,margv[1])) {
                         rm=get_room_data(plr->room,plr->map);
                         if (rm != NULL && rm->cmdtext != 0
                          && perform_special_command(usrnum,rm->cmdtext)) {
                              prf_prompt(usrnum);
                              tell_user(usrnum);
                              return(1);
                         }
                         if (h_ljnsame(margv[1],plr->firstname)) {
                              display_user_desc((long)usrnum);
                         }
                         else {
                              prf(ANSI_LTREDBLK);
                              rstrin();
                              prf("You do not see %s here!\r",margv[1]);
                              tell_user(usrnum);
                         }
#else
                    if (display_item_in_shop(usrnum,margv[1])) {
                         return(rc);
#endif
                    }
#ifndef GCWINNT
                    if (display_coin_description(usrnum,margv[1])) {
                         return(rc);
                    }
                    rm=get_room_data(plr->room,plr->map);
                    if (rm != NULL && rm->cmdtext != 0
                     && perform_special_command(usrnum,rm->cmdtext)) {
                         prf_prompt(usrnum);
                         tell_user(usrnum);
                         return(1);
                    }
                    if (h_ljnsame(margv[1],plr->firstname)) {
                         display_user_desc((long)usrnum);
                         return(rc);
                    }
                    prf(ANSI_LTREDBLK);
                    rstrin();
                    prf("You do not see %s here!\r",margv[1]);
                    tell_user(usrnum);
#endif
               }
               else if (type == FTT_USER) {
                    /*
                    Another player (target is the channel number).  A
                    hidden player can only be looked at by someone who
                    can see hidden things.
                    */
#ifdef GCWINNT
                    tplr=get_player(target);
                    if (tplr != NULL
                     && (usrnum == (unsigned)target || !tplr->hidden
                      || (plr->status&ST_SEEHIDDEN) != 0)) {
#else
                    tplr=get_player((int)target);
                    if (tplr != NULL
                     && (usrnum == (int)target || !tplr->hidden
                      || (plr->status&ST_SEEHIDDEN) != 0)) {
#endif
                         display_user_desc(target);

                         /* the others in the room see the look, unless */
                         /* one of the two is hidden                    */
                         if (!tplr->hidden && !plr->hidden) {
                              prf(ANSI_CLRLINE);
                              prf(ANSI_CYAN);
                              prf("%s looks %s up and down.\r",
                                  plr->firstname,tplr->firstname);
#ifdef GCWINNT
                              tell_room(plr->map,plr->room,usrnum,
                                        target,TRN_ALWAYS,TRB_ALL,
                                        TELL_PROMPT,TELL_NOCOLOR);
#else
                              tell_room(plr->map,plr->room,usrnum,
                                        (int)target,TRN_ALWAYS,TRB_ALL,
                                        TELL_PROMPT,TELL_NOCOLOR);
#endif
                         }

                         /* and the player looked at is told */
#ifdef GCWINNT
                         if (!plr->hidden && usrnum != (unsigned)target) {
#else
                         if (!plr->hidden && usrnum != (int)target) {
#endif
                              prf(ANSI_CLRLINE ANSI_CYAN);
                              prf("%s is looking at you.\r",plr->firstname);
#ifdef GCWINNT
                              prf_prompt(target);
                              tell_user(target);
#else
                              prf_prompt((int)target);
                              tell_user((int)target);
#endif
                         }
                    }
                    else {
                         prf(ANSI_LTREDBLK);
                         rstrin();
                         prf("You do not see %s here!\r",margv[1]);
                         tell_user(usrnum);
                    }
               }
               else if (type == FTT_MONSTER) {
                    /* an active monster in the room */
                    display_monster_desc(target);
               }
               else if (type == FTT_INVENTORY) {
                    /* an item carried */
                    display_item_desc(target);
               }
               else if (type == FTT_FLOOR) {
                    /* an item lying in the room */
                    display_item_desc(target);
               }
               else if (type == FTT_SPELL) {
                    /* a spell in the player's spell book */
                    display_spell_desc(target);
               }
               else {
                    prf(ANSI_LTREDBLK);
                    prf("Why would you want to look at that?\r");
                    tell_user(usrnum);
               }
          }
     }
     else {
          /* no words at all */
          rc=0;
     }
#ifdef GCWINNT
     rc=rc;                        /* no code, but it tips the compiler's   */
                                   /*   choice: rc gets the register, as in */
                                   /*   the original                       */
#endif
     return(rc);
}

/*
The TRACK command (CMD_TRACK, called by handle_commands() in LJNCMDS at
4:0411): TRACK {name} follows the trail of a player or monster.  The
name is looked up first among the things in the room (monsters, then
players other than the tracker); when nothing there matches, among all
players and active monsters anywhere (find_any_action_target()).
The tracking itself, with its skill roll and the direction shown, is
done by track_player() and track_monster() in the other files.  Like
any command, it ends resting and meditation, and it costs the player a
command delay.  Returns RC_NOPROMPT (2) after an attempt, so that
execute_input() returns at once without showing the prompt (the value
it otherwise gets while a command delay runs, see handle_commands() in
LJNCMDS); 1 when the syntax was shown or the name was ambiguous; 0 when
there is no player record.
*/
int EXPORT
cmd_track(                         /* TRACK {player or monster}            */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_TRACK, unused)   */
{
     int rc;                       /* value returned to the dispatcher     */
     long target;                  /* channel or monster number found      */
     int type;                     /* its kind (FTT_)                      */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* number of matches, unused            */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          /* TRACK with nothing after it */
          prf(ANSI_LTREDBLK);
          prf("Syntax: TRACK {monster}\r");
          tell_user(usrnum);
     }
     else {
          /* put the typed words back together and look in the room */
          rstrin();
          target=find_action_target(plr->room,plr->map,margv[1],&type,
                                    &extra,&count,
                                    SRCH_MONSTERS|SRCH_USERS|SRCH_NOTSELF);
          if ((type&FTT_MULTIPLE) != 0) {
               /* more than one match: show the "which one?" list */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);

          /* not in the room: look through the whole realm */
          if (type == FTT_NONE) {
               target=find_any_action_target(plr->room,plr->map,margv[1],
                                             &type);
          }
          switch (type) {
          case FTT_USER:
               /* a player: target is the channel number */
               track_player((int)target,usrnum);
               break;
          case FTT_MONSTER:
               /* an active monster */
               track_monster((unsigned)target,usrnum);
               break;
          case FTT_NONE:
#ifdef GCWINNT
                    default:
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("Your tracking skills fail you this time.\r");
                         tell_user(usrnum);
                         break;
                    case FTT_FLOOR:
                    case FTT_INVENTORY:
                    case FTT_SPELL:
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("Your tracking skills fail you this time.\r");
                         tell_user(usrnum);
                         break;
#else
          case FTT_FLOOR:
          case FTT_INVENTORY:
          case FTT_SPELL:
          default:
               /* nothing found, or an item or spell */
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("Your tracking skills fail you this time.\r");
               tell_user(usrnum);
               break;
#endif
          }

          /* every attempt costs a command delay */
          add_delay(usrnum,1);
          rc=RC_NOPROMPT;
     }
     return(rc);
}

/*
The TAME command (CMD_TAME, called by handle_commands() in LJNCMDS at
4:0422). Not implemented in 1.11p: it does nothing and returns 0, so the
dispatcher treats the word as an unknown command.
*/
int EXPORT
cmd_tame(                          /* TAME (not implemented)               */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_TAME, unused)    */
{
     return(0);
}

/*
The MESMERIZE command (CMD_MESMERIZE, called by handle_commands() in
LJNCMDS at 4:0433).  Not implemented in 1.11p: apart from the usual
check for a missing player record, it does nothing and returns 0, so the
dispatcher treats the word as an unknown command.
*/
int EXPORT
cmd_mesmerize(                     /* MESMERIZE (not implemented)          */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (unused)              */
{
     if (plr == NULL) {
          return(0);
     }
     return(0);
}

/*
The ROB command (CMD_ROB, called by handle_commands() in LJNCMDS at
4:046E): ROB {name} tries to steal from another player or a monster in
the room. The theft itself (skill roll, what is taken, getting caught)
is done in LJNUTIL by the functions rob_user() and rob_monster(); they
are passed NULL for "what", so they pick what to steal themselves.  An
attempt ends the player's sneaking and hiding, and costs a command
delay.  A hidden player can only be robbed by someone who can see hidden
things. Items and spells cannot be robbed.  Returns 1 (handled), or 0
when there is no player record.

(sic) Right after each add_delay() call the original code has a stray
"mov es,ax" (8E C0 at 19:1B46 and 19:1B7C): it copies into ES whatever
the delay function left in AX, and nothing reads ES afterwards, so it
has no effect.  No C statement tried reproduces it without changing
the code around it, so it is written here as one line of inline
assembler to keep the module byte-identical.  It is safe to delete.
*/
int EXPORT
cmd_rob(                           /* ROB {player or monster}              */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_ROB, unused)     */
{
     int rc;                       /* value returned to the dispatcher     */
     struct player *tplr;          /* the player being robbed              */
     long target;                  /* channel or monster number found      */
     int type;                     /* its kind (FTT_)                      */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* number of matches, unused            */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          /* ROB with nothing after it */
          prf(ANSI_LTREDBLK);
          prf("Syntax: ROB {user/monster}\r");
          tell_user(usrnum);
     }
     else {
          /* find the victim among the monsters and the other players here */
          rstrin();
          target=find_action_target(plr->room,plr->map,margv[1],&type,
                                    &extra,&count,
                                    SRCH_MONSTERS|SRCH_USERS|SRCH_NOTSELF);
          if ((type&FTT_MULTIPLE) != 0) {
               /* more than one match: show the "which one?" list */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          switch (type) {
          case FTT_USER:
               /* another player: trying it gives the thief away */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               tplr=get_player((int)target);
               if (tplr == NULL) {
                    break;
               }
#ifdef GCWINNT
               if (tplr->hidden && !(plr->status&ST_SEEHIDDEN)) {
#else
               if (tplr->hidden && (plr->status&ST_SEEHIDDEN) == 0) {
#endif
                    /* a hidden player the thief cannot see */
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("You don't see that anywhere!\r");
                    tell_user(usrnum);
                    break;
               }
               add_delay(usrnum,1);
#ifdef GCWINNT
               if (margc < 4) {
                    rob_user((int)target,NULL);
               }
               else {
                    rob_user((int)target,NULL);
               }
#else
               asm mov es,ax;           /* (sic) no effect, see above  */
               rob_user((int)target,NULL);
#endif
               break;
          case FTT_MONSTER:
               /* a monster: trying it gives the thief away */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               add_delay(usrnum,1);
#ifdef GCWINNT
               if (margc < 4) {
                    rob_monster((unsigned)target,NULL);
               }
               else {
                    rob_monster((unsigned)target,NULL);
               }
#else
               asm mov es,ax;           /* (sic) no effect, see above  */
               rob_monster((unsigned)target,NULL);
#endif
               break;
          default:
          case FTT_NONE:
               /* nothing by that name here */
               prf(ANSI_CLRLINE ANSI_LTREDBLK);
               prf("You don't see that anywhere!\r");
               tell_user(usrnum);
               break;
          case FTT_FLOOR:
          case FTT_INVENTORY:
          case FTT_SPELL:
               /* an item in the room or carried, or a spell */
               prf(ANSI_CLRLINE ANSI_LTREDBLK);
               prf("Why would you want to rob from that?\r");
               tell_user(usrnum);
               break;
          }
     }
     return(rc);
}

/*
The STOCK command (CMD_STOCK, called by handle_commands() in LJNCMDS at
4:0490): STOCK {item} [{price}] [{currency}] puts an item from the
player's inventory up for sale in a gang shop.

Only a gang shop (shop type SHOP_GANG) can be stocked, and only by a
player carrying the shop's controller: an item with the ability "Gang
Shop Item (controller)" whose value is the number of the gang house this
room belongs to.  Limited items, cursed items the player is wearing
(unless a second copy is carried), loyal items and items that cannot be
dropped are refused.

Gang shops use only the first ten stock slots of the shop record
(GANGSLOTS).  The item is added to a slot that already sells it (up to
20 copies, GANGMAXQTY), or
else to the first empty slot.  For a gang shop some fields of the
record have their own meaning: regentime[] holds the asking price,
regennum[] its currency, and maxqty[] the owner's user-id as a string.
The price is the last word typed, or the word before it when the last
word names a currency; "free" or "0" means free.  It is capped at 9999
(GANGMAXPRICE).
Without a price the item's own cost and currency are used.  Sysops with
debugging switched on (SYSOP DEBUG) see the slot contents as they are
searched.  Returns 1 (handled), or 0 when there is no player record.
*/
int EXPORT
cmd_stock(                         /* STOCK {item} [{price}] [{currency}]  */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_STOCK, unused)   */
{
     int rc;                       /* value returned to the dispatcher     */
     int haskey;                   /* player carries the shop controller   */
     int i;                        /* inventory / stock / currency counter */
     int slot;                     /* stock slot the item went into        */
     struct room *rm;              /* the room the player is standing in   */
     struct shop *shp;             /* the shop of that room                */
     struct item *itm;             /* item named by the player             */
#ifdef GCWINNT
     USHORT price;               /* asking price typed by the player     */
#else
     unsigned price;               /* asking price typed by the player     */
#endif
     int words;                    /* find_item_in_inventory(): words used */
     char invslot;                 /* find_item_in_inventory(): slot found */
     int cnt;                      /* match count, then copies carried     */
     int stocked;                  /* the item has been put into a slot    */
     int priced;                   /* the player gave a price              */
     int charges;                  /* charges of the carried copy          */
#ifdef GCWINNT
     SHORT currency;                 /* currency named, CUR_UNDEFINED = none */
#else
     int currency;                 /* currency named, CUR_UNDEFINED = none */
#endif
     char buf[20];                 /* first word of a currency name        */
#ifdef GCWINNT
     itm=NULL;
     itm=NULL;
#else

#endif
     rc=1;
     haskey=0;
     cnt=0;
     stocked=0;
     priced=0;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     if (margc >= 2) {
          price=0;
          currency=CUR_UNDEFINED;
#ifndef GCWINNT

#endif
          /* the player must be standing in a shop room */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               /* ... and the shop must be one that a gang owns */
               shp=get_shop_data(rm->shopnum);
               if (shp->type != SHOP_GANG) {
                    prf(ANSI_NORMAL);
                    prf("This is not a gang owned shop.\r");
                    tell_user(usrnum);
                    return(1);
               }
#ifndef GCWINNT

#endif
               /*
               Look through the whole inventory for this gang house's
               controller item: its "Gang Shop Item" ability value is the
               number of the gang house the shop belongs to.
               */
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (item_has_ability(ABL_GANGSHOPITEM,plr->items[i],NULL)
                     && get_item_ability_value(ABL_GANGSHOPITEM,
                                               plr->items[i],NULL)
                     == rm->ganghouse) {
                         haskey=1;
                    }
               }
               if (haskey) {
                    /* stocking the shop gives the player away */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
#ifndef GCWINNT

#endif
                    /* which carried item does the player mean? */
                    rstrin();
                    itm=find_item_in_inventory(usrnum,margv[1],&charges,
                                               &words,&invslot,&cnt,
                                               SRCH_INVENTORY);
                    terminate_multiple_matches(1);
                    if (itm == NULL) {
                         return(rc);
                    }
#ifndef GCWINNT

#endif
                    /* limited items stay in the players' hands */
                    if (itm->limit != 0) {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You may not stock limited items!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
#ifndef GCWINNT

#endif
                    /*
                    A cursed item the player is wearing cannot be got
                    rid of this way, unless the player carries a second
                    copy of it.
                    */
                    if ((item_has_ability(ABL_CURSED,0L,itm)
                      || item_has_ability(ABL_MAJORCURSE,0L,itm))
                     && user_is_wearing(usrnum,itm->number)) {
                         cnt=0;
                         for (i=0 ; i < NINVITEMS ; i++) {
                              if (plr->items[i] == itm->number) {
                                   cnt++;
                              }
                         }
                         if (cnt < 2) {
                              prf(ANSI_CLRLINE ANSI_LTREDBLK);
                              prf("You may not stock that item!\r");
                              tell_user(usrnum);
                              return(rc);
                         }
                    }
#ifndef GCWINNT

#endif
                    /* loyal items and items that cannot be dropped */
#ifdef GCWINNT
                    if (item_has_ability(ABL_LOYALITEM,0L,itm)) {
#else
                    if (item_has_ability(ABL_LOYALITEM,0L,itm)
                     || itm->nodrop) {
#endif
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You may not stock that item!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
#ifdef GCWINNT
                    if (itm->nodrop) {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You may not stock that item!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
#else

#endif
                    /*
                    First choice: a slot that already sells this item
                    and holds fewer than GANGMAXQTY copies.
                    */
                    for (i=0 ; i < GANGSLOTS ; i++) {
                         if (uflags[usrnum].debug) {
                              /* sysop trace of the slot contents */
                              prf("GANSHOP ITEM NMBRS SLOT %d => %s\r\n",i,
                                  spr("%lu",shp->items[i]));
                         }
                         if (shp->items[i] == itm->number
                          && shp->qty[i] < GANGMAXQTY && !stocked) {
                              stocked=1;
                              shp->dirty=1;
                              shp->qty[i]++;
                              slot=i;
                         }
                    }
#ifndef GCWINNT

#endif
                    /* otherwise the first empty slot */
                    if (!stocked) {
                         for (i=0 ; i < GANGSLOTS ; i++) {
                              if (shp->items[i] == 0 && !stocked) {
                                   shp->items[i]=itm->number;
                                   shp->qty[i]=1;
                                   stocked=1;
                                   slot=i;
                              }
                         }
                    }
#ifndef GCWINNT

#endif
                    /*
                    The asking price.  If the last word names a currency
                    (compared with the first word of each currency
                    name), the price is the word before it; otherwise
                    the last word is the price.  A price that reads as 0
                    only counts when the word is "free" or "0".
                    */
                    if (margc >= 2 && stocked) {
                         currency=CUR_UNDEFINED;
                         for (i=0 ; i < NCURRENCY ; i++) {
                              strcpy(buf,currnames[i]);
                              strtok(buf," ");
                              if (sameas(margv[margc-1],buf)) {
                                   currency=i;
                              }
                         }
                         if (currency == CUR_UNDEFINED) {
                              /* no currency typed: the last word is the */
                              /* price; "free" and "0" really mean 0     */
#ifdef GCWINNT
                              price=(USHORT)atol(margv[margc-1]);
#else
                              price=(unsigned)atol(margv[margc-1]);
#endif
                              if (price == 0) {
#ifdef GCWINNT
                                   if (sameas(margv[margc-1],"free")) {
                                        price=0;
                                        priced=1;
                                   }
                                   else if (sameas(margv[margc-1],"0")) {
#else
                                   if (sameas(margv[margc-1],"free")
                                    || sameas(margv[margc-1],"0")) {
#endif
                                        price=0;
                                        priced=1;
                                   }
                              }
                              else {
                                   priced=1;
                              }
                         }
                         else if (currency != CUR_UNDEFINED) {
                              /* a currency was typed: the price is the */
                              /* word before it                         */
#ifdef GCWINNT
                              price=(USHORT)atol(margv[margc-2]);
#else
                              price=(unsigned)atol(margv[margc-2]);
#endif
                              if (price == 0) {
#ifdef GCWINNT
                                   if (sameas(margv[margc-2],"free")) {
                                        price=0;
                                        priced=1;
                                   }
                                   else if (sameas(margv[margc-2],"0")) {
#else
                                   if (sameas(margv[margc-2],"free")
                                    || sameas(margv[margc-2],"0")) {
#endif
                                        price=0;
                                        priced=1;
                                   }
                              }
                              else {
                                   priced=1;
                              }
                         }
#ifndef GCWINNT

#endif
                         /* keep the price within 0..GANGMAXPRICE */
                         if (price <= 0) {
                              price=0;
                         }
                         if (price > GANGMAXPRICE) {
                              price=GANGMAXPRICE;
                         }
                    }
#ifndef GCWINNT

#endif
                    /* the price: as typed, or the item's own cost */
                    if (priced && stocked) {
                         shp->regentime[slot]=price;
                         shp->dirty=1;
                    }
                    else if (!priced && stocked) {
                         shp->regentime[slot]=itm->cost;
                    }
#ifndef GCWINNT

#endif
                    /* its currency: as typed, or the item's own one */
                    if (currency != CUR_UNDEFINED && stocked) {
                         shp->regennum[slot]=currency;
                         shp->dirty=1;
                    }
                    else if (currency == CUR_UNDEFINED && stocked) {
                         shp->regennum[slot]=itm->currency;
                         shp->dirty=1;
                    }
#ifndef GCWINNT

#endif
                    /* the shop now belongs to this player (user-id) */
                    if (stocked) {
                         strcpy((char *)shp->maxqty,plr->userid);
                         shp->dirty=1;
                    }
                    if (stocked) {
                         /* the item leaves the inventory; tell everyone */
                         prf(ANSI_NORMAL);
                         prf("You add the %s to your shops stock.\r",
                             itm->name);
                         tell_user(usrnum);
                         remove_item_from_inventory(usrnum,itm->number,
                                                    &charges,NULL);
                         prf(ANSI_CLRLINE);
                         prf("You see %s add a %s to the shops stock.\r",
                             plr->firstname,itm->name);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
                    else {
                         /* all ten slots hold other items */
                         prf(ANSI_NORMAL);
                         prf("No more new items may be stocked in this "
                             "shop.\r");
                         tell_user(usrnum);
                         rc=1;
                    }
               }
               else {
                    /* the player carries no controller item */
                    prf(ANSI_NORMAL);
                    prf("You do not have the correct item to stock this "
                        "shop.\r");
                    tell_user(usrnum);
                    rc=1;
               }
          }
          else {
               /* not in a shop room at all */
               prf(ANSI_LTREDBLK);
               prf("You cannot STOCK if you are not in your gangs shop!\r");
               tell_user(usrnum);
               rc=1;
          }
     }
     else {
          /* STOCK with nothing after it */
          prf(ANSI_LTREDBLK);
          prf("Syntax: STOCK {item} {price} {currency}\r");
          tell_user(usrnum);
     }
#ifndef GCWINNT

#endif
     /* the shop cache must write the record back */
     if (stocked) {
          shp->dirty=1;
     }
     return(rc);
}

/*
The UNSTOCK command (CMD_UNSTOCK, called by handle_commands() in LJNCMDS
at 4:04A1): takes goods back out of a gang shop.  UNSTOCK ALL empties
every stock slot of the shop onto the floor of the room; UNSTOCK {item}
moves one copy of a stocked item into the player's inventory.

Only a gang shop (shop type SHOP_GANG) can be unstocked, and only by a
player who carries the shop's controller: an item with the ability
"Gang Shop Item (controller)" whose value is the number of the gang
house this room belongs to.  Like most commands, it ends resting and
meditation; once the controller has been found, it also ends sneaking
and hiding.

Gang shops use only the first ten of the shop record's stock slots
(the same limit as cmd_stock()).  When the item is stocked in more than
one slot, the copy is taken from the slot with the fewest copies left;
a slot that runs empty is cleared.  Sysops with debugging switched on
(SYSOP DEBUG) see a few extra trace lines.  The shop record is marked
modified so that the shop cache writes it back.  Returns 1 (handled),
or 0 when there is no player record.
*/
int EXPORT
cmd_unstock(                       /* UNSTOCK {item} / UNSTOCK ALL command */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_UNSTOCK, unused) */
{
     int rc;                       /* value returned to the dispatcher     */
     int i;                        /* inventory / stock slot counter       */
     int haskey;                   /* player carries the shop controller   */
     struct room *rm;              /* the room the player is standing in   */
     struct item *itm;             /* item named by the player             */
     struct shop *shp;             /* the shop of that room                */
     int removed;                  /* an item has been taken out           */
     int count;                    /* match count (filled in, not used)    */
     int slot;                     /* stock slot the item is taken from    */
#ifdef GCWINNT
     int lowqty;              /* fewest copies seen in a slot so far  */
#else
     unsigned lowqty;              /* fewest copies seen in a slot so far  */
#endif
     char found;                   /* the item is in stock somewhere       */
     char emptied;                 /* UNSTOCK ALL moved at least one item  */
     long itemno;                  /* item number of the slot being emptied */
#ifndef GCWINNT

#endif
     rc=1;
     haskey=0;
     removed=0;
     slot=0;
     lowqty=GANGMAXQTY;            /* most copies cmd_stock() lets a slot  */
#ifdef GCWINNT
     /*   hold (19:1F3D), so any slot <= it  */
#else
                                   /*   hold (19:1F3D), so any slot <= it  */
#endif
     found=0;
     emptied=0;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     if (margc >= 2) {
          /* the player must be standing in a shop room */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               /* ... and the shop must be one that a gang owns */
               shp=get_shop_data(rm->shopnum);
               if (shp->type != SHOP_GANG) {
                    prf(ANSI_NORMAL);
                    prf("This is not a gang owned shop.\r");
                    tell_user(usrnum);
                    return(1);
               }
#ifndef GCWINNT

#endif
               /*
               Look through the whole inventory for this gang house's
               controller item: its "Gang Shop Item" ability value is the
               number of the gang house the shop belongs to.
               */
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (get_item_ability_value(ABL_GANGSHOPITEM,
                                               plr->items[i],NULL)
                     == rm->ganghouse) {
                         haskey=1;
                    }
               }
               if (haskey != 0) {
                    /* taking goods out gives the player away */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
#ifndef GCWINNT

#endif
                    /* put the spaces back so margv[1] is the whole name */
                    rstrin();
                    if (sameto(margv[1],"all")) {
                         /*
                         UNSTOCK ALL: drop every copy of every stocked
                         item on the floor, one at a time, and clear the
                         slots (item number and asking price).
                         */
                         for (i=0 ; i < GANGSLOTS ; i++) {
                              itemno=shp->items[i];
                              while (shp->qty[i] > 0) {
                                   shp->qty[i]--;
                                   /*
                                   (sic) The result is compared with -1
                                   (no free slot on the floor), but
                                   nothing is done about it: when the
                                   floor is full the copy is lost.
                                   */
                                   if (add_item_to_room(rm->roomnum,
                                                        rm->mapnum,itemno,
                                                        0,1) == -1) {
                                   }
                                   emptied=1;
                              }
                              shp->items[i]=0;
                              shp->regentime[i]=0;
                         }
                         if (emptied) {
                              /* tell the player and everyone in the room */
                              prf("You remove all the items from your shop "
                                  "and place them on the floor.\r");
                              tell_user(usrnum);
                              prf("You see %s remove all items from the gang "
                                  "shop and place them on the floor.\r",
                                  plr->firstname);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                         }
                         else {
                              prf("There are no stocked items to remove.\r");
                              tell_user(usrnum);
                         }
                         /* the shop cache must write the record back */
                         shp->dirty=1;
                    }
                    else {
                         /* UNSTOCK {item}: which item does the name mean? */
                         itm=get_shop_item_from_name(margv[1],shp,&count);
                         if (itm != NULL) {
                              /*
                              Find the stock slots that hold this item
                              with copies left, and pick the one with
                              the fewest copies (the last of equals).
                              */
                              for (i=0 ; i < GANGSLOTS ; i++) {
                                   /* stocked here, with copies left? */
                                   if (shp->items[i] == itm->number
                                    && shp->qty[i] > 0) {
                                        found=1;
                                        if (shp->qty[i] <= lowqty) {
                                             slot=i;
                                             lowqty=shp->qty[i];
                                        }
                                   }
#ifdef GCWINNT
                                   else if (uflags[usrnum].debug
                                    && shp->items[i] == itm->number) {
#else
                                   else if (uflags[usrnum].debug
                                         && shp->items[i] == itm->number) {
#endif
                                        /* sysop trace: slot with no stock */
                                        prf(ANSI_NORMAL);
                                        prf("FOUND ITEM IN STOCK.\r");
                                        if (shp->qty[i] == 0) {
                                             prf(ANSI_NORMAL);
                                             prf("STOCK LEVEL 0\r");
                                        }
                                   }
                              }
                              if (found) {
                                   /*
                                   Hand the player one copy, if it
                                   fits in the inventory (item number
                                   0L: the record itm is used; charges
                                   -2: the item's own number of uses,
                                   inferred from the -2 test at
                                   seg2:7E56).
                                   */
                                   if (add_item_to_inventory(usrnum,0L,-2,
                                                             itm)) {
                                        removed=1;
#ifndef GCWINNT

#endif
                                        /* tell the room, then the player */
                                        prf(ANSI_CLRLINE);
                                        prf("You see %s remove a %s from the "
                                            "shops stock.\r",plr->firstname,
                                            itm->name);
                                        tell_room(plr->map,plr->room,usrnum,
                                                  -1,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                        prf(ANSI_NORMAL);
                                        prf("You remove %s from the shops "
                                            "stock.\r",itm->name);
                                        tell_user(usrnum);
#ifndef GCWINNT

#endif
                                        /* one copy fewer in the slot */
                                        shp->dirty=1;
                                        shp->qty[slot]--;
                                        if (shp->qty[slot] == 0) {
                                             /* slot is empty: free it */
                                             if (uflags[usrnum].debug) {
                                                  prf(ANSI_NORMAL);
                                                  prf("REMOVING ITEM FROM "
                                                      "STOCK LIST.\r");
                                             }
                                             shp->items[slot]=0;
                                             shp->regentime[slot]=0;
                                        }
                                   }
                              }
                         }
                         /* unknown, unstocked, or no room to carry it */
                         if (!removed) {
                              prf(ANSI_NORMAL);
                              prf("This item is not currently in stock.\r");
                              tell_user(usrnum);
                         }
                         rc=1;
                    }
               }
               else {
                    /* the player carries no controller item */
                    prf(ANSI_NORMAL);
                    prf("You do not have the correct item to unstock this "
                        "shop.\r");
                    tell_user(usrnum);
                    rc=1;
               }
          }
          else {
               /* not in a shop room at all */
               prf(ANSI_LTREDBLK);
               prf("You cannot UNSTOCK if you are not in your gangs shop!\r");
               tell_user(usrnum);
          }
     }
     else {
          prf(ANSI_LTREDBLK);
          prf("Syntax: UNSTOCK {item}\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
The MARKUP command (CMD_MARKUP, called by handle_commands() in LJNCMDS at
4:04B2): sets the percentage a gang shop adds to the price of its goods.
The same rules apply as for UNSTOCK: the player must stand in a gang shop
(shop type SHOP_GANG) and carry the controller item of the gang house the
room belongs to.  The value typed is read as a number and kept between 0
and 1000 percent (MAXMARKUP); anything that is not a number counts as
0.  The shop record is marked modified so that the shop cache writes it
back.  Returns 1 (handled), or 0 when there is no player record.
*/
int EXPORT
cmd_markup(                        /* MARKUP {percentage value} command    */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_MARKUP, unused)  */
{
     int rc;                       /* value returned to the dispatcher     */
     int i;                        /* inventory slot counter               */
     int haskey;                   /* player carries the shop controller   */
     struct room *rm;              /* the room the player is standing in   */
     struct shop *shp;             /* the shop of that room                */
#ifdef GCWINNT
     SHORT pct;                      /* the new markup, in percent           */
#else
     int pct;                      /* the new markup, in percent           */

#endif
     rc=1;
     haskey=0;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     if (margc >= 2) {
          /* the player must be standing in a shop room ... */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               /* ... of a shop that a gang owns */
               shp=get_shop_data(rm->shopnum);
               if (shp->type != SHOP_GANG) {
                    prf(ANSI_NORMAL);
                    prf("This is not a gang owned shop.\r");
                    tell_user(usrnum);
                    return(1);
               }
#ifndef GCWINNT

#endif
               /* look for this gang house's controller item (cmd_unstock) */
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (get_item_ability_value(ABL_GANGSHOPITEM,
                                               plr->items[i],NULL)
                     == rm->ganghouse) {
                         haskey=1;
                    }
               }
               if (haskey != 0) {
                    /* changing prices gives the player away */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
                    rstrin();
#ifndef GCWINNT

#endif
                    /*
                    The new markup, kept within 0..MAXMARKUP percent.  The
                    original reads the number again (atol()) for each
                    test.  It is written as an if/else chain into pct
                    because that gives the original's code: the compiler
                    keeps pct in a register (DX), not in the frame.
                    */
                    if ((int)atol(margv[1]) < 0) {
                         pct=0;
                    }
                    else if ((int)atol(margv[1]) >= MAXMARKUP) {
                         pct=MAXMARKUP;
                    }
                    else {
                         pct=(int)atol(margv[1]);
                    }
                    shp->markup=pct;
                    shp->dirty=1;
                    prf(ANSI_NORMAL);
                    prf("New gang shop markup value set to %u percent.\r",
                        shp->markup);
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    /* the player carries no controller item */
                    prf(ANSI_NORMAL);
                    prf("You do not have the correct item to set the markup "
                        "value for this shop.\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifndef GCWINNT
               tell_user(usrnum);
#endif
               rc=1;
          }
          else {
               /* not in a shop room at all */
               prf(ANSI_LTREDBLK);
               prf("You cannot MARKUP if you are not in your gangs shop!\r");
               tell_user(usrnum);
          }
     }
     else {
          prf(ANSI_LTREDBLK);
          prf("Syntax: MARKUP {percentage value}\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
The LIST command (CMD_LIST, called by handle_commands() in LJNCMDS at
4:047F): shows what the shop in the player's room has for sale, through
the shop display of LJNDISP, display_shop_items().  LIST takes no
argument; with one, the command is not handled here and 0 goes back to
the dispatcher (inferred: so that the line can be taken for something
else).  Outside a shop the player is told off.  Returns 1 when handled,
0 otherwise.
*/
int EXPORT
cmd_list(                          /* LIST command: show a shop's goods    */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_LIST, unused)    */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the player is standing in   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          /* only a shop room has goods to show */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               display_shop_items(rm->shopnum,usrnum);
          }
          else {
               prf(ANSI_LTREDBLK);
               prf("You cannot LIST if you are not in a shop!\r");
               tell_user(usrnum);
          }
     }
     else {
          rc=0;                    /* LIST takes no argument               */
     }
     return(rc);
}

/*
The BUY command (CMD_BUY, called by handle_commands() in LJNCMDS at
4:04C3; ORDER is the same command).  In a shop room it buys the item
named (buy_item() in LJNUTIL does the work: price, money, inventory).
Buying ends sneaking and hiding.

Outside a shop:
  * BUY ROOM explains how a gang house is leased;
  * otherwise, if the room has a sysop command text (WCCTEXT block,
    room.cmdtext), the input is offered to it, so that a sysop can make
    BUY do something special in that room (perform_special_command() in
    LJNSPEC); if no line of the text matches, 0 goes back to the
    dispatcher (inferred: the input then counts as not understood);
  * otherwise the player is told that BUY only works in shops.

After a purchase in a shop room the room's command text gets the input
as well (this lets the sysop add effects to buying in that shop); its
result then decides what is returned.  When a command text has run, the
player gets a fresh prompt, the kernel's rstmbk() goes back to the
message file selected before (why it is needed here is not clear), and
a sysop in developer mode with debug level "buffers" sees the buffer
statistics.

Quirk of the original: when get_room_data() fails (rm is NULL) and the
argument is not ROOM, the room's type is still read through the NULL
pointer (sic); after BUY ROOM the same happens in the final check.
Returns 1 when handled, 0 when not, or when there is no player record.
*/
int EXPORT
cmd_buy(                           /* BUY {item} command                   */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_BUY, unused)     */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the player is standing in   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          prf(ANSI_LTREDBLK);
          prf("Syntax: BUY {item}\r");
          tell_user(usrnum);
     }
     else {
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               /* buying gives the player away; then buy what was named */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               rstrin();
               buy_item(rm->shopnum,margv[1]);
          }
          else if (sameas(margv[1],"room")) {
               prf(ANSI_NORMAL);
               prf("If you are a gang leader you may lease a Gang House.\r");
               tell_user(usrnum);
          }
          else if (rm->type != ROOM_SHOP) {   /* (sic) rm may be NULL     */
               if (rm->cmdtext != 0L) {
                    /* let the room's sysop command text handle the input */
                    if (perform_special_command(usrnum,rm->cmdtext)) {
                         prf_prompt(usrnum);
                         tell_user(usrnum);
                         rstmbk();
                         /* developer mode: show the buffer statistics */
                         if (devmode && uflags[usrnum].debug == DBG_BUFFERS) {
                              display_buffer_statistics();
                         }
                         return(1);
                    }
                    return(0);
               }
               /* nothing special here: BUY needs a shop */
               prf(ANSI_CLRLINE ANSI_LTREDBLK);
               prf("You cannot BUY if you are not in a shop!\r");
               tell_user(usrnum);
               return(1);
          }

          /* in a shop room the command text sees the input as well */
          if (rm->type == ROOM_SHOP && rm->cmdtext != 0L) {
               if (perform_special_command(usrnum,rm->cmdtext)) {
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    rstmbk();
                    if (devmode && uflags[usrnum].debug == DBG_BUFFERS) {
                         display_buffer_statistics();
                    }
                    return(1);
               }
               return(0);
          }
     }
     return(rc);
}

/*
The SELL command (CMD_SELL, called by handle_commands() in LJNCMDS at
4:04D4).  In a shop room it sells the item named from the player's
inventory to the shop (sell_item() in LJNUTIL does the work; its third
argument 0 means a real sale rather than an appraisal).  Selling ends
sneaking and hiding.  Outside a shop the player is told off.  Returns 1
(handled), or 0 when there is no player record.
*/
int EXPORT
cmd_sell(                          /* SELL {item} command                  */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_SELL, unused)    */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the player is standing in   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          prf(ANSI_LTREDBLK);
          prf("Syntax: SELL {item}\r");
          tell_user(usrnum);
     }
     else {
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               /* selling gives the player away; then sell (not appraise) */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               rstrin();
               sell_item(rm->shopnum,margv[1],0);
          }
          else {
               prf(ANSI_CLRLINE ANSI_LTREDBLK);
               prf("You cannot SELL if you are not in a shop!\r");
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The LEAVE command (CMD_LEAVE, called by handle_commands() in LJNCMDS at
4:04E5).  It has three uses:
  * LEAVE GANG takes the player out of his gang (remove_from_gang() in
    LJNGANG), tells the room, and saves the player record.  A gang's
    leader may not leave (he has to DISBAND GANG instead); the same
    answer is given when the gang record cannot be found.
  * LEAVE alone, while following another player, stops following him
    (stop_following() in LJNUTIL).
  * LEAVE alone, on a broadcast channel (joined with JOIN {number};
    player.bchannel, read and set through get_user_channel() and
    set_user_channel() in LJNUTIL), takes the player off it.  The
    others on the channel are told, the name of whoever last invited
    the player (ustate[].inviter) is cleared, and the channel is set
    back to 0 (none).
Anything else (more words, or nothing to leave) is not handled here and
0 goes back to the dispatcher.  Returns 1 when handled, 0 otherwise.
*/
int EXPORT
cmd_leave(                         /* LEAVE [GANG] command                 */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_LEAVE, unused)   */
{
     int rc;                       /* value returned to the dispatcher     */
     struct gang *gng;             /* the player's gang                    */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifdef GCWINNT
     if (margc > 2) {
          rc=0;                    /* too many words for LEAVE             */
     }
     else {
#else
     if (margc <= 2) {
#endif
          if (margc == 2 && sameas(margv[1],"gang")) {
               /* LEAVE GANG */
               if (plr->gang[0] != '\0') {
                    /* any member but the leader may leave */
                    gng=get_gang_data(plr->gang);
                    if (gng != NULL && !sameas(gng->leader,plr->firstname)) {
                         prf(ANSI_CLRLINE ANSI_LTBLUE);
                         prf("%s has left %s.\r",plr->firstname,plr->gang);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         prf(ANSI_CLRLINE ANSI_LTBLUE);
                         prf("You have left %s.\r",plr->gang);
                         tell_user(usrnum);
#ifndef GCWINNT

#endif
                         /* take him off the gang and keep the change */
                         remove_from_gang(usrnum,plr->gang);
                         save_player(usrnum);
                    }
                    else {
                         prf("You are the leader - you may not leave your "
                             "gang. Use DISBAND GANG\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTBLUE);
                    prf("You are not currently in a gang.\r");
                    tell_user(usrnum);
               }
#ifdef GCWINNT
               /* it decides the compiled code's shape) */
#else
               return(rc);         /* (as the original: same result, but   */
                                   /* it decides the compiled code's shape) */
#endif
          }
          else if (plr->leader != -1) {
               /* following someone (leader -1 means none): stop */
               stop_following(plr->leader,usrnum);
          }
          else if (get_user_channel(usrnum)) {
               /* on a broadcast channel: tell the channel, then leave it */
               prf(ANSI_CLRLINE);
               prf("%s just left your group (%d)\r",get_user_name(usrnum),
                   get_user_channel(usrnum));
               tell_group(get_user_channel(usrnum),usrnum);
               prf(ANSI_CLRLINE);
               prf("You just left group %d.\r",get_user_channel(usrnum));
               ustate[usrnum].inviter[0]='\0';   /* forget the inviter   */
               tell_user(usrnum);
               set_user_channel(usrnum,0);
          }
          else {
               rc=0;               /* nothing to leave                     */
          }
     }
#ifndef GCWINNT
     else {
          rc=0;                    /* too many words for LEAVE             */
     }
#endif
     return(rc);
}

/*
The FOLLOW command (CMD_FOLLOW, called by handle_commands() in LJNCMDS at
4:06AB).  FOLLOW {user} joins the party of another player in the room:
the player becomes a follower and moves wherever the leader goes.  The
leader must have invited him first (INVITE); add_to_group() in LJNUTIL
checks that and enters him in the leader's party list.  On joining, the
player's own party list keeps only the new leader, and his pending
invitation is cleared.  Both players are told.

FOLLOW alone, while following, stops following (as LEAVE does); without
a leader it shows the syntax.  Monsters cannot be followed yet, and
items or spells make no sense.  Returns 1 (handled), or 0 when there is
no player record.
*/
int EXPORT
cmd_follow(                        /* FOLLOW [user] command                */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_FOLLOW, unused)  */
{
     int rc;                       /* value returned to the dispatcher     */
     int type;                     /* what find_action_target() found      */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* find_action_target() output, unused  */
#ifdef GCWINNT
     unsigned target;                  /* channel of the player to follow      */
#else
     long target;                  /* channel of the player to follow      */
#endif
     int i;                        /* party slot counter                   */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     if (margc == 1) {
          /* FOLLOW alone: stop following, if there is a leader */
          if (plr->leader != -1) {
               stop_following(plr->leader,usrnum);
          }
          else {
               prf(ANSI_LTREDBLK);
               prf("Syntax: FOLLOW {user/monster}\r");
               tell_user(usrnum);
          }
     }
     else {
          /* find the player (or monster) named in the room, not oneself */
          rstrin();
          target=find_action_target(plr->room,plr->map,margv[1],&type,
                                    &extra,&count,
                                    SRCH_NOTSELF|SRCH_USERS|SRCH_MONSTERS);
#ifndef GCWINNT

#endif
          /* an ambiguous name: the "which one?" list has been shown */
          if (type&FTT_MULTIPLE) {
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
#ifndef GCWINNT

#endif
          switch (type) {
          case FTT_USER:
               if (usrnum != (int)target) {
                    /*
                    A follower has no party of his own: clear every
                    party slot except one that already holds the new
                    leader (-1 marks a free slot).
                    */
                    for (i=0 ; i < NGROUP ; i++) {
                         if (plr->group[i] != -1
                          && plr->group[i] != (int)target) {
                              plr->group[i]=-1;
                         }
                    }
#ifndef GCWINNT

#endif
                    /* join the leader's party, if he invited us */
                    if (add_to_group((int)target,usrnum,1)) {
                         plr->leader=(int)target;
                         prf(ANSI_CLRLINE ANSI_GREY);
                         prf("You are now following %s\r",
                             get_user_name((int)target));
                         tell_user(usrnum);
#ifndef GCWINNT

#endif
                         /* tell the leader, with a fresh prompt */
                         prf(ANSI_CLRLINE ANSI_GREY);
                         prf("%s started to follow you.\r",
                             get_user_name(usrnum));
                         prf_prompt((int)target);
                         tell_user((int)target);
#ifndef GCWINNT

#endif
                         /* the invitation has been used up */
                         ustate[usrnum].inviter[0]='\0';
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You must be invited first!\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Why would you follow yourself?\r");
                    tell_user(usrnum);
               }
               break;
          case FTT_MONSTER:
               prf("Following a monster - Not implemented yet.\r");
               tell_user(usrnum);
               break;
          case FTT_NONE:
          default:
               prf(ANSI_CLRLINE);
               prf("You don't see that anywhere!\r");
               tell_user(usrnum);
               break;
          case FTT_FLOOR:
          case FTT_INVENTORY:
          case FTT_SPELL:
               /* not searched for (flags above), but handled anyway */
               prf(ANSI_CLRLINE);
               prf("Why would you want to follow that?\r");
               tell_user(usrnum);
               break;
          }
     }
     return(rc);
}

/*
The IDENTITY command (CMD_IDENTITY, called by handle_commands() in
LJNCMDS at 4:06BC): not implemented.  It only checks that there is a
player record (inferred: left over from the usual start of a command)
and always returns 0, so the word is treated as not being a command.
*/
int EXPORT
cmd_identity(                      /* IDENTITY: not implemented            */
struct player *plr,                /*   the player (only tested)           */
int cmd)                           /*   command code (not used)            */
{
     if (plr == NULL) {
          return(0);
     }
     return(0);
}

/*
The JOIN command (CMD_JOIN, called by handle_commands() in LJNCMDS at
4:04F6).  It has three uses:
  * JOIN {number} moves the player to broadcast channel 1-255
    (player.bchannel; JOIN 0 leaves the channels).  The players on the
    old channel are told he left, those on the new one that he joined.
  * JOIN GANG {gang name} accepts an invitation to a gang (join_gang()
    in LJNGANG checks it) and saves the player record.  A gang member
    may not join a second gang.
  * Anything else is handed to cmd_follow(): JOIN {user} is the same as
    FOLLOW {user}.
Returns 1 when handled (or what cmd_follow() returns), 0 when there is
no player record.
*/
int EXPORT
cmd_join(                          /* JOIN {channel}/{user}/GANG {name}    */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code, passed on to FOLLOW  */
{
     int rc;                       /* value returned to the dispatcher     */
     int chan;                     /* channel number typed, 0 if none      */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc < 2) {
          prf(ANSI_CLRLINE ANSI_LTREDBLK);
          prf("Syntax: JOIN {group number} or {user name} or GANG "
              "{gangname}\r");
          tell_user(usrnum);
     }
     else {
          /*
          A number from 1 to 255, or "0" written out, picks a channel;
          anything else (atol() gives 0 for a word) is a gang or a name.
          */
          chan=(int)atol(margv[1]);
          if ((chan < 1 || chan > MAXCHAN)
           && (chan != 0 || !sameas(margv[1],"0"))) {
               if (margc > 2 && sameto(margv[1],"gang")) {
                    /* JOIN GANG {name}: only for players without a gang */
                    if (plr->gang[0] == '\0') {
                         rstrin();
                         join_gang(usrnum,margv[2]);
                         save_player(usrnum);
                    }
                    else {
                         prf("You may not join another gang!  You are "
                             "already a member of one.\r");
                         tell_user(usrnum);
                    }
                    return(rc);    /* (as the original: same result, but   */
                                   /* it decides the compiled code's shape) */
               }
               else {
                    /* JOIN {user} is FOLLOW {user} */
                    rc=cmd_follow(plr,cmd);
               }
          }
          else {
               /* say goodbye on the old channel, if there was one */
               if (get_user_channel(usrnum)) {
                    prf(ANSI_CLRLINE);
                    prf("%s just left your channel (%d)\r",
                        get_user_name(usrnum),get_user_channel(usrnum));
                    tell_group(get_user_channel(usrnum),usrnum);
               }

               /* switch, and say hello on the new one */
               set_user_channel(usrnum,chan);
               prf(ANSI_CLRLINE);
               prf("%s just joined your channel (%d)\r",
                   get_user_name(usrnum),get_user_channel(usrnum));
               tell_group(get_user_channel(usrnum),usrnum);
               prf(ANSI_CLRLINE);
               prf("You just joined channel %d.\r",get_user_channel(usrnum));
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The channel broadcast (CMD_BROADCAST, called by handle_commands() in
LJNCMDS at 4:0507).  The parser gives this code to a line that starts
with a quote or a dash ('hello or -hello) and to BR[OADCAST] {text}.
For a player on a broadcast channel (see JOIN):
  * a line of more than one word goes to everyone on the channel as
    Broadcast from {name} "{text}";
  * a single word goes out the same way when it starts with the quote
    or dash and is longer than that one character;
  * the quote, the dash or BROADCAST alone lists the players on the
    channel.
The kernel's rstrin() first puts the parsed words back together.  The
text sent is everything after the quote or dash, or after the command
word.  Without a channel the command is not handled here and 0 goes
back to the dispatcher.

Quirk of the original: the profanity check (PROFCHEK option, with the
kernel's profan()) only runs when the player is on no channel, which
can never be the case at that point, so channel broadcasts are never
checked (sic).  If it did trigger, the message would not be sent and 0
would be returned.  Returns 1 when handled, 0 otherwise.
*/
int EXPORT
cmd_broadcast(                     /* 'text or -text: talk on a channel    */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* value returned to the dispatcher     */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (get_user_channel(usrnum) && margc > 1) {
send:
          /* put the line back together */
          rstrin();
          if (!get_user_channel(usrnum) && profchek && profan(input)) {
               /* (sic) unreachable: we are always on a channel here */
               prf(ANSI_CLRLINE);
               prf("You are using too much profanity - your message is "
                   "not sent.\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
               return(0);
          }

          /*
          Send the text, without the leading quote or dash when it is
          joined to the first word, to everyone on the channel.
          */
          prf(ANSI_CLRLINE ANSI_YELLOW);
          if (margv[0][0] == '\'' || margv[0][0] == '-') {
               prf("Broadcast from %s \"%s\"\r",get_user_name(usrnum),
                   margv[0]+1);
          }
          else {
               prf("Broadcast from %s \"%s\"\r",get_user_name(usrnum),
                   margv[1]);
          }
          tell_group(get_user_channel(usrnum),-1);
     }
     else if (margc == 1 && get_user_channel(usrnum)) {
          /*
          These two are declared in this block, not at the top of the
          function: the compiler then puts its hidden copy of margv[0]
          (above) next to rc in the stack frame, as in the original.
          */
          int i;                        /* channel counter for the listing */
          char first;              /* no name listed yet (no comma needed) */

          /* one word: if there is text after the quote or dash, send it */
          first=1;
          if (strlen(margv[0]) > 1
           && (*margv[0] == '\'' || *margv[0] == '-')) {
               goto send;
          }

          /* otherwise (quote, dash or BROADCAST alone) list the channel */
          prf(ANSI_CLRLINE);
          prf("The following users are on channel %d:\r",
              get_user_channel(usrnum));
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)
                && get_user_channel(i) == get_user_channel(usrnum)) {
                    /* names are separated by commas */
                    if (first) {
                         first=0;
                    }
                    else {
                         prf(", ");
                    }
                    prf("%s",get_user_name(i));
               }
          }
          prf("\r");                /* seg55:0032, the tail of an earlier   */
                                   /*   literal (compiler string merging)  */
          tell_user(usrnum);
     }
     else {
          rc=0;                    /* not on a channel                     */
     }
     return(rc);
}

/*
The GUARD command (CMD_GUARD, called by handle_commands() in LJNCMDS at
4:0801): not implemented.  Like IDENTITY it only checks that there is a
player record and always returns 0, so the word is treated as not being
a command.
*/
int EXPORT
cmd_guard(                         /* GUARD: not implemented               */
struct player *plr,                /*   the player (only tested)           */
int cmd)                           /*   command code (not used)            */
{
     if (plr == NULL) {
          return(0);
     }
     return(0);
}

/*
The SNEAK command (CMD_SNEAK, called by handle_commands() in LJNCMDS at
4:0812): the player tries to move about unseen.  Any rest, meditation or
earlier sneak is ended first.  The attempt needs the game to allow
sneaking at the moment (can_sneak() in LJNSUPP: going by the names of
the routines it calls, nobody in the room is fighting the player and no
monster here could attack), no arguments, and the player's command delay
to have run out; it then breaks off autocombat and costs one tick of
delay.  A character with the Perfect Stealth ability always succeeds;
anyone else succeeds when a roll of genrdn(0,100) comes in under the
hide/sneak chance from calc_hide_sneak_chance().  On success the
ST_SNEAKING bit is set.

The player is not told the true result: after "Attempting to sneak..." a
failed attempt still ends the line as if it had worked, unless a second
roll of genrdn(0,100) comes in under the player's perception, in which
case the player notices "You don't think you're sneaking."  A sysop with
a debug level set sees "PERFECT STEALTH" when that ability made the
sneak.

Returns 0 when there is no player or when two words were typed
(handle_commands() then treats the line as not a game command and the
caller goes on with its other handling), 2 (RC_NOPROMPT) when the
attempt was made (the player now has a command delay running), and 1
otherwise.
*/
int EXPORT
cmd_sneak(                         /* SNEAK: start sneaking                */
struct player *plr,                /*   the player typing the command      */
int cmd)                           /*   command table number (unused)      */
{
     int rc;                       /* value returned to the dispatcher     */
     int chance;                   /* hide/sneak chance in percent         */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* sneaking ends resting, meditating and any earlier sneak            */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     plr->status&=~ST_SNEAKING;
     if (!can_sneak(usrnum)) {
          /* sneaking is not allowed just now (being fought, inferred)     */
          prf("You may not sneak right now!\r");
          tell_user(usrnum);
          add_delay(usrnum,1);
     }
     else if (margc == 2) {
          /* "SNEAK <word>" is not this command: let the caller go on      */
          rc=0;
     }
     else {
          if (margc == 1) {
               /* sneaking breaks off autocombat, with a notice if it ran  */
               if (is_inside_autocombat(usrnum)) {
                    display_autocombat_broken(usrnum,0);
               }
               kill_autocombat(usrnum,1);
               prf(ANSI_CLRLINE);
               if (delay_done(usrnum)) {
                    /* the attempt costs one tick of command delay         */
                    rc=RC_NOPROMPT;
                    add_delay(usrnum,1);
                    prf("Attempting to sneak...");
                    if (user_has_ability(ABL_PERFECTSTEALTH,-1,plr)) {
                         /* Perfect Stealth: the sneak always works        */
                         plr->status|=ST_SNEAKING;
                         prf("\r");
                    }
                    else {
                         /* roll against the hide/sneak chance; 95 is the  */
                         /* highest chance it may give (its maxchance)     */
                         chance=calc_hide_sneak_chance(plr,95,usrnum);
                         if (genrdn(0,100) < chance) {
                              plr->status|=ST_SNEAKING;
                              prf("\r");
                         }
#ifdef GCWINNT
                         else if (genrdn(0,100) < plr->perception) {
#else
                         else if (genrdn(0,100) >= plr->perception) {
                              /* failed, but the player does not notice */
                              prf("\r");
                         }
                         else {
#endif
                              /* failed, and the player's perception    */
                              /* caught it                              */
                              prf("You don't think you're sneaking.\r");
#ifdef GCWINNT
                         }
                         else {
                              /* failed, but the player does not notice */
                              prf("\r");
#endif
                         }
                    }
               }
               else {
                    prf("You must wait before you may do that!\r");
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               /* more than two words: show the syntax                    */
               prf(ANSI_LTREDBLK);
               prf("Syntax: SNEAK\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
#ifndef GCWINNT
          tell_user(usrnum);
#endif
          /* sysop debugging: say when Perfect Stealth made the sneak     */
          if (uflags[usrnum].debug
           && user_has_ability(ABL_PERFECTSTEALTH,-1,plr)
           && (plr->status&ST_SNEAKING)) {
               prf(ANSI_NORMAL);
               prf("PERFECT STEALTH\r");
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The PICKLOCK command (CMD_PICKLOCK, called by handle_commands() in
LJNCMDS at 4:0823): PICKLOCK <direction>, the player tries to pick the
lock of the exit in that direction.  Picking ends resting, meditating,
sneaking and hiding, breaks off autocombat and costs two ticks of
command delay whatever the outcome (a failed pick costs two more).  Two
kinds of exit can be picked:

  * a Key exit: exitpar2s is the lock state (LOCK_LOCKED, or
    LOCK_CLOSED once unlocked), exitpar3s the lock's bonus to the pick
    roll and exitpar4s how many ticks it stays unlocked;
  * a Door or Gate that is locked: exitpar1s is the door state
    (LOCK_LOCKED, or LOCK_CLOSED once unlocked), exitpar2s the pick
    bonus and exitpar3s how many ticks it stays unlocked.

The pick works when the player has some Picklocks skill and a random
roll, genrdn(0,100), comes in under the skill plus the lock's bonus.
The exit is then unlocked and queued with the exit timer
(add_exit_to_list() in LJNEXITS) so that it locks again after its delay
(at least one tick).  If the room behind the exit leads straight back
through a door or gate (for a Key exit also through another key exit),
that side is unlocked and queued too.  The room sees the pick and the
player is told.  A failed pick on a door or gate may spring the room's
pick-lock trap spell (room.picktrap), which room_cast_on_user() casts
on the player; otherwise the player reads "Your skill fails you this
time."  Note that the Key exit branch does not check that the lock was
locked; picking an unlocked key exit works the same way.

Returns 0 when there is no player or no direction was typed, and 1
otherwise.
*/
int EXPORT
cmd_picklock(                      /* PICKLOCK: pick the lock of an exit   */
struct player *plr,                /*   the player typing the command      */
int cmd)                           /*   command table number (unused)      */
{
     int rc;                       /* value returned to the dispatcher     */
     int found;                    /* parse_command() found a word         */
     int dir;                      /* direction of the exit (DIR_)         */
     long roomnum;                 /* the player's room number             */
     struct room *rm;              /* the player's room                    */
     struct room *orm;             /* the room on the other side           */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* picking a lock ends resting and meditating                         */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     if (margc == 1) {
          /* no direction typed: not handled here                          */
          return(0);
     }
     /* the attempt breaks off autocombat, with a notice if it ran         */
     if (is_inside_autocombat(usrnum)) {
          display_autocombat_broken(usrnum,0);
     }
     kill_autocombat(usrnum,1);
     /* the second word must be a direction (CMD_NORTH..CMD_DOWN)          */
     found=parse_command(&dir,margv[1]);
#ifdef GCWINNT
     if (found != 0) {
          if (dir < CMD_NONE) {
               roomnum=plr->room;
               rm=get_room_data(roomnum,plr->map);
               if (rm->exits[dir] != 0) {
                    /* any try gives the player away and costs two ticks        */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
                    add_delay(usrnum,2);
                    if (rm->exittypes[dir] == EXIT_KEY) {
                         /* a key lock: skill plus the lock's bonus (exitpar3s) */
                         if (plr->picklocks > 0
                          && genrdn(0,100) < (int)rm->exitpar3s[dir]
                                             +plr->picklocks) {
                              /* unlocked; it locks again after exitpar4s ticks */
                              rm->changed=1;
                              rm->exitpar2s[dir]=LOCK_CLOSED;
                              add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                                               max((int)rm->exitpar4s[dir],1));
                              /* unlock the same exit seen from the other side, */
                              /* if that room's exit leads straight back here   */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum) {
                                   if (orm->exittypes[revdir[dir]] == EXIT_DOOR
                                    || orm->exittypes[revdir[dir]] == EXIT_GATE) {
                                        /* a door or gate: LOCK_CLOSED is the   */
                                        /* unlocked state; relocks after        */
                                        /* exitpar3s                            */
                                        orm->changed=1;
                                        orm->exitpar1s[revdir[dir]]=LOCK_CLOSED;
                                        add_exit_to_list(orm->roomnum,orm->mapnum,
                                             revdir[dir],
                                             max((int)orm->exitpar3s[revdir[dir]],
                                                 1));
                                   }
                                   else if (orm->exittypes[revdir[dir]]
                                            == EXIT_KEY) {
                                        /* a key exit: LOCK_CLOSED is the       */
                                        /* unlocked state; relocks after        */
                                        /* exitpar4s                            */
                                        orm->changed=1;
                                        orm->exitpar2s[revdir[dir]]=LOCK_CLOSED;
                                        add_exit_to_list(orm->roomnum,orm->mapnum,
                                             revdir[dir],
                                             max((int)orm->exitpar4s[revdir[dir]],
                                                 1));
                                   }
#else
     if (found != 0 && dir < CMD_NONE) {
          roomnum=plr->room;
          rm=get_room_data(roomnum,plr->map);
          if (rm->exits[dir] != 0) {
               /* any try gives the player away and costs two ticks        */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               add_delay(usrnum,2);
               if (rm->exittypes[dir] == EXIT_KEY) {
                    /* a key lock: skill plus the lock's bonus (exitpar3s) */
                    if (plr->picklocks > 0
                     && genrdn(0,100) < (int)rm->exitpar3s[dir]
                                        +plr->picklocks) {
                         /* unlocked; it locks again after exitpar4s ticks */
                         rm->changed=1;
                         rm->exitpar2s[dir]=LOCK_CLOSED;
                         add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                                          max((int)rm->exitpar4s[dir],1));
                         /* unlock the same exit seen from the other side, */
                         /* if that room's exit leads straight back here   */
                         orm=get_room_data(rm->exits[dir],rm->mapnum);
                         if (orm != NULL
                          && orm->exits[revdir[dir]] == rm->roomnum) {
                              if (orm->exittypes[revdir[dir]] == EXIT_DOOR
                               || orm->exittypes[revdir[dir]] == EXIT_GATE) {
                                   /* a door or gate: LOCK_CLOSED is the   */
                                   /* unlocked state; relocks after        */
                                   /* exitpar3s                            */
                                   orm->changed=1;
                                   orm->exitpar1s[revdir[dir]]=LOCK_CLOSED;
                                   add_exit_to_list(orm->roomnum,orm->mapnum,
                                        revdir[dir],
                                        max((int)orm->exitpar3s[revdir[dir]],
                                            1));
#endif
                              }
#ifdef GCWINNT
                              /* tell the others in the room                    */
                              if (dir == DIR_UP) {
                                   prf("You see %s pick the lock on the %s above "
                                       "you.\r",plr->firstname,
                                       rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                       : "door");
                              }
                              else if (dir == DIR_DOWN) {
                                   prf("You see %s pick the lock on the %s below "
                                       "you.\r",plr->firstname,
                                       rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                       : "door");
                              }
                              else {
                                   prf("You see %s pick the lock on the %s to the "
                                       "%s.\r",plr->firstname,
                                       rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                       : "door",
                                       dirnames[dir]);
                              }
                              tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                        TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                              /* and the player                                 */
                              prf("You successfully unlocked the %s.\r",
                                  rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                  : "door");
                              tell_user(usrnum);
                         }
                         else {
                              /* a failure costs two more ticks (add_delay()    */
                              /* adds to the delay: four in all)                */
                              add_delay(usrnum,2);
                              prf(ANSI_CLRLINE);
                              prf("Your skill fails you this time.\r");
                              tell_user(usrnum);
                         }
                    }
                    else if (rm->exittypes[dir] == EXIT_DOOR
                          || rm->exittypes[dir] == EXIT_GATE) {
                         if (rm->exitpar1s[dir] == LOCK_LOCKED) {
                              /* a locked door: skill plus exitpar2s bonus      */
                              if (plr->picklocks > 0
                               && genrdn(0,100) < rm->exitpar2s[dir]
                                                  +plr->picklocks) {
                                   /* unlocked; relocks after exitpar3s ticks   */
                                   rm->changed=1;
                                   rm->exitpar1s[dir]=LOCK_CLOSED;
                                   add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                                                  max((int)rm->exitpar3s[dir],1));
                                   /* unlock the other side too, but only if    */
                                   /* it is a door or gate (unlike the key      */
                                   /* branch above, a key exit there is left    */
                                   /* locked)                                   */
                                   orm=get_room_data(rm->exits[dir],rm->mapnum);
                                   if (orm != NULL
                                    && orm->exits[revdir[dir]] == rm->roomnum) {
                                        if (orm->exittypes[revdir[dir]]
                                            == EXIT_DOOR
                                         || orm->exittypes[revdir[dir]]
                                            == EXIT_GATE) {
                                             orm->changed=1;
                                             orm->exitpar1s[revdir[dir]]=
                                                  LOCK_CLOSED;
                                             add_exit_to_list(orm->roomnum,
                                                  orm->mapnum,revdir[dir],
                                                  max((int)orm->exitpar3s[
                                                      revdir[dir]],1));
                                        }
                                   }
                                   /* tell the others in the room               */
                                   if (dir == DIR_UP) {
                                        prf("You see %s pick the lock on the %s "
                                            "above you.\r",plr->firstname,
                                            rm->exittypes[dir] == EXIT_GATE
                                            ? "gate" : "door");
                                   }
                                   else if (dir == DIR_DOWN) {
                                        prf("You see %s pick the lock on the %s "
                                            "below you.\r",plr->firstname,
                                            rm->exittypes[dir] == EXIT_GATE
                                            ? "gate" : "door");
                                   }
                                   else {
                                        prf("You see %s pick the lock on the %s "
                                            "to the %s.\r",plr->firstname,
                                            rm->exittypes[dir] == EXIT_GATE
                                            ? "gate" : "door",dirnames[dir]);
                                   }
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                                   /* and the player                            */
                                   prf("You successfully unlocked the %s.\r",
                                       rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                       : "door");
                                   tell_user(usrnum);
                              }
                              else {
                                   /* failed: two more ticks, as above          */
                                   add_delay(usrnum,2);
                                   if (rm->picktrap != 0) {
                                        /* the lock is trapped: the room casts  */
                                        /* its trap spell on the player, which  */
                                        /* does its own telling                 */
                                        room_cast_on_user(usrnum,rm->picktrap);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE);
                                        prf("Your skill fails you this time.\r");
                                        tell_user(usrnum);
                                   }
#else
                              else if (orm->exittypes[revdir[dir]]
                                       == EXIT_KEY) {
                                   /* a key exit: LOCK_CLOSED is the       */
                                   /* unlocked state; relocks after        */
                                   /* exitpar4s                            */
                                   orm->changed=1;
                                   orm->exitpar2s[revdir[dir]]=LOCK_CLOSED;
                                   add_exit_to_list(orm->roomnum,orm->mapnum,
                                        revdir[dir],
                                        max((int)orm->exitpar4s[revdir[dir]],
                                            1));
#endif
                              }
                         }
#ifndef GCWINNT
                         /* tell the others in the room                    */
                         if (dir == DIR_UP) {
                              prf("You see %s pick the lock on the %s above "
                                  "you.\r",plr->firstname,
                                  rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                  : "door");
                         }
                         else if (dir == DIR_DOWN) {
                              prf("You see %s pick the lock on the %s below "
                                  "you.\r",plr->firstname,
                                  rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                  : "door");
                         }
#endif
                         else {
#ifdef GCWINNT
                              /* the door is not locked: nothing to pick        */
#else
                              prf("You see %s pick the lock on the %s to the "
                                  "%s.\r",plr->firstname,
                                  rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                  : "door",
                                  dirnames[dir]);
                         }
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         /* and the player                                 */
                         prf("You successfully unlocked the %s.\r",
                             rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                             : "door");
                    }
                    else {
                         /* a failure costs two more ticks (add_delay()    */
                         /* adds to the delay: four in all)                */
                         add_delay(usrnum,2);
                         prf(ANSI_CLRLINE);
                         prf("Your skill fails you this time.\r");
                    }
               }
               else if (rm->exittypes[dir] == EXIT_DOOR
                     || rm->exittypes[dir] == EXIT_GATE) {
                    if (rm->exitpar1s[dir] == LOCK_LOCKED) {
                         /* a locked door: skill plus exitpar2s bonus      */
                         if (plr->picklocks > 0
                          && genrdn(0,100) < rm->exitpar2s[dir]
                                             +plr->picklocks) {
                              /* unlocked; relocks after exitpar3s ticks   */
                              rm->changed=1;
                              rm->exitpar1s[dir]=LOCK_CLOSED;
                              add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                                             max((int)rm->exitpar3s[dir],1));
                              /* unlock the other side too, but only if    */
                              /* it is a door or gate (unlike the key      */
                              /* branch above, a key exit there is left    */
                              /* locked)                                   */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum) {
                                   if (orm->exittypes[revdir[dir]]
                                       == EXIT_DOOR
                                    || orm->exittypes[revdir[dir]]
                                       == EXIT_GATE) {
                                        orm->changed=1;
                                        orm->exitpar1s[revdir[dir]]=
                                             LOCK_CLOSED;
                                        add_exit_to_list(orm->roomnum,
                                             orm->mapnum,revdir[dir],
                                             max((int)orm->exitpar3s[
                                                 revdir[dir]],1));
                                   }
                              }
                              /* tell the others in the room               */
                              if (dir == DIR_UP) {
                                   prf("You see %s pick the lock on the %s "
                                       "above you.\r",plr->firstname,
                                       rm->exittypes[dir] == EXIT_GATE
                                       ? "gate" : "door");
                              }
                              else if (dir == DIR_DOWN) {
                                   prf("You see %s pick the lock on the %s "
                                       "below you.\r",plr->firstname,
                                       rm->exittypes[dir] == EXIT_GATE
                                       ? "gate" : "door");
                              }
                              else {
                                   prf("You see %s pick the lock on the %s "
                                       "to the %s.\r",plr->firstname,
                                       rm->exittypes[dir] == EXIT_GATE
                                       ? "gate" : "door",dirnames[dir]);
                              }
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              /* and the player                            */
                              prf("You successfully unlocked the %s.\r",
                                  rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                  : "door");
                         }
                         else {
                              /* failed: two more ticks, as above          */
                              add_delay(usrnum,2);
                              if (rm->picktrap != 0) {
                                   /* the lock is trapped: the room casts  */
                                   /* its trap spell on the player, which  */
                                   /* does its own telling                 */
                                   room_cast_on_user(usrnum,rm->picktrap);
                                   return(rc);
                              }
#endif
                              prf(ANSI_CLRLINE);
                              prf("Your skill fails you this time.\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else {
#ifdef GCWINNT
                         /* no lock on this kind of exit                        */
#else
                         /* the door is not locked: nothing to pick        */
#endif
                         prf(ANSI_CLRLINE);
                         prf("Your skill fails you this time.\r");
#ifdef GCWINNT
                         tell_user(usrnum);
#endif
                    }
               }
               else {
#ifdef GCWINNT
                    /* no exit in that direction                                */
#else
                    /* no lock on this kind of exit                        */
#endif
                    prf(ANSI_CLRLINE);
                    prf("Your skill fails you this time.\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               return(rc);
#endif
          }
          else {
#ifdef GCWINNT
               prf(ANSI_LTREDBLK);
               prf("Syntax: PICKLOCK {direction}\r");
               tell_user(usrnum);
#else
               /* no exit in that direction                                */
               prf(ANSI_CLRLINE);
               prf("Your skill fails you this time.\r");
#endif
          }
     }
     else {
          prf(ANSI_LTREDBLK);
          prf("Syntax: PICKLOCK {direction}\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
#ifndef GCWINNT
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The SEARCH command (CMD_SEARCH, called by handle_commands() in LJNCMDS
at 4:0834): SEARCH, or SEARCH <direction>, the player looks for hidden
things. Searching ends resting, meditating, sneaking and hiding.  The
player must be able to see (can_see(): enough light, not blinded) and
must not be in autocombat.  SEARCH alone searches the room for hidden
items (display_items_in_room() in search mode shows what is found) and
tells the room "<name> is searching the area."; SEARCH <direction> looks
for a hidden exit that way (search_for_hidden_exits()).  Every search,
and a refused one too, costs one tick of command delay.

Returns 0 when there is no player or more than two words were typed, 2
(RC_NOPROMPT) after a search (the command delay is running), and 1
otherwise.
*/
int EXPORT
cmd_search(                        /* SEARCH: look for hidden things       */
struct player *plr,                /*   the player typing the command      */
int cmd)                           /*   command table number (unused)      */
{
     int rc;                       /* value returned to the dispatcher     */
     int found;                    /* parse_command() found a word         */
     int dir;                      /* direction to search (DIR_)           */
     int light;                    /* can_see(): light level, unused       */
     char *lightdesc;              /* can_see(): light message, unused     */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* searching ends resting, meditating, sneaking and hiding            */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     plr->status&=~ST_SNEAKING;
     plr->hidden=0;
     if (!can_see(usrnum,plr,&light,&lightdesc)) {
          /* too dark or blinded: the try still costs a tick               */
          add_delay(usrnum,1);
     }
     else if (is_inside_autocombat(usrnum)) {
          prf("You may not search while attacking!\r");
          tell_user(usrnum);
          add_delay(usrnum,1);
     }
     else if (margc == 1) {
          /* search the room: hidden items found are shown                 */
          display_items_in_room(usrnum,NULL,1,1);
          /* and everyone else here sees the player searching              */
          prf(ANSI_CLRLINE ANSI_CYAN);
          prf("%s is searching the area.\r",plr->firstname);
          tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
          add_delay(usrnum,1);
          rc=RC_NOPROMPT;
     }
     else if (margc == 2) {
          /* the second word must be a direction (CMD_NORTH..CMD_DOWN)     */
          found=parse_command(&dir,margv[1]);
#ifdef GCWINNT
          if (found != 0) {
               if (dir < CMD_NONE) {
                    search_for_hidden_exits(usrnum,dir);
               }
               else {
                    prf("Why would you want to search that?\r");
                    tell_user(usrnum);
               }
#else
          if (found != 0 && dir < CMD_NONE) {
               search_for_hidden_exits(usrnum,dir);
#endif
          }
          else {
               prf("Why would you want to search that?\r");
               tell_user(usrnum);
          }
          add_delay(usrnum,1);
          rc=RC_NOPROMPT;
     }
     else {
          /* more words: not this command                                  */
          rc=0;
     }
     return(rc);
}

/*
The OPEN command (CMD_OPEN, called by handle_commands() in LJNCMDS at
4:09A8): OPEN <direction> or OPEN <item> opens a door or gate, or opens
a container the player carries.  Opening ends resting and meditating and
breaks off autocombat.

When the word is a direction, the exit that way must be one of:

  * a Door or Gate: exitpar1s is its state (0 open, 1 closed, 2
    locked) and exitpar3s how many ticks it stays open;
  * a Key exit: exitpar2s is its state (0 open, 1 closed, 2 locked)
    and exitpar4s how many ticks it stays open.

A closed (not locked) exit is opened, which also ends sneaking and
hiding and costs a tick of command delay, and it is queued with the
exit timer, add_exit_to_list() (LJNEXITS), to shut again after its
delay (at least one tick).  If the room behind leads straight back
through a door or gate (or, for a Key exit, also through a key exit),
that side opens too and the players there are told.  The room the
player is in sees the door open.  Locked and already open exits only
draw a message.

Otherwise the rest of the line names an item in the inventory.  Only a
container (ITEM_CONTAINER) the player is allowed to use can be opened.
The item use code, use_no_target() (LJNUSE), carries out its use, and
if that worked, the coins the item holds (item.cash[], one maximum per
currency) are rolled from 0 up to each maximum and added to the
player's purse, and one charge is taken off the item
(deduct_item_charge()).  A container with no charges left only says
so.

Returns 0 when there is no player or the item may not be opened
(handle_commands() then treats the line as not handled), and 1
otherwise.
*/
int EXPORT
cmd_open(                          /* OPEN: open a door or a container     */
struct player *plr,                /*   the player typing the command      */
int cmd)                           /*   command table number, passed on    */
                                   /*   to use_no_target()                 */
{
     int rc;                       /* value returned to the dispatcher     */
     int found;                    /* parse_command() found a word         */
     int charges;                  /* charges of the item found            */
     int words;                    /* words of the input it matched        */
     int count;                    /* number of items that fit the name    */
     struct room *rm;              /* the player's room                    */
     struct room *orm;             /* the room on the other side           */
     struct item *itm;             /* the item named by the player         */
     char slot;                    /* its inventory slot                   */
     char used;                    /* use_no_target() succeeded            */
#ifdef GCWINNT
     int dir;                 /* item number, to re-read the record   */
#else
     int dir;                      /* direction of the exit (DIR_)         */
     long itemnum;                 /* item number, to re-read the record   */
#endif

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* opening something ends resting and meditating                      */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     if (margc == 1) {
          /* OPEN on its own: show the syntax                              */
          prf(ANSI_LTREDBLK);
          prf("Syntax: OPEN {Direction|Item}\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          /* the attempt breaks off autocombat, with a notice if it ran    */
          if (is_inside_autocombat(usrnum)) {
               display_autocombat_broken(usrnum,0);
          }
          kill_autocombat(usrnum,1);
          found=parse_command(&dir,margv[1]);
          if (found != 0 && dir < CMD_NONE) {
               /* OPEN <direction>: look at the exit that way              */
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL && rm->exits[dir] != 0) {
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
                    if (rm->exittypes[dir] == EXIT_DOOR
                     || rm->exittypes[dir] == EXIT_GATE) {
                         if (rm->exitpar1s[dir] == LOCK_OPEN) {
                              /* LOCK_OPEN: open already                   */
                              prf("The %s was already open.\r",
                                  rm->exittypes[dir] == EXIT_DOOR ? "door"
                                                                  : "gate");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else if (rm->exitpar1s[dir] == LOCK_CLOSED) {
                              /* closed but not locked: open it, and shut  */
                              /* it again after exitpar3s ticks            */
                              rm->changed=1;
                              rm->exitpar1s[dir]=LOCK_OPEN;
                              add_delay(usrnum,1);
                              add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                                             max((int)rm->exitpar3s[dir],1));
                              /* open the other side if it is a door or    */
                              /* gate leading straight back here           */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum
                               && (orm->exittypes[revdir[dir]] == EXIT_DOOR
                                || orm->exittypes[revdir[dir]]
                                   == EXIT_GATE)) {
                                   orm->changed=1;
                                   orm->exitpar1s[revdir[dir]]=LOCK_OPEN;
                                   add_exit_to_list(orm->roomnum,orm->mapnum,
                                        revdir[dir],
                                        max((int)orm->exitpar3s[revdir[dir]],
                                            1));
                                   /* and tell the players over there      */
                                   prf("The %s to the %s just opened.\r",
                                       rm->exittypes[dir] == EXIT_DOOR
                                       ? "door" : "gate",
                                       dirnames[revdir[dir]]);
                                   tell_room(orm->mapnum,orm->roomnum,usrnum,
                                             -1,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                              /* the room sees it, the player is told      */
                              prf("You see %s open the %s to the %s.\r",
                                  plr->firstname,
                                  rm->exittypes[dir] == EXIT_DOOR ? "door"
                                                                  : "gate",
                                  dirnames[dir]);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              prf("The %s is now open.\r",
                                  rm->exittypes[dir] == EXIT_DOOR ? "door"
                                                                  : "gate");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              /* LOCK_LOCKED: locked                       */
                              prf("The %s is locked.\r",
                                  rm->exittypes[dir] == EXIT_GATE ? "gate"
                                                                  : "door");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else if (rm->exittypes[dir] == EXIT_KEY) {
                         if (rm->exitpar2s[dir] == LOCK_OPEN) {
                              /* LOCK_OPEN: open already                   */
                              prf("The door was already open.\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else if (rm->exitpar2s[dir] == LOCK_CLOSED) {
                              /* closed but not locked: open it, and shut  */
                              /* it again after exitpar4s ticks            */
                              rm->changed=1;
                              rm->exitpar2s[dir]=LOCK_OPEN;
                              add_delay(usrnum,1);
                              add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                                             max((int)rm->exitpar4s[dir],1));
                              /* open the other side if it leads straight  */
                              /* back here                                 */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum) {
                                   if (orm->exittypes[revdir[dir]]
                                       == EXIT_DOOR
                                    || orm->exittypes[revdir[dir]]
                                       == EXIT_GATE) {
                                        /* a door or gate over there       */
                                        orm->changed=1;
                                        orm->exitpar1s[revdir[dir]]=LOCK_OPEN;
                                        add_exit_to_list(orm->roomnum,
                                             orm->mapnum,revdir[dir],
                                             max((int)orm->exitpar3s[
                                                 revdir[dir]],1));
                                        prf("The %s to the %s just "
                                            "opened.\r",
                                            rm->exittypes[dir] == EXIT_DOOR
                                            ? "door" : "gate",
                                            dirnames[revdir[dir]]);
                                        tell_room(orm->mapnum,orm->roomnum,
                                                  usrnum,-1,TRN_ALWAYS,
                                                  TRB_ALL,TELL_PROMPT,
                                                  TELL_NOCOLOR);
                                   }
                                   else if (orm->exittypes[revdir[dir]]
                                            == EXIT_KEY) {
                                        /* a key exit over there           */
                                        orm->changed=1;
                                        orm->exitpar2s[revdir[dir]]=LOCK_OPEN;
                                        add_exit_to_list(orm->roomnum,
                                             orm->mapnum,revdir[dir],
                                             max((int)orm->exitpar4s[
                                                 revdir[dir]],1));
                                        prf("The door to the %s just "
                                            "opened.\r",
                                            dirnames[revdir[dir]]);
                                        tell_room(orm->mapnum,orm->roomnum,
                                                  usrnum,-1,TRN_ALWAYS,
                                                  TRB_ALL,TELL_PROMPT,
                                                  TELL_NOCOLOR);
                                   }
                              }
                              /* the room sees it, the player is told      */
                              prf("You see %s open the door to the %s.\r",
                                  plr->firstname,dirnames[dir]);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              prf("The door is now open.\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              /* LOCK_LOCKED: locked                       */
                              prf("The door is locked.\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else {
                         /* any other kind of exit cannot be opened        */
                         prf(ANSI_LTREDBLK);
                         prf("That is not a door or a gate!\r");
#ifdef GCWINNT
                         tell_user(usrnum);
#endif
                    }
               }
               else {
                    /* no exit that way                                    */
                    prf(ANSI_LTREDBLK);
                    prf("That is not a door or a gate!\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
          else {
               /*
               OPEN <item>: put the spaces back so that the whole rest of
               the line is the item name, and look for it among the
               things the player carries.
               */
               rstrin();
               count=0;
               itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,
                                          &slot,&count,SRCH_INVENTORY);
               if (count > 1) {
                    /* several items fit: the "which one?" list is shown   */
                    terminate_multiple_matches(0);
                    return(1);
               }
               terminate_multiple_matches(1);
               if (itm != NULL) {
#ifdef GCWINNT
                    long itemnum;
#endif
                    itemnum=itm->number;
                    if (!user_can_use(plr,itm)) {
                         return(0);
                    }
                    /* read the record again (presumably because the item  */
                    /* buffer may have been reused, inferred); only        */
                    /* containers open                                     */
                    itm=get_item_data(itemnum);
                    if (itm->type == ITEM_CONTAINER) {
                         if (charges != 0) {
                              /* use the item, then read its record again  */
                              used=use_no_target(itm,usrnum,cmd);
                              itm=get_item_data(itemnum);
                              if (used) {
                                   /*
                                   Roll the coins inside: each cash[] slot is
                                   the most of one currency the container can
                                   hold, in the order of the player's purse
                                   (0 runic, 1 platinum, 2 gold, 3 silver,
                                   4 copper), and 0 up to that is found.
                                   */
                                   if (itm->cash[0] != 0) {
                                        plr->runic+=lngrnd(0L,itm->cash[0]);
                                   }
                                   if (itm->cash[1] != 0) {
                                        plr->platinum+=lngrnd(0L,
                                                              itm->cash[1]);
                                   }
                                   if (itm->cash[2] != 0) {
                                        plr->gold+=lngrnd(0L,itm->cash[2]);
                                   }
                                   if (itm->cash[3] != 0) {
                                        plr->silver+=lngrnd(0L,
                                                            itm->cash[3]);
                                   }
                                   if (itm->cash[4] != 0) {
                                        plr->copper+=lngrnd(0L,
                                                            itm->cash[4]);
                                   }
                                   /* and the container loses a charge    */
                                   deduct_item_charge(usrnum,itm,&charges);
                              }
#ifndef GCWINNT
                              return(rc);
#endif
                         }
                         else {
                              /* no charges left: nothing happens          */
                              prf("There is nothing more that %s can do "
                                  "for you.\r",itm->name);
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else {
                         /* not a container: not handled here              */
                         return(0);
                    }
               }
               else {
                    /* nothing by that name: show the syntax               */
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: OPEN {Direction|Item}\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
     }
#ifndef GCWINNT
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The CLOSE command (CMD_CLOSE, called by handle_commands() in LJNCMDS at
4:09B9): CLOSE {direction} shuts a door, gate or locked ("Key") exit
leading out of the player's room.

A player who is fighting, or who has a monster that could attack him,
may not close anything.  Otherwise the direction is parsed from the
second word, and the exit in that direction is examined:
  * a Door or Gate exit is closed by setting its first parameter
    (exitpar1s[] = LOCK_CLOSED, LOCK_OPEN meaning open);
  * a Key exit is closed by setting its second parameter
    (exitpar2s[] = LOCK_CLOSED).
Closing takes one round of delay (add_delay()).  An exit is two
one-way exits, one in each room, so when the room on the other side
has a matching exit back (same kind, leading back here) that one is
closed too, and the people there are told.  Both room records are
marked as changed in the room cache, so they are written back later.

Closing an exit also ends the player's resting, meditating, sneaking
and hiding, as any action does.  Returns 1 (the command was handled),
or 0 when there is no player record.
*/
int EXPORT
cmd_close(                         /* CLOSE {direction} command            */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result: 1, the command was handled   */
     int found;                    /* parse_command() found a direction    */
     int dir;                      /* direction of the exit (DIR_)         */
     struct room *rm;              /* the player's room                    */
     struct room *orm;             /* the room on the other side           */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* any action ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     if (is_inside_autocombat(usrnum) || is_being_attacked(usrnum)
      || plr->attackers > 0 || monster_could_attack(-1,plr)) {
          /* fighting, or about to be attacked: not now */
          prf("You may not close doors or gates while attacking or "
              "being attacked!\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
#ifdef GCWINNT
     else if (margc == 1) {
          /* no direction given */
          prf(ANSI_LTREDBLK);
          prf("Syntax: CLOSE {Direction}\r");
          tell_user(usrnum);
     }
     else {
#else
     else if (margc != 1) {
#endif
          /* a direction was given: find out which one */
          found=parse_command(&dir,margv[1]);
#ifdef GCWINNT
          if (found != 0 && dir < NDIRS) {
#else
          if (found == 0 || dir >= NDIRS) {
               /*
               Not a direction we know.  The usage message is written
               here, before the door code, because that is where the
               original has it first (the compiler allocates a string
               at its first appearance); the same message at the end of
               the function is the "no direction typed" case, and the
               compiler shares the code of the two.
               */
               prf(ANSI_LTREDBLK);
               prf("Syntax: CLOSE {Direction}\r");
          }
          else {
#endif
               /* look at the exit that way */
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL && rm->exits[dir] != 0) {
                    /* a visible act: no longer sneaking or hidden */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
                    if (rm->exittypes[dir] == EXIT_DOOR
                     || rm->exittypes[dir] == EXIT_GATE) {
                         /* door or gate: open is LOCK_OPEN in exitpar1s[] */
                         if (rm->exitpar1s[dir] == LOCK_OPEN) {
                              rm->changed=1;    /* save the room later */
                              rm->exitpar1s[dir]=LOCK_CLOSED;
                              add_delay(usrnum,1);
                              /* close the matching exit on the other side */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum
                               && (orm->exittypes[revdir[dir]] == EXIT_DOOR
                                || orm->exittypes[revdir[dir]] == EXIT_GATE)) {
                                   orm->changed=1;
                                   orm->exitpar1s[revdir[dir]]=LOCK_CLOSED;
                                   prf("The %s to the %s just closed.\r",
                                       rm->exittypes[dir] == EXIT_DOOR
                                       ? "door" : "gate",
                                       dirnames[revdir[dir]]);
                                   tell_room(orm->mapnum,orm->roomnum,
                                             usrnum,-1,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                              /* tell the room, then the player */
                              prf("You see %s close the %s to the %s.\r",
                                  plr->firstname,
                                  rm->exittypes[dir] == EXIT_DOOR
                                  ? "door" : "gate",
                                  dirnames[dir]);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              prf("The %s is now closed.\r",
                                  rm->exittypes[dir] == EXIT_DOOR
                                  ? "door" : "gate");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              prf(ANSI_LTREDBLK);
                              prf("That %s is not open. Closing it will do "
                                  "nothing!\r",
                                  rm->exittypes[dir] == EXIT_DOOR
                                  ? "door" : "gate");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else if (rm->exittypes[dir] == EXIT_KEY) {
                         /* key exit: exitpar2s[] is LOCK_OPEN while open */
                         if (rm->exitpar2s[dir] == LOCK_OPEN) {
                              rm->changed=1;    /* save the room later */
                              rm->exitpar2s[dir]=LOCK_CLOSED;
                              add_delay(usrnum,1);
                              /* close the matching exit on the other side */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum
                               && orm->exittypes[revdir[dir]] == EXIT_KEY) {
                                   orm->changed=1;
                                   orm->exitpar2s[revdir[dir]]=LOCK_CLOSED;
                                   prf("The door to the %s just closed.\r",
                                       dirnames[revdir[dir]]);
                                   tell_room(orm->mapnum,orm->roomnum,
                                             usrnum,-1,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                              /* tell the room, then the player */
                              prf("You see %s close the door to the %s.\r",
                                  plr->firstname,dirnames[dir]);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              prf("The door is now closed.\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              /* (sic) the type is EXIT_KEY here, */
                              /* so this always says "gate"       */
                              prf(ANSI_LTREDBLK);
                              prf("That %s is not open. Closing it will do "
                                  "nothing!\r",
                                  rm->exittypes[dir] == EXIT_DOOR
                                  ? "door" : "gate");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else {
                         prf(ANSI_LTREDBLK);
                         prf("That is not a door or a gate!\r");
#ifdef GCWINNT
                         tell_user(usrnum);
#endif
                    }
               }
               else {
                    /* no exit at all in that direction */
                    prf(ANSI_LTREDBLK);
                    prf("That is not a door or a gate!\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
#ifdef GCWINNT
          else {
               /*
               Not a direction we know.  The usage message is written
               here, before the door code, because that is where the
               original has it first (the compiler allocates a string
               at its first appearance); the same message at the end of
               the function is the "no direction typed" case, and the
               compiler shares the code of the two.
               */
               prf(ANSI_LTREDBLK);
               prf("Syntax: CLOSE {Direction}\r");
               tell_user(usrnum);
          }
#endif
     }
#ifndef GCWINNT
     else {
          /* no direction given */
          prf(ANSI_LTREDBLK);
          prf("Syntax: CLOSE {Direction}\r");
     }
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The DRAG command (CMD_DRAG, called by handle_commands() in LJNCMDS at
4:0AB9), used to carry a dying player out of a room.

  * DRAG on its own, while dragging someone, lets go of him.
  * DRAG {user name} starts dragging a player in the room whose hit
    points are down to 0 or below (unconscious or dying).  From then on
    the dragged player is taken along whenever the dragger moves
    (ST_DRAGGING and player.dragging, used by the movement code).
  * DRAG {user name} {direction} starts dragging and at once sets off
    in that direction: the direction is stored in player.movedir and the
    background cycle (LJNBKGND) makes the move, taking the dragged
    player along, as soon as the command delay has run out.

A player who is already being dragged by someone else, or who is hidden
from a dragger who cannot see hidden things, cannot be taken.  Nobody
may be dragged out of a Colliseum room while arenasafe is set (the
sysop's safe-arena switch, set by a SYSOP command; inferred from its
other users).  Trying to drag a healthy player fails, and the victim
and the room are told about the attempt.  A direction word that
parse_command() knows but that is not one of the ten directions is
ignored without a message.

Returns 0 when there is no player record, 2 (RC_NOPROMPT) when a move in
the given direction has been queued, and 1 otherwise.

Three branches return straight after their message (hidden target,
Colliseum, "no exits to the ...").  That changes nothing for the
caller, but it is how the original was written: the compiler shares
identical message code between branches, and only these early returns
make it share exactly what the original binary shares.
*/
int EXPORT
cmd_drag(                          /* DRAG [{user name} [{direction}]]     */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result: 1 handled, 2 move queued     */
     int dir;                      /* direction to drag towards (DIR_)     */
     long roomnum;                 /* the player's room number             */
     struct room *rm;              /* the player's room                    */
#ifdef GCWINNT
     unsigned long tgt;                     /* channel of the player named          */
#else
     long tgt;                     /* channel of the player named          */
#endif
     int type;                     /* what the name matched (FTT_)         */
     struct player *tplr;          /* the player to be dragged             */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */
     int found;                    /* a direction word was understood      */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* any action ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     if (margc == 1 && (plr->status&ST_DRAGGING)) {
          /* DRAG alone while dragging: let go */
          prf(ANSI_CLRLINE);
          prf("You are no longer dragging %s.\r",
              get_user_name(plr->dragging));
          tell_user(usrnum);
          plr->status&=~ST_DRAGGING;
     }
     else if (margc > 1) {
          /* put the words back together and look for the player named */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                 &count,SRCH_USERS|SRCH_NOTSELF);
          if (type&FTT_MULTIPLE) {
               /* several players fit the name: the "which one?" list */
               /* has been shown, so keep it and stop here            */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type != FTT_USER) {
               /* the name is not a player in this room */
               prf(ANSI_LTREDBLK);
               prf("Syntax: DRAG {user name} [{direction}]\r");
               tell_user(usrnum);
          }
          else {
               /* a visible act: no longer sneaking or hidden */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               if (usrnum == (int)tgt) {
                    prf(ANSI_LTREDBLK);
                    prf("Why would you want to drag yourself around?\r");
                    tell_user(usrnum);
#ifdef GCWINNT
                    return(rc);
#endif
               }
               else {
                    tplr=get_player((int)tgt);
                    if (user_being_dragged((int)tgt)) {
                         /* somebody else is dragging him already */
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("%s is already being dragged.\r",
                             tplr->firstname);
                         tell_user(usrnum);
                    }
#ifdef GCWINNT
                    else if (tplr != NULL && tplr->hidden
                && !(plr->status&ST_SEEHIDDEN)) {
#else
                    else if (tplr != NULL && tplr->hidden
                          && !(plr->status&ST_SEEHIDDEN)) {
#endif
                         /* hidden, and we cannot see him: answer with */
                         /* the syntax, as if nobody of that name were */
                         /* here                                       */
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("Syntax: DRAG {user name} {direction} \r");
                         tell_user(usrnum);
#ifndef GCWINNT
                         return(rc);
#endif
                    }
                    else if (tplr != NULL && tplr->hp <= 0) {
                         /* down and helpless: he can be dragged; is */
                         /* there a direction after the name?        */
                         if (margc > 2) {
                              found=parse_command(&dir,margv[2]);
                         }
                         else {
                              found=0;
                         }
                         if (found) {
                              /* a direction follows the name (a word */
                              /* that is not a direction: nothing)    */
                              if (dir < NDIRS) {
                                   roomnum=plr->room;
                                   rm=get_room_data(roomnum,plr->map);
                                   if (rm->type == ROOM_COLLISEUM
                                    && arenasafe) {
                                        /* safe arena: nobody leaves */
                                        prf("You may not drag from the "
                                            "colliseum\r");
                                        tell_user(usrnum);
#ifndef GCWINNT
                                        return(rc);
#endif
                                   }
                                   else if (rm->exits[dir] != 0) {
                                        /*
                                        Start dragging and queue the move:
                                        the background cycle makes it
                                        (LJNBKGND) once the command delay
                                        has run out, in the direction
                                        stored in movedir.  Take a round
                                        of delay unless the player is
                                        still waiting anyway.
                                        */
                                        plr->status|=ST_DRAGGING;
                                        plr->dragging=(int)tgt;
                                        if (delay_done(usrnum)) {
                                             add_delay(usrnum,1);
#ifdef GCWINNT
                                             plr->movedir=dir;
                                             rc=RC_NOPROMPT;
#endif
                                        }
#ifdef GCWINNT
                                        else {
                                             plr->movedir=dir;
                                             rc=RC_NOPROMPT;
                                        }
#else
                                        plr->movedir=dir;
                                        rc=RC_NOPROMPT;
#endif
                                   }
                                   else {
                                        /* no exit that way */
                                        prf(ANSI_LTREDBLK);
                                        if (dir == DIR_UP) {
#ifdef GCWINNT
                                             prf("There are no exits "
                                                                                          "upwards!\r");
                                                                                     }
#else
                                             prf("There are no exits "
                                                 "upwards!\r");
                                             tell_user(usrnum);
                                        }
#endif
                                        else if (dir == DIR_DOWN) {
#ifdef GCWINNT
                                             prf("There are no exits "
                                                                                          "downwards!\r");
#else
                                             prf("There are no exits "
                                                 "downwards!\r");
                                             tell_user(usrnum);
#endif
                                        }
                                        else {
#ifdef GCWINNT
                                             prf("There are no exits to "
                                                                                          "the %s!\r",dirnames[dir]);
                                                                                     }
                                                                                     tell_user(usrnum);
#else
                                             prf("There are no exits to "
                                                 "the %s!\r",dirnames[dir]);
                                             tell_user(usrnum);
                                             return(rc);
                                        }
#endif
                                   }
#ifdef GCWINNT
                                   return(rc);
#endif
                              }
                         }
                         else {
                              /* no direction: just take hold of him */
                              roomnum=plr->room;
                              rm=get_room_data(roomnum,plr->map);
                              if (rm->type == ROOM_COLLISEUM && arenasafe) {
                                   /* safe arena: nobody leaves */
                                   prf("You may not drag from the "
                                       "colliseum\r");
                                   tell_user(usrnum);
                              }
                              else {
                                   /* take hold; he comes along when we */
                                   /* move                              */
                                   plr->status|=ST_DRAGGING;
                                   plr->dragging=(int)tgt;
                                   prf("You are now dragging %s.\r",
                                       tplr->firstname);
                                   tell_user(usrnum);
                              }
                         }
                    }
                    else {
                         /*
                         Still on his feet (or no record found).  Tell
                         the dragger; tell the victim when his message
                         level is "High"; and tell everyone else in the
                         room at noise level TRN_HIGH.  (sic) tplr is
                         read here without the NULL test that the
                         messages around it make.
                         */
                         prf(ANSI_CLRLINE);
                         prf("%s is too healthy to be dragged.\r",
                             tplr != NULL ? tplr->firstname : margv[1]);
                         tell_user(usrnum);
                         if (tplr->msglevel == MLV_HIGH) {
                              prf(ANSI_CLRLINE);
                              prf("%s tried to drag you from the room.\r",
                                  plr->firstname);
                              prf_prompt((int)tgt);
                              tell_user((int)tgt);
                         }
                         prf(ANSI_CLRLINE);
                         prf("%s attempted to drag %s out of the room.\r",
                             plr->firstname,
                             tplr != NULL ? tplr->firstname : margv[1]);
                         tell_room(plr->map,plr->room,usrnum,(int)tgt,
                                   TRN_HIGH,TRB_ALL,TELL_PROMPT,
                                   TELL_NOCOLOR);
                    }
               }
          }
     }
     return(rc);
}

/*
The INVITE command (CMD_INVITE, called by handle_commands() in LJNCMDS
at 4:0ADB), in two forms.

  * INVITE {user name} invites a player in the room to follow you: the
    inviter's name is noted in the other player's ustate[].inviter (the
    JOIN command checks it), and add_to_group() records the
    invitation.  When it succeeds, the invited player is told.
  * INVITE MEMBER {user name}, for a gang leader or lieutenant, invites
    a player in the room to join the gang (invite_to_gang() in
    LJNGANG keeps the invitation until he types JOIN GANG).  The name
    may also be a player the room search does not find directly, so
    find_any_action_target() is tried when the first search finds
    nothing.

Players who cannot be seen (hidden, to an inviter who cannot see hidden
things), players who have the inviter on their FORGET list, and the
inviter himself cannot be invited.

The "You don't see" and "You cannot invite" messages quote margv[1],
which after rstrin() is the whole rest of the line, so the MEMBER form
shows "member <name>" there (sic; the compiler shares these messages
between the two forms, so the original evidently wrote margv[1] in
both).  Returns 0 when there is no player record, else 1.
*/
int EXPORT
cmd_invite(                        /* INVITE [MEMBER] {user name}          */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result: 1, the command was handled   */
     struct player *tplr;          /* the player invited                   */
#ifdef GCWINNT
     unsigned tgt;                     /* channel of the player named          */
#else
     long tgt;                     /* channel of the player named          */
#endif
     int type;                     /* what the name matched (FTT_)         */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */
     struct gang *gng;             /* the inviter's gang (MEMBER form)     */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc == 1) {
          /* nobody named */
          prf(ANSI_LTREDBLK);
          prf("Syntax: INVITE {user name}\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          /* a visible act: no longer sneaking or hidden */
          plr->status&=~ST_SNEAKING;
          plr->hidden=0;
          /* INVITE MEMBER needs a gang: look the player's gang up */
          if (margc >= 3 && plr->gang[0] != '\0') {
               gng=get_gang_data(plr->gang);
               if (gng != NULL && sameto(margv[1],"member")) {
                    /* INVITE MEMBER {name}: only the leader or a lieutenant */
                    if (sameas(gng->leader,plr->firstname)
                     || (plr->flags&PF_LIEUTENANT)) {
                         /* find the player named after MEMBER */
                         rstrin();
                         tgt=find_action_target(plr->room,plr->map,
                                                margv[2],&type,&extra,
                                                &count,
                                                SRCH_USERS|SRCH_NOTSELF);
                         if (type == FTT_NONE) {
                              tgt=find_any_action_target(plr->room,plr->map,
                                                         margv[2],&type);
                         }
                         if (type&FTT_MULTIPLE) {
                              /* several fit: the "which one?" list is shown */
                              terminate_multiple_matches(0);
                              return(1);
                         }
                         terminate_multiple_matches(1);
                         if (type == FTT_NONE) {
                              prf("You don't see %s here!\r",margv[1]);
#ifdef GCWINNT
                              /* send the reply; the plain form below is skipped */
                              tell_user(usrnum);
#endif
                         }
                         else if (type != FTT_USER) {
                              /* found something, but not a player */
                              prf(ANSI_LTREDBLK);
                              prf("Syntax: INVITE MEMBER {user name}\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else if (usrnum != (int)tgt) {
                              tplr=get_player((int)tgt);
                              if (tplr != NULL && tplr->hidden
                               && !(plr->status&ST_SEEHIDDEN)) {
                                   /* hidden from us: as good as not here */
                                   prf("You don't see %s here!\r",margv[1]);
#ifdef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
                              else if (is_user_forgotten((int)tgt,usrnum)) {
                                   /* he has us on his FORGET list */
                                   prf("You cannot invite %s.\r",margv[1]);
#ifdef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
                              else {
                                   /* record the invitation; tell him if it */
                                   /* was accepted by the gang code          */
                                   if (invite_to_gang((int)tgt,plr->gang)) {
                                        prf(ANSI_CLRLINE ANSI_LTBLUE);
                                        if (plr->flags&PF_LIEUTENANT) {
                                             prf("Lieutenant ");
                                        }
                                        else {
                                             prf("Gang leader ");
                                        }
                                        prf("%s has invited you to join %s.\r",
                                            plr->firstname,plr->gang);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                   }
                                   prf(ANSI_CLRLINE ANSI_LTBLUE);
                                   prf("You have invited %s to join your "
                                       "gang.\r",get_user_name((int)tgt));
#ifdef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
                         }
                         else {
                              /* the player named himself */
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("Why would you invite yourself?\r");
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You must be the leader or a lieutenant of your "
                             "gang to invite new members!\r");
#ifdef GCWINNT
                         tell_user(usrnum);
#endif
                    }
#ifndef GCWINNT
                    /* send the reply; the plain form below is skipped */
                    tell_user(usrnum);
#endif
                    return(rc);
               }
          }
          /* INVITE {name}: find the player in the room */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,
                                 &extra,&count,SRCH_USERS|SRCH_NOTSELF);
          if (type&FTT_MULTIPLE) {
               /* several fit: the "which one?" list is shown */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type == FTT_NONE) {
               prf("You don't see %s here!\r",margv[1]);
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (type != FTT_USER) {
               /* found something, but not a player */
               prf(ANSI_LTREDBLK);
               prf("Syntax: INVITE {user name}\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (usrnum != (int)tgt) {
               tplr=get_player((int)tgt);
               if (tplr != NULL && tplr->hidden
                && !(plr->status&ST_SEEHIDDEN)) {
                    /* hidden from us: as good as not here */
                    prf("You don't see %s here!\r",margv[1]);
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else if (is_user_forgotten((int)tgt,usrnum)) {
                    /* he has us on his FORGET list */
                    prf("You cannot invite %s.\r",margv[1]);
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    /*
                    Note who invited him (JOIN looks this up), and
                    ask the party code to record the invitation;
                    the inviter is put in the front rank.
                    */
                    plr->rank=1;
                    strcpy(ustate[(int)tgt].inviter,get_user_name(usrnum));
                    if (add_to_group(usrnum,(int)tgt,0)) {
                         prf(ANSI_CLRLINE ANSI_BOLD ANSI_FGBLUE);
                         prf("%s has invited you to follow %s.\r",
                             get_user_name(usrnum),
                             get_object_pronoun(usrnum));
                         prf_prompt((int)tgt);
                         tell_user((int)tgt);
                    }
                    prf(ANSI_CLRLINE ANSI_BOLD ANSI_FGBLUE);
                    prf("You have invited %s to follow you.\r",
                        get_user_name((int)tgt));
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
          else {
               /* the player named himself */
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("Why would you invite yourself?\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
#ifndef GCWINNT
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The UNINVITE command (CMD_UNINVITE, called by handle_commands() in
LJNCMDS at 4:0AEC), the reverse of INVITE, in two forms.

  * UNINVITE {user name} removes a player from the inviter's group: he
    stops following (stop_following()), his channel is taken out of
    player.group[], and when nobody is left in the group the inviter's
    group rank is cleared.
  * UNINVITE MEMBER {user name}, for a gang leader or lieutenant, throws
    a member out of the gang.  The leader himself cannot be removed, a
    lieutenant can only be removed by the leader, and a lieutenant who
    tries to remove the leader is rebuked.  A name that is not a player
    in the game (or is a monster's name) is looked up in the gang
    records instead, so members who are offline can be removed too
    (remove_offline_user_from_gang() in LJNGANG).

Returns 0 when there is no player record, else 1.
*/
int EXPORT
cmd_uninvite(                      /* UNINVITE [MEMBER] {user name}        */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result: 1, the command was handled   */
#ifdef GCWINNT
     unsigned long tgt;                     /* channel of the player named          */
#else
     long tgt;                     /* channel of the player named          */
#endif
     int type;                     /* what the name matched (FTT_)         */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */
     struct player *tplr;          /* the member being removed             */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc == 1) {
          /* nobody named */
          prf(ANSI_LTREDBLK);
          prf("Syntax: UNINVITE {user name}\r");
          tell_user(usrnum);
     }
     else {
          /* UNINVITE MEMBER needs a gang: look the player's gang up */
          if (margc >= 3 && plr->gang[0] != '\0') {
               struct gang *gng;        /* the player's gang (MEMBER form) */
#ifndef GCWINNT

#endif
               gng=get_gang_data(plr->gang);
               if (gng != NULL && sameto(margv[1],"member")) {
                    /* UNINVITE MEMBER {name}: leader or lieutenant only */
                    if (sameas(gng->leader,plr->firstname)
                     || (plr->flags&PF_LIEUTENANT)) {
                         if (sameas(gng->leader,margv[2])) {
                              prf(ANSI_NORMAL);
                              prf("You are not able to uninvite the gang "
                                  "leader.\r");
                              tell_user(usrnum);
#ifdef GCWINNT
                              return(rc);
#endif
                         }
                         else {
                              /* find the player named after MEMBER */
                              rstrin();
                              tgt=find_action_target(plr->room,plr->map,
                                                     margv[2],&type,&extra,
                                                     &count,
                                                     SRCH_USERS|SRCH_NOTSELF);
                              if (type&FTT_MULTIPLE) {
                                   /* several fit: "which one?" is shown */
                                   terminate_multiple_matches(0);
                                   return(1);
                              }
                              terminate_multiple_matches(1);
                              if (type == FTT_NONE) {
                                   tgt=find_any_action_target(plr->room,
                                                              plr->map,
                                                              margv[2],
                                                              &type);
                              }
                              if (type == FTT_NONE || type == FTT_MONSTER) {
                                   /* not a player in the game: try the */
                                   /* gang records of offline members   */
                                   if (!remove_offline_user_from_gang(
                                        margv[2],plr->gang)) {
                                        prf("You don't see %s here!\r",
                                            margv[2]);
#ifdef GCWINNT
                                        tell_user(usrnum);
#endif
                                   }
                                   else {
                                        prf("You removed %s from your "
                                            "gang.\r",margv[2]);
#ifdef GCWINNT
                                        tell_user(usrnum);
#endif
                                   }
#ifndef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
                              else if (type != FTT_USER) {
                                   prf(ANSI_LTREDBLK);
                                   prf("Syntax: UNINVITE MEMBER {user "
                                       "name}\r");
                                   tell_user(usrnum);
                              }
                              else if (usrnum != (int)tgt) {
                                   /* (sic) tplr is not tested for NULL */
                                   tplr=get_player((int)tgt);
                                   if ((tplr->flags&PF_LIEUTENANT)
                                    && !sameas(plr->firstname,gng->leader)) {
                                        prf(ANSI_NORMAL);
                                        prf("You must be the gang leader "
                                            "to uninvite a lieutenant!\r");
                                        tell_user(usrnum);
#ifdef GCWINNT
                                        return(rc);
#endif
                                   }
#ifdef GCWINNT
                                   else if (sameas(tplr->firstname,
                                         gng->leader)
                               && (plr->flags&PF_LIEUTENANT)) {
#else
                                   else if (sameas(tplr->firstname,
                                                   gng->leader)
                                         && (plr->flags&PF_LIEUTENANT)) {
#endif
                                        /* a lieutenant against the leader */
                                        prf(ANSI_NORMAL);
                                        prf("Such insolence as this may "
                                            "not be tolerated if the gang "
                                            "leader were to be informed."
                                            "\r");
                                        tell_user(usrnum);
#ifdef GCWINNT
                                        return(rc);
#endif
                                   }
#ifdef GCWINNT
                                   else if (remove_from_gang((int)tgt,
                                                   plr->gang)) {
#else
                                   else if (remove_from_gang((int)tgt,
                                                             plr->gang)) {
#endif
                                        /* out: tell him, then us */
                                        prf(ANSI_CLRLINE ANSI_LTBLUE);
                                        if (plr->flags&PF_LIEUTENANT) {
                                             prf("Lieutenant ");
                                        }
                                        else {
                                             prf("Gang leader ");
                                        }
                                        prf("%s has exiled you from %s.\r",
                                            plr->firstname,plr->gang);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE ANSI_LTBLUE);
                                        prf("You have removed %s from "
                                            "your gang.\r",
                                            get_user_name((int)tgt));
                                        tell_user(usrnum);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE ANSI_LTRED);
                                        prf("%s is not in your gang.\r",
                                            get_user_name((int)tgt));
                                        tell_user(usrnum);
                                   }
                              }
                              else if (usrnum == (int)tgt) {
                                   /* (sic) always true here */
                                   prf(ANSI_CLRLINE ANSI_LTRED);
                                   prf("Why would you uninvite yourself?\r");
                                   tell_user(usrnum);
                              }
                         }
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You must be the leader or lieutenant of your "
                             "gang to uninvite members!\r");
                         tell_user(usrnum);
                    }
                    /* done; the plain form below is skipped */
                    return(rc);
               }
          }
          /* UNINVITE {name}: find the player in the room */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                 &count,SRCH_USERS|SRCH_NOTSELF);
          if (type&FTT_MULTIPLE) {
               /* several fit: the "which one?" list is shown */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type == FTT_NONE) {
               tgt=find_any_action_target(plr->room,plr->map,margv[1],
                                          &type);
          }
          if (type != FTT_USER) {
               prf(ANSI_LTREDBLK);
               prf("Syntax: UNINVITE {user name}\r");
               tell_user(usrnum);
          }
          else if (usrnum != (int)tgt) {
               char found;           /* someone is still left in the group */
               int i;                                /* party slot counter */
#ifndef GCWINNT

#endif
               /* he stops following us, and leaves our group list */
               found=0;
               stop_following(usrnum,(int)tgt);
               for (i=0 ; i < NGROUP ; i++) {
                    if (plr->group[i] == (int)tgt) {
                         plr->group[i]=-1;
                    }
                    if (plr->group[i] != -1) {
                         found=1;
                    }
               }
               if (!found) {
                    /* group now empty */
                    plr->rank=0;
               }
               prf(ANSI_CLRLINE ANSI_RED);
               prf("%s has been removed from your followers.\r",
                   get_user_name((int)tgt));
               tell_user(usrnum);
          }
          else {
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("Why would you uninvite yourself?\r");
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The TRAIN command (CMD_TRAIN, called by handle_commands() in LJNCMDS at
4:0B85).

  * TRAIN on its own trains the player to his next level, when he has
    the experience (train_level() does the work and the talking).
  * TRAIN STATS, in a training shop (room type Shop, shop type
    Training) that teaches the player's class or any class, sends the
    player into the character editor to spend his character points on
    his stats.  The record is saved first; the other players are told
    he "just left the Realm" (unless he is invisible), and the result
    RC_NOPROMPT (2) tells the dispatcher that the player has left the
    game screen, so that no prompt follows.
    Stats may not be trained while an ability alters one of them (a
    potion or spell of Alter Intellect, Wisdom, Strength, Health,
    Agility or Charm), because the editor would make the change
    permanent.

Nothing can be trained in tournament mode.  Returns 0 when there is no
player record or the words after TRAIN are not understood (the
dispatcher then treats the line as not a command), RC_NOPROMPT when the
player went into the editor, and 1 otherwise.
*/
int EXPORT
cmd_train(                         /* TRAIN [STATS] command                */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result: 0, 1 or RC_NOPROMPT (above)  */
#ifdef GCWINNT
     struct room *rm=NULL;              /* the player's room                    */
#else
     struct room *rm;              /* the player's room                    */
#endif
     struct shop *shp;             /* the training shop in it              */

#ifdef GCWINNT
     rm=NULL;
#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (tournament == TOURN_ON) {
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("You may not do any training while in tournament mode!\r");
          tell_user(usrnum);
          return(1);
     }
     /* any action ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     if (margc == 2 && sameas(margv[1],"stats")) {
          /* TRAIN STATS: only in a training shop */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->type == ROOM_SHOP) {
               if (user_has_ability(ABL_INTELLECT,-1,plr)
                || user_has_ability(ABL_WISDOM,-1,plr)
                || user_has_ability(ABL_STRENGTH,-1,plr)
                || user_has_ability(ABL_HEALTH,-1,plr)
                || user_has_ability(ABL_AGILITY,-1,plr)
                || user_has_ability(ABL_CHARM,-1,plr)) {
                    /* a stat is changed by magic just now */
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Your stats are unnaturally altered!  You may "
                        "not train stats now.\r");
                    tell_user(usrnum);
               }
               else {
                    shp=get_shop_data(rm->shopnum);
                    if (shp != NULL && shp->type == SHOP_TRAINING) {
                         /* the trainer must teach our class (0 = any) */
                         if (shp->trainclass == 0
                          || shp->trainclass == plr->class) {
                              /*
                              Save the record, let the realm know the
                              player has gone (visible players only),
                              leave the game screen and open the
                              character editor.
                              */
                              save_player(usrnum);
#ifdef GCWINNT
                              if (!(usroff(usrnum)->flags&INVISB)) {
#else
                              if (!(user[usrnum].flags&INVISB)) {
#endif
                                   prf(ANSI_CLRLINE);
                                   prf("%s just left the Realm.\r",
                                       get_user_name(usrnum));
                                   tell_game(usrnum,PF_NOENTRYMSG,
                                             TELL_PROMPT,TELL_NOCOLOR);
                              }
                              end_screen_mode(usrnum);
                              edit_character_stats(0);
                              rc=RC_NOPROMPT;
                         }
                         else {
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("You may not train your stats here!\r");
                              tell_user(usrnum);
                         }
                    }
                    else {
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You may not train your stats here!\r");
                         tell_user(usrnum);
                    }
               }
          }
          else {
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("You may not train your stats here!\r");
               tell_user(usrnum);
          }
     }
     else if (margc == 1) {
          /* TRAIN alone: go up a level */
          train_level(usrnum);
     }
     else {
          /* something else after TRAIN: not ours */
          rc=0;
     }
     return(rc);
}

/*
The WHISPER command (CMD_WHISPER, called by handle_commands() in LJNCMDS
at 4:0C48): TELEPATH (whisper) sends a private message to another player
anywhere in the realm.  The player types either "/name message" or the
TELEPATH command followed by the name and the message (margv[1] is the
name, margv[2] the first word of the message).  The text sent is the
rest of the raw input line, which rstrin() restores from the parsed
words.

The message is refused when the sender has blocked telepaths himself, and
silently "not sent" when the target is not online, has used up his pages
for this period (pagecnt above pagemax), blocks telepaths, or has the
sender on his FORGET list.  A message that is delivered counts against
the target's page allowance.

Returns 0 for a missing player record, 1 otherwise (the command was
handled).
*/
int EXPORT
cmd_whisper(                       /* TELEPATH: private message to anyone  */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: the command was handled      */
     struct player *tplr;          /* the player addressed                 */
     int unum;                     /* his channel (user number)            */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* nothing after the command word or the "/" */
     if (margc == 1) {
          prf("You have to telepath something!\r");
#ifdef GCWINNT
          /* send whatever was said to the player */
          tell_user(usrnum);
#endif
     }
     else {
          /* find the target: "/name ..." or "TELEPATH name ..." */
          if (margv[0][0] == '/') {
               if (margv[0][1] == '\0') {
                    /* a "/" on its own, then the message */
                    prf("You have to specify a person to telepath to.\r");
                    tell_user(usrnum);
                    return(rc);
               }
               unum=get_user_number(margv[0]+1,0);
          }
          else {
               unum=get_user_number(margv[1],0);
          }
#ifndef GCWINNT

#endif
          /* -2: the name fits several players; stop without a word */
          if (unum == -2) {
               return(1);
          }
#ifndef GCWINNT

#endif
          /* a player who blocks telepaths may not send them either */
          if (plr->settings&PS_NOTELEPATH) {
               prf("You may not telepath while you are blocking "
                   "telepaths.\r");
               tell_user(usrnum);
               return(1);
          }
#ifndef GCWINNT

#endif
          if (unum >= 0 && unum < nterms && usrnum != unum) {
               /*
               The target is someone else who is online.  Deliver only
               when he still has pages left for this period, does not
               block telepaths and has not forgotten the sender.
               */
               tplr=get_player(unum);
               if (tplr != NULL && tplr->pagecnt <= tplr->pagemax
                && !(tplr->settings&PS_NOTELEPATH)
                && !is_user_forgotten(unum,usrnum)) {
                    tplr->pagecnt++;     /* one more page this period    */
#ifndef GCWINNT

#endif
                    /* put the input line back together, then build the */
                    /* message in the target's telepath colour          */
                    rstrin();
                    prf(ANSI_CLRLINE ANSI_FGGREEN);
                    if (input[0] == '/') {
                         prf("%s telepaths: %s%s\r",plr->firstname,
                             clrtbl[COL_TELEPATH][tplr->palette],margv[1]);
                    }
                    else if (margc > 2) {
                         prf("%s telepaths: %s%s\r",plr->firstname,
                             clrtbl[COL_TELEPATH][tplr->palette],margv[2]);
                    }
                    else {
                         /* a name but no message */
                         prf("What do you really mean?\r");
                         tell_user(usrnum);
                         return(rc);
                    }
#ifndef GCWINNT

#endif
                    /* send it to the target with his prompt, and confirm */
                    prf_prompt(unum);
                    tell_user(unum);
                    prf(ANSI_GREY);
                    prf("--- Telepath Sent to %s ---\r",tplr->firstname);
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    /* the sender is not told why */
                    prf(ANSI_GREY);
                    prf("--- Telepath Not Sent ---\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
          else if (usrnum == unum) {
               /* the name is the player's own */
               prf("Why are you telepathing to yourself?\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               /* nobody online by that name */
               prf("Cannot find user!\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
#ifndef GCWINNT
     /* send whatever was said to the player */
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The direct speech command (CMD_DIRECTMSG, called by handle_commands() in
LJNCMDS at 4:0FFE): ">name message", or the command word followed by the
name and the message, says something out loud to one player in the same
room.  The target hears "<sender> says (to you) ..." and everyone else
in the room hears "<sender> says (to <target>) ...", so unlike TELEPATH
it is not private.

The sender may not speak while muted (ST_MUTE).  The message is "not
sent" when the target is not in the same room or is hidden there.  Like
a telepath, a delivered message counts against the target's page
allowance for this period (pagecnt), but the allowance is not checked
here.

Returns 0 for a missing player record, 1 otherwise.
*/
int EXPORT
cmd_direct_message(                /* say something to one player in room  */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: the command was handled      */
     struct player *tplr;          /* the player addressed                 */
     int unum;                     /* his channel (user number)            */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* nothing after the command word or the ">" */
     if (margc == 1) {
          prf("You have to direct something!\r");
#ifdef GCWINNT
          /* send whatever was said to the player */
          tell_user(usrnum);
#endif
     }
     else {
          /* find the target: ">name ..." or "<command> name ..." */
          if (margv[0][0] == '>') {
               if (margv[0][1] == '\0') {
                    /* a ">" on its own, then the message */
                    prf("You have to specify a person to direct to.\r");
                    tell_user(usrnum);
                    return(rc);
               }
               unum=get_user_number(margv[0]+1,0);
          }
          else {
               unum=get_user_number(margv[1],0);
          }
#ifndef GCWINNT

#endif
          /* -2: the name fits several players; stop without a word */
          if (unum == -2) {
               return(1);
          }
#ifndef GCWINNT

#endif
          if (unum >= 0 && unum < nterms && usrnum != unum) {
               /* a muted player cannot speak */
               if (plr->status&ST_MUTE) {
                    prf(ANSI_CLRLINE ANSI_GREEN);
                    prf("You may not direct any messages right now.\r");
                    tell_user(usrnum);
                    return(1);
               }
#ifndef GCWINNT

#endif
               /* the target must be in the same room and not hidden */
               tplr=get_player(unum);
               if (tplr != NULL && tplr->room == plr->room
                && tplr->map == plr->map && !tplr->hidden) {
                    tplr->pagecnt++;     /* one more page this period    */
#ifndef GCWINNT

#endif
                    /* put the input line back together; the message is */
                    /* the rest of the line after the name              */
                    rstrin();
                    prf(ANSI_CLRLINE ANSI_GREEN);
                    if (input[0] == '>') {
                         /* to the target, then to the rest of the room */
                         prf("%s says (to you) \"%s\"\r",plr->firstname,
                             margv[1]);
                         prf_prompt(unum);
                         tell_user(unum);
                         prf(ANSI_CLRLINE ANSI_GREEN);
                         prf("%s says (to %s) \"%s\"\r",plr->firstname,
                             tplr->firstname,margv[1]);
                    }
                    else if (margc > 2) {
                         /* the same, when the command word was typed */
                         prf("%s says (to you) \"%s\"\r",plr->firstname,
                             margv[2]);
                         prf_prompt(unum);
                         tell_user(unum);
                         prf(ANSI_CLRLINE ANSI_GREEN);
                         prf("%s says (to %s) \"%s\"\r",plr->firstname,
                             tplr->firstname,margv[2]);
                    }
                    else {
                         /* a name but no message */
                         prf("What do you really mean?\r");
                         tell_user(usrnum);
                         return(rc);
                    }
#ifndef GCWINNT

#endif
                    /* everyone in the room but the two of them hears it */
                    tell_room(plr->map,plr->room,usrnum,unum,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                    /* confirm to the sender */
                    prf(ANSI_GREY);
                    prf("--- Message Directed to %s ---\r",tplr->firstname);
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    prf(ANSI_GREY);
                    prf("--- Message Not Sent ---\r");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
          else if (usrnum == unum) {
               /* the name is the player's own */
               prf("Why are you directing messages to yourself?\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               /* nobody online by that name */
               prf("Cannot find user!\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
#ifndef GCWINNT
     /* send whatever was said to the player */
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The LOCK command (CMD_LOCK, called by handle_commands() in LJNCMDS at
4:0C59): LOCK {direction} locks a closed door, gate or key exit in the
given direction.  Doors and gates keep their state in exitpar1s, key
exits in exitpar2s; 0 means open, 1 closed and 2 locked (LOCK_OPEN,
LOCK_CLOSED, LOCK_LOCKED; inferred from cmd_open() and
background_update_exits()).  Doors and gates can be locked only when
their exitpar2s is 0 or less (what a positive value means is not
established here).  The exit on the other side of the doorway, found
through revdir[], is locked as well when it leads back here and is of
the same type, so both rooms agree.  Both room records are marked as
changed so that the cache saves them.

Locking is not allowed in combat (in autocombat, being attacked by
players or monsters, or with a monster that could attack).  Trying to
lock stops resting, meditating, sneaking and hiding, and costs a short
command delay; a successful lock costs a second delay.

Returns 0 for a missing player record, 1 otherwise.
*/
int EXPORT
cmd_lock(                          /* LOCK: lock a door, gate or key exit  */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: the command was handled      */
     int found;                    /* parse_command(): a command matched   */
     int dir;                      /* direction to lock (DIR_)             */
     long roomnum;                 /* the player's room number             */
     struct room *rm;              /* the player's room                    */
     struct room *orm;             /* the room on the other side           */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* any command ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     /* not while fighting, or while a monster here could attack */
     if (is_inside_autocombat(usrnum) || is_being_attacked(usrnum)
      || plr->attackers > 0 || monster_could_attack(-1,plr)) {
          prf("You may not lock doors or gates while attacking or being "
              "attacked!\r");
#ifdef GCWINNT
          /* send whatever was said to the player */
          tell_user(usrnum);
#endif
     }
     else if (margc == 1) {
          /* LOCK on its own */
          prf(ANSI_LTREDBLK);
          prf("Syntax: LOCK {Direction}\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          /* the second word must be a direction (command codes 0..9) */
          found=parse_command(&dir,margv[1]);
#ifdef GCWINNT
          if (found) {
               if (dir < NDIRS) {
                    roomnum=plr->room;
                    rm=get_room_data(roomnum,plr->map);
                    if (rm->exits[dir] != 0) {
                         /* there is an exit that way; the attempt gives the */
                         /* player away and costs him a moment               */
                         plr->status&=~ST_SNEAKING;
                         plr->hidden=0;
                         add_delay(usrnum,1);
                         if (rm->exittypes[dir] == EXIT_DOOR
                          && rm->exitpar2s[dir] <= 0) {
                              /* a door: lock it if it is closed */
                              if (rm->exitpar1s[dir] == LOCK_CLOSED) {
                                   rm->exitpar1s[dir]=LOCK_LOCKED;
                                   rm->changed=1;
                                   /* and the same door seen from the far side */
                                   orm=get_room_data(rm->exits[dir],rm->mapnum);
                                   if (orm != NULL
                                    && orm->exits[revdir[dir]] == rm->roomnum
                                    && orm->exittypes[revdir[dir]] == EXIT_DOOR) {
                                        orm->changed=1;
                                        orm->exitpar1s[revdir[dir]]=LOCK_LOCKED;
                                   }
                                   /* report it; locking takes another moment */
                                   prf("The door is now locked.\r");
                                   tell_user(usrnum);
                                   add_delay(usrnum,1);
#else
          if (found && dir < NDIRS) {
               roomnum=plr->room;
               rm=get_room_data(roomnum,plr->map);
               if (rm->exits[dir] != 0) {
                    /* there is an exit that way; the attempt gives the */
                    /* player away and costs him a moment               */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;
                    add_delay(usrnum,1);

                    if (rm->exittypes[dir] == EXIT_DOOR
                     && rm->exitpar2s[dir] <= 0) {
                         /* a door: lock it if it is closed */
                         if (rm->exitpar1s[dir] == LOCK_CLOSED) {
                              rm->exitpar1s[dir]=LOCK_LOCKED;
                              rm->changed=1;

                              /* and the same door seen from the far side */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum
                               && orm->exittypes[revdir[dir]] == EXIT_DOOR) {
                                   orm->changed=1;
                                   orm->exitpar1s[revdir[dir]]=LOCK_LOCKED;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   /* open (or already locked) */
                                   prf("You must close the door before you may lock "
                                       "it.\r");
                                   tell_user(usrnum);
                              }
                         }
                         else if (rm->exittypes[dir] == EXIT_GATE
                     && rm->exitpar2s[dir] <= 0) {
                              /* a gate: the same, with gate messages */
                              if (rm->exitpar1s[dir] == LOCK_CLOSED) {
                                   rm->exitpar1s[dir]=LOCK_LOCKED;
                                   rm->changed=1;
                                   /* and the same gate seen from the far side */
                                   orm=get_room_data(rm->exits[dir],rm->mapnum);
                                   if (orm != NULL
                                    && orm->exits[revdir[dir]] == rm->roomnum
                                    && orm->exittypes[revdir[dir]] == EXIT_GATE) {
                                        orm->changed=1;
                                        orm->exitpar1s[revdir[dir]]=LOCK_LOCKED;
                                   }
                                   /* report it; locking takes another moment */
                                   prf("The gate is now locked.\r");
                                   tell_user(usrnum);
                                   add_delay(usrnum,1);
                              }
                              else {
                                   /* open (or already locked) */
                                   prf("You must close the gate before you may lock "
                                       "it.\r");
                                   tell_user(usrnum);
                              }
                         }
                         else if (rm->exittypes[dir] == EXIT_KEY) {
                              /* a key exit keeps its state in exitpar2s */
                              if (rm->exitpar2s[dir] == LOCK_CLOSED) {
                                   rm->exitpar2s[dir]=LOCK_LOCKED;
                                   rm->changed=1;
                                   /* and the same exit from the far side */
                                   orm=get_room_data(rm->exits[dir],rm->mapnum);
                                   if (orm != NULL
                                    && orm->exits[revdir[dir]] == rm->roomnum
                                    && orm->exittypes[revdir[dir]] == EXIT_KEY) {
                                        orm->changed=1;
                                        orm->exitpar2s[revdir[dir]]=LOCK_LOCKED;
                                   }
                                   /* report it; locking takes another moment */
                                   prf("The door is now locked.\r");
                                   tell_user(usrnum);
                                   add_delay(usrnum,1);
                              }
                              else {
                                   /* open (or already locked) */
                                   prf("You must close the door before you may lock "
                                       "it.\r");
                                   tell_user(usrnum);
                              }
                         }
                         else {
                              /* any other kind of exit has nothing to lock */
                              prf(ANSI_CLRLINE);
                              prf("There is no benefit to locking in that "
                                  "direction.\r");
#else
                              /* report it; locking takes another moment */
                              prf("The door is now locked.\r");
#endif
                              tell_user(usrnum);
#ifndef GCWINNT
                              add_delay(usrnum,1);
                              return(rc);
#endif
                         }
#ifndef GCWINNT
                         /* open (or already locked) */
                         prf("You must close the door before you may lock "
                             "it.\r");
                    }
                    else if (rm->exittypes[dir] == EXIT_GATE
                          && rm->exitpar2s[dir] <= 0) {
                         /* a gate: the same, with gate messages */
                         if (rm->exitpar1s[dir] == LOCK_CLOSED) {
                              rm->exitpar1s[dir]=LOCK_LOCKED;
                              rm->changed=1;

                              /* and the same gate seen from the far side */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum
                               && orm->exittypes[revdir[dir]] == EXIT_GATE) {
                                   orm->changed=1;
                                   orm->exitpar1s[revdir[dir]]=LOCK_LOCKED;
                              }
                              /* report it; locking takes another moment */
                              prf("The gate is now locked.\r");
                              tell_user(usrnum);
                              add_delay(usrnum,1);
                              return(rc);
                         }
                         /* open (or already locked) */
                         prf("You must close the gate before you may lock "
                             "it.\r");
                    }
                    else if (rm->exittypes[dir] == EXIT_KEY) {
                         /* a key exit keeps its state in exitpar2s */
                         if (rm->exitpar2s[dir] == LOCK_CLOSED) {
                              rm->exitpar2s[dir]=LOCK_LOCKED;
                              rm->changed=1;

                              /* and the same exit from the far side */
                              orm=get_room_data(rm->exits[dir],rm->mapnum);
                              if (orm != NULL
                               && orm->exits[revdir[dir]] == rm->roomnum
                               && orm->exittypes[revdir[dir]] == EXIT_KEY) {
                                   orm->changed=1;
                                   orm->exitpar2s[revdir[dir]]=LOCK_LOCKED;
                              }
                              /* report it; locking takes another moment */
                              prf("The door is now locked.\r");
                              tell_user(usrnum);
                              add_delay(usrnum,1);
                              return(rc);
                         }
                         /* open (or already locked) */
                         prf("You must close the door before you may lock "
                             "it.\r");
#endif
                    }
                    else {
#ifdef GCWINNT
                         /* no exit that way */
                         prf(ANSI_LTREDBLK);
                         if (dir == DIR_UP) {
                              prf("There are no exits upwards!\r");
                         }
                         else if (dir == DIR_DOWN) {
                              prf("There are no exits downwards!\r");
                         }
                         else {
                              prf("There are no exits to the %s!\r",dirnames[dir]);
                         }
                         tell_user(usrnum);
#else
                         /* any other kind of exit has nothing to lock */
                         prf(ANSI_CLRLINE);
                         prf("There is no benefit to locking in that "
                             "direction.\r");
#endif
                    }
#ifdef GCWINNT
                    return(rc);
#endif
               }
               else {
#ifndef GCWINNT
                    /* no exit that way */
#endif
                    prf(ANSI_LTREDBLK);
#ifdef GCWINNT
                    prf("Syntax: LOCK {direction}\r");
                    tell_user(usrnum);
#else
                    if (dir == DIR_UP) {
                         prf("There are no exits upwards!\r");
                    }
                    else if (dir == DIR_DOWN) {
                         prf("There are no exits downwards!\r");
                    }
                    else {
                         prf("There are no exits to the %s!\r",dirnames[dir]);
                    }
#endif
               }
          }
          else {
               /* the word after LOCK is not a direction */
               prf(ANSI_LTREDBLK);
               prf("Syntax: LOCK {direction}\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
     }
#ifndef GCWINNT
     /* send whatever was said to the player */
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The MAP command (CMD_MAP, called by handle_commands() in LJNCMDS at
4:0297): MAP shows the ANSI map file the map maker attached to the
current room (room.mapfile).  The file is sent line by line, each line
flushed to the player at once, up to 500 lines.  When the room has no
map file, the player is told so; when the file named cannot be opened,
the player just gets an empty line.

Returns 0 for a missing player record, 1 otherwise.
*/
int EXPORT
cmd_map(                           /* MAP: show the room's map file        */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: the command was handled      */
     struct room *rm;              /* the player's room                    */
     int cnt;                      /* lines read so far (at most 500)      */
     FILE *fp;                     /* the map file                         */

     rc=1;
     cnt=0;
     if (plr == NULL) {
          return(0);
     }

     /* does the room name a map file? */
     rm=get_room_data(plr->room,plr->map);
     if (rm != NULL && rm->mapfile[0] != '\0') {
          /* send the file a line at a time through the shared buffer */
          fp=fopen(rm->mapfile,"rt");
          prf(ANSI_CLRLINE);
          if (fp != NULL) {
               while (!feof(fp) && cnt < MAPMAXLINES) {
                    cnt++;
                    /* one line (at most 499 characters) to the player */
                    if (fgets(recbuf,MAPLINEBUF,fp) != NULL) {
                         prf(recbuf);
                         tell_user(usrnum);
                    }
               }
               fclose(fp);
          }
          /* an empty line after the map (or instead of it) */
          prf("\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          /* no map file was set for this room */
          prf("%sThere is no map available for this room.\r",ANSI_LTREDBLK);
#ifdef GCWINNT
               tell_user(usrnum);
          }
#else
     }
     /* send whatever was said to the player */
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The CREATE command (CMD_CREATE, called by handle_commands() in LJNCMDS
at 4:0CF6): CREATE GANG {name} (also CREATE GUILD) founds a new gang
with the player as its leader.  The player needs at least 100,000
experience (GANG_MINEXP) (or any experience in the billions part) and
must not already be in a gang.  The name is the rest of the input line
(rstrin() restores it from the parsed words): at most 19 characters, not
"None", and only printable characters (space to '~').  The gang record's
key is the name in upper case, so names that differ only in case are
taken to be the same gang *(inferred)*.

The new WCCGANGS record is built in the shared record buffer recbuf:
name, upper-case key, leader, founding date, one member, no experience
and no flags.  When the insert succeeds the player's gang field is set.

CREATE ROOM {direction} was evidently planned for owned rooms (RF_OWNED):
the code checks the direction, the room's owner and the exit, but does
nothing with the result, and always just shows the gang house lease
message.

Any other CREATE ends quietly (returns 1 without output); CREATE with
fewer than two words returns 0, so the dispatcher treats the input as
unknown.
*/
int EXPORT
cmd_create(                        /* CREATE GANG / CREATE ROOM            */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: 1 handled, 0 not understood  */
     int found;                    /* parse_command(): a command matched   */
     int dir;                      /* CREATE ROOM: direction (DIR_)        */
     struct room *rm;              /* CREATE ROOM: the player's room       */
     struct gang *gng;             /* the gang record                      */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* CREATE needs at least two more words */
     if (margc < 3) {
          rc=0;
     }
     else if (sameas(margv[1],"gang") || sameas(margv[1],"guild")) {
          /* only players with some experience may found a gang */
          if (plr->exprem < GANG_MINEXP && plr->expbil == 0) {
#ifdef GCWINNT
               prf("You are not experienced enough to start your own "
                              "gang!\r");
                              tell_user(usrnum);
                              return(rc);
#else
               prf("You are not experienced enough to start your own "
                   "gang!\r");
#endif
          }
          else if (plr->gang[0] != '\0') {
               prf("You are already in one gang.  You cannot create "
                   "another one.\r");
#ifdef GCWINNT
               tell_user(usrnum);
               return(rc);
#endif
          }
          else {
               /*
               These two are declared in this block, not at the top of
               the function: that is what puts them below the compiler's
               own temporary in the stack frame, as in the original.
               */
               int i;                              /* position in the name */
               char name[GANGNAMELEN+1];   /* the name in upper case (key) */
#ifndef GCWINNT

#endif
               /* the name is everything after CREATE GANG */
               rstrin();
               if (strlen(margv[2]) > GANGNAMELEN) {
                    prf("The name you have chosen is too long: %s\r",
                        margv[2]);
                    tell_user(usrnum);
#ifndef GCWINNT
                    return(rc);
#endif
               }
#ifdef GCWINNT
               else {
                    if (sameas(margv[2],"None")) {
                         /* "None" is what the game shows for no gang */
                         prf("You may not use 'None' as a gang name.\r");
#else
               if (sameas(margv[2],"None")) {
                    /* "None" is what the game shows for no gang */
                    prf("You may not use 'None' as a gang name.\r");
                    tell_user(usrnum);
                    return(rc);
               }

               /* build the upper-case key; every character printable */
               strcpy(name,margv[2]);
               for (i=0 ; i < GANGNAMELEN+1 && name[i] != '\0' ; i++) {
                    name[i]=toupper(name[i]);
                    if (name[i] > '~' || name[i] < ' ') {
                         prf("You have specified an invalid character in "
                             "your gang name.\r");
#endif
                         tell_user(usrnum);
#ifdef GCWINNT
                    }
                    else {
                         /* build the upper-case key; every character printable */
                         strcpy(name,margv[2]);
                         for (i=0 ; i < GANGNAMELEN+1 && name[i] != '\0' ; i++) {
                              name[i]=toupper(name[i]);
                              if (name[i] > '~' || name[i] < ' ') {
                                   prf("You have specified an invalid character in "
                                       "your gang name.\r");
                                   tell_user(usrnum);
                                   return(rc);
                              }
                         }
                         /* the name must not belong to an existing gang */
                         gng=get_gang_data(name);
                         if (gng != NULL) {
                              prf("The name you have chosen is already being used!\r");
                              if (!(gng->flags&GF_DISBANDED)) {
                                   prf("%s is the leader of %s.\r",gng->leader,
                                       gng->name);
                              }
                              tell_user(usrnum);
                         }
                         else {
                              /* build the new gang's record in the shared buffer */
                              gng=(struct gang *)recbuf;
                              setmem(gng,sizeof(struct gang),0);
                              strcpy(gng->key,name);
                              strcpy(gng->name,margv[2]);
                              gng->exp=0L;
                              strcpy(gng->leader,plr->firstname);
                              gng->created=today();
                              gng->sparenum=0;
                              gng->members=1;     /* the founder                       */
                              gng->flags=0L;
                              /* insert it; a duplicate key means the gang exists */
                              dfaSetBlk(gangbb);
                              if (dfaInsertDup(gng)) {
                                   strcpy(plr->gang,margv[2]);
                                   prf("Gang created.\r");
                              }
                              else {
                                   prf("Gang already exists?  Not created.\r");
                              }
                              dfaRstBlk();
                              tell_user(usrnum);
                         }
#else
                         return(rc);
#endif
                    }
               }
#ifndef GCWINNT

               /* the name must not belong to an existing gang */
               gng=get_gang_data(name);
               if (gng != NULL) {
                    prf("The name you have chosen is already being used!\r");
                    if (!(gng->flags&GF_DISBANDED)) {
                         prf("%s is the leader of %s.\r",gng->leader,
                             gng->name);
                    }
                    tell_user(usrnum);
                    return(rc);
               }

               /* build the new gang's record in the shared buffer */
               gng=(struct gang *)recbuf;
               setmem(gng,sizeof(struct gang),0);
               strcpy(gng->key,name);
               strcpy(gng->name,margv[2]);
               gng->exp=0L;
               strcpy(gng->leader,plr->firstname);
               gng->created=today();
               gng->unk_0x04C=0;
               gng->members=1;     /* the founder                       */
               gng->flags=0L;

               /* insert it; a duplicate key means the gang exists */
               setbtv(gangbb);
               if (dinsbtv(gng)) {
                    strcpy(plr->gang,margv[2]);
                    prf("Gang created.\r");
               }
               else {
                    prf("Gang already exists?  Not created.\r");
               }
               rstbtv();
#endif
          }
#ifndef GCWINNT
          tell_user(usrnum);
#endif
     }
     else if (sameas(margv[1],"room")) {
          /*
          CREATE ROOM {direction}: the checks for an owned room are made
          but their result is not used (an unfinished feature); the
          player always gets the gang house message.
          */
          found=parse_command(&dir,margv[2]);
#ifdef GCWINNT
          if (found != 0 && dir < NDIRS) {
#else
          if (found && dir < NDIRS) {
#endif
               rm=get_room_data(plr->room,plr->map);
#ifdef GCWINNT
               if (rm != NULL && (rm->flags&RF_OWNED)) {
                    if (sameas(rm->owner,plr->userid)) {
                         if (rm->exits[dir] == 0) {
                              prf(ANSI_NORMAL);
                              prf("If you are a gang leader you may lease a Gang House.\r");
                              tell_user(usrnum);
                         }
                         else {
                              prf(ANSI_NORMAL);
                              prf("If you are a gang leader you may lease a Gang House.\r");
                              tell_user(usrnum);
                         }
                    }
                    else {
                         prf(ANSI_NORMAL);
                         prf("If you are a gang leader you may lease a Gang House.\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    prf(ANSI_NORMAL);
                    prf("If you are a gang leader you may lease a Gang House.\r");
                    tell_user(usrnum);
#else
               if (rm != NULL && (rm->flags&RF_OWNED)
                && sameas(rm->owner,plr->userid) && rm->exits[dir] != 0) {
#endif
               }
          }
#ifdef GCWINNT
          else {
               prf(ANSI_NORMAL);
               prf("If you are a gang leader you may lease a Gang House.\r");
               tell_user(usrnum);
          }
#else
          prf(ANSI_NORMAL);
          prf("If you are a gang leader you may lease a Gang House.\r");
          tell_user(usrnum);
#endif
     }
     return(rc);
}

/*
The AID command (CMD_AID, called by handle_commands() in LJNCMDS at
4:0AA8): AID {user name} helps a player in the same room who has fallen
(hit points at 0 or below).  The fallen player is marked as aided
(player.aided), which lets his wounds start healing *(inferred from the
message; the flag is read by LJNBKGND at seg6:1B44 and seg6:1BD8 and by
LJNDISP at seg11:4B0E)*.  Both players are told.  Aiding someone who is
not down only gets "is in no need of assistance".

Like most actions it ends resting, meditation, sneaking and hiding.
Returns 0 for a missing player record, 1 otherwise.
*/
int EXPORT
cmd_aid(                           /* AID: help a fallen player            */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: the command was handled      */
     long tgt;                     /* channel of the player named          */
     int type;                     /* what the name matched (FTT_)         */
     struct player *tplr;          /* the player to be aided               */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* any action ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     if (margc == 1) {
          prf(ANSI_LTREDBLK);
          prf("Syntax: AID {user name}\r");
#ifdef GCWINNT
          /* send whatever was said to the player */
          tell_user(usrnum);
#endif
     }
     else {
          /* a visible act: no longer sneaking or hidden */
          plr->status&=~ST_SNEAKING;
          plr->hidden=0;
#ifndef GCWINNT

#endif
          /* look for another player of that name in the room */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                 &count,SRCH_USERS|SRCH_NOTSELF);
          if (type&FTT_MULTIPLE) {
               /* several players fit the name: keep the "which one?" */
               /* list that was shown, and stop here                  */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type != FTT_USER) {
               /* no player of that name here */
               prf(ANSI_LTREDBLK);
               prf("Syntax: AID {user name}\r");
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else {
               tplr=get_player((int)tgt);
               if (tplr != NULL && tplr->hp <= 0) {
                    /* the player is down: mark him as aided */
                    tplr->aided=1;
                    prf(ANSI_CLRLINE);
                    prf("You have aided %s, %s wounds are now healing.\r",
                        tplr->firstname,get_possessive_pronoun((int)tgt));
                    tell_user(usrnum);
#ifndef GCWINNT

#endif
                    /* and tell him who helped */
                    prf(ANSI_CLRLINE);
                    prf("%s has aided you.\r",plr->firstname);
                    prf_prompt((int)tgt);
                    tell_user((int)tgt);
#ifndef GCWINNT
                    return(rc);
#endif
               }
#ifdef GCWINNT
               else {
                    /* still standing (or not found): nothing to do */
                    prf(ANSI_CLRLINE);
                    prf("%s is in no need of assistance.\r",
                        tplr != NULL ? tplr->firstname : margv[1]);
                    tell_user(usrnum);
               }
#else
               /* still standing (or not found): nothing to do */
               prf(ANSI_CLRLINE);
               prf("%s is in no need of assistance.\r",
                   tplr != NULL ? tplr->firstname : margv[1]);
#endif
          }
     }
#ifndef GCWINNT
     /* send whatever was said to the player */
     tell_user(usrnum);
#endif
     return(rc);
}

/*
The ASK command (CMD_ASK, called by handle_commands() in LJNCMDS at
4:0C8C): ASK {monster} [{question}] asks a monster in the room about
something. The answer comes from ask_monster_a_question() (the monster's
question and answer texts); with no question word it is asked with NULL.

When the name is missing or matches no monster, the command returns 0,
so the dispatcher handles the input as something else (unknown command
or a social action).
*/
int EXPORT
cmd_ask(                           /* ASK: ask a monster a question        */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: 1 handled, 0 not understood  */
     long tgt;                     /* the monster named                    */
     int type;                     /* what the name matched (FTT_)         */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc >= 2) {
          /* look for a monster of that name in the room */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                 &count,SRCH_MONSTERS);
          if (type&FTT_MULTIPLE) {
               /* several monsters fit: keep the "which one?" list */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type == FTT_NONE) {
               rc=0;
          }
          else if (type == FTT_MONSTER) {
               /* the question is the rest of the line, if there is one */
               rstrin();
               if (margc == 2) {
                    ask_monster_a_question(tgt,NULL);
               }
               else {
                    ask_monster_a_question(tgt,margv[2]);
               }
          }
          else {
               rc=0;
          }
     }
     else {
          rc=0;
     }
     return(rc);
}

/*
The GREET command (CMD_GREET, called by handle_commands() in LJNCMDS at
4:0C9D): GREET {monster} greets a monster in the room.  This is ASK
without a question: ask_monster_a_question() is called with NULL, so the
monster answers with whatever it says when spoken to without a topic
*(inferred)*.

When the name is missing or matches no monster, the command returns 0,
so the dispatcher handles the input as something else (for example the
social action "greet").
*/
int EXPORT
cmd_greet(                         /* GREET: greet a monster               */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: 1 handled, 0 not understood  */
     long tgt;                     /* the monster named                    */
     int type;                     /* what the name matched (FTT_)         */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc >= 2) {
          /* look for a monster of that name in the room */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                 &count,SRCH_MONSTERS);
          if (type&FTT_MULTIPLE) {
               /* several monsters fit: keep the "which one?" list */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type == FTT_NONE) {
               rc=0;
          }
          else if (type == FTT_MONSTER) {
               ask_monster_a_question(tgt,NULL);
          }
          else {
               rc=0;
          }
     }
     else {
          rc=0;
     }
     return(rc);
}

/*
The FORGIVE command (CMD_FORGIVE, called by handle_commands() in LJNCMDS
at 4:0D07): FORGIVE {user name}, the player forgives another player in
the room who attacked him.  attempt_to_forgive() (LJNEVIL) looks for the
evil-point timer that the attack started; when there is one, it is
cancelled and the evil points it charged are taken off the attacker
again.  The attacker is told that the gods have forgiven him; otherwise
the player learns that the gods refuse (there was nothing to forgive).

When the name is missing, or names something that is not a player, the
command returns 0, so the dispatcher handles the input as something
else.
*/
int EXPORT
cmd_forgive(                       /* FORGIVE: forgive an attacker         */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: 1 handled, 0 not understood  */
     long tgt;                     /* channel of the player named          */
     int type;                     /* what the name matched (FTT_)         */
     int extra;                    /* find_action_target() detail (unused) */
     int count;                    /* find_action_target() count (unused)  */
     int forgiven;                 /* attempt_to_forgive() result          */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc >= 2) {
          /* look for another player of that name in the room */
          rstrin();
          tgt=find_action_target(plr->room,plr->map,margv[1],&type,&extra,
                                 &count,SRCH_USERS|SRCH_NOTSELF);
          if (type&FTT_MULTIPLE) {
               /* several players fit: keep the "which one?" list */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
          if (type == FTT_NONE) {
               prf(ANSI_LTREDBLK);
               prf("You do not see %s here!\r",margv[1]);
               tell_user(usrnum);
          }
          else if (type == FTT_USER) {
               /* the named player is the attacker, we are the victim */
               forgiven=attempt_to_forgive((int)tgt,usrnum);
               if (forgiven == 1) {
                    /* a timer was cancelled: tell both players */
                    prf("The gods have forgiven you for your action.\r");
                    prf_prompt((int)tgt);
                    tell_user((int)tgt);
                    prf("The gods have forgiven %s for %s action.\r",
                        get_object_pronoun((int)tgt),
                        get_possessive_pronoun((int)tgt));
                    tell_user(usrnum);
               }
               else if (forgiven == 0) {
                    /* he has not attacked us (no timer is running) */
                    prf("The gods refuse to forgive %s for %s actions.\r",
                        get_object_pronoun((int)tgt),
                        get_possessive_pronoun((int)tgt));
                    tell_user(usrnum);
               }
          }
          else {
               rc=0;
          }
     }
     else {
          rc=0;
     }
     return(rc);
}

/*
The gang talk command (CMD_BROADGANG, called by handle_commands() in
LJNCMDS at 4:0C6A): "'message" or "-message" (or the command word
followed by the message) sends a line to every member of the player's
gang who is online (tell_gang() in LJNTELL); the rest of the input line
is restored with rstrin() first.  The command word on its own lists the
gang's members instead: only those online when the player has chosen
that view (PF_GANGONLINE), all of them otherwise.

Players who are not in a gang are told so.  Returns 0 for a missing
player record, 2 (RC_NOPROMPT) after a member list (the list takes care
of the prompt, so execute_input() shows none), 1 otherwise.
*/
int EXPORT
cmd_broadgang(                     /* talk to the gang, or list members    */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: 1 prompt, 2 no prompt        */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc > 1 && plr->gang[0] != '\0') {
          /* a message: everything after the prefix or command word */
          rstrin();
          prf(ANSI_CLRLINE ANSI_GREEN);
          if (margv[0][0] == '\'' || margv[0][0] == '-') {
               /* "'message": the text starts right after the prefix */
               prf("%s gangpaths: %s%s\r",get_user_name(usrnum),ANSI_BROWN,
                   margv[0]+1);
          }
          else {
               /* command word, then the message */
               prf("%s gangpaths: %s%s\r",get_user_name(usrnum),ANSI_BROWN,
                   margv[1]);
          }
          /* deliver the line to the gang's members who are online */
          tell_gang(plr->gang,usrnum);
     }
     else if (margc == 1 && plr->gang[0] != '\0') {
          /* no message: list the gang's members */
          rc=RC_NOPROMPT;
          if (plr->flags&PF_GANGONLINE) {
               display_online_gang_members(plr->gang,usrnum);
          }
          else {
               display_gang_members(plr->gang,usrnum);
          }
     }
     else {
          /* no gang to talk to or to list */
          prf(ANSI_CLRLINE);
          prf("You are not in a gang at the present!\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
The DISBAND command (CMD_DISBAND, called by handle_commands() in LJNCMDS
at 4:0C7B): DISBAND GANG or DISBAND PARTY.

DISBAND GANG: only the gang's leader may break the gang up.  The leader
is asked "Are you sure ...?" and the user's input state is set to
SUBST_DISBAND, so the answer is handled by the input state machine
(ljngame_sttrou) on the next line; the return value 2 keeps the prompt
from being shown after the question.  When the player's gang record
cannot be found, the problem is logged as an internal error and the
player's gang name is cleared, so he is no longer in any gang.

DISBAND PARTY: every player following this one stops following him
(stop_following() with -1 for "all followers").

Returns 0 for a missing player record, 2 after the gang question, 1
otherwise.
*/
int EXPORT
cmd_disband(                       /* DISBAND GANG / DISBAND PARTY         */
struct player *plr,                /*   the player who typed the command   */
int cmd)                           /*   command code (not used)            */
{
     int rc;                       /* result: 1 prompt, 2 no prompt        */
     struct gang *gng;             /* the player's gang                    */
#ifdef GCWINNT
     plr=plr;
#else

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc == 2) {
          if (sameas(margv[1],"gang")) {
               if (plr->gang[0] != '\0') {
                    /* only the leader named in the gang record may */
                    gng=get_gang_data(plr->gang);
                    if (gng != NULL) {
                         if (sameas(plr->firstname,gng->leader)) {
                              /* ask first; the answer comes as new input */
                              prf("Are you sure you want to disband %s? ",
                                  gng->name);
                              tell_user(usrnum);
                              usrptr->substt=SUBST_DISBAND;
                              rc=RC_NOPROMPT;
                         }
                         else {
                              /* an ordinary member */
                              prf("You are not the leader of the gang; You "
                                  "may not disband it!\r");
                              tell_user(usrnum);
                         }
                    }
                    else {
                         /* the gang record is gone: forget the gang */
                         internal_error("cant find gang",usrnum);
                         setmem(plr->gang,sizeof(plr->gang),0);
                    }
               }
               else {
                    /* no gang to disband */
                    prf("You are not in a gang!\r");
                    tell_user(usrnum);
               }
#ifdef GCWINNT
               return(rc);
#endif
          }
          else if (sameas(margv[1],"party")) {
               /* all of this player's followers stop following him */
               stop_following(usrnum,-1);
#ifdef GCWINNT
               return(rc);
#else
          }
          else {
               /* neither GANG nor PARTY */
               prf(ANSI_CLRLINE ANSI_LTRED);
               prf("Syntax: DISBAND {Party/Gang}\r");
               tell_user(usrnum);
#endif
          }
     }
#ifdef GCWINNT
     prf(ANSI_CLRLINE ANSI_LTRED);
     prf("Syntax: DISBAND {Party/Gang}\r");
     tell_user(usrnum);
#else
     else {
          /* DISBAND needs exactly one word after it */
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("Syntax: DISBAND {Party/Gang}\r");
          tell_user(usrnum);
     }
#endif
     return(rc);
}

/*
The TOPTEN command (CMD_TOPTEN, called by handle_commands() in LJNCMDS
at 4:06CD): shows the list of the best players, or of the best gangs.

     TOPTEN               the top 10 players
     TOPTEN {n}           the top n players (at most maxtop, the MAXTOP
                          option, unless the player is a sysop)
     TOPTEN {class}       the top players of one class
     TOPTEN GANGS         the top 10 gangs
     TOPTEN GANGS {n}     the top n gangs (either word order works)

The players' list itself is kept in topten[] and shown by the LJNDISP
routine display_topten(); the LJNBUFF routine display_top_gangs() shows
the gangs.  A class filter is passed to display_topten() through the channel's
ustate[] entry: topclass holds the class number (0 = all classes) and
toprank the rank to print first.  The filter is cleared on every call,
and a class name is looked up in the class file (WCCCLASS) only when
the command has exactly one argument.

Returns 2 when a players' list was started, which tells the input
handler (execute_input(), LJNPEND) not to show the prompt; the list
probably pages through the substate SUBST_LISTING (inferred from that
constant, not read in display_topten()).  Returns 0 for a form the
command does not understand (handled as "not a game command"), and 1
otherwise (the prompt follows).
*/
int EXPORT
cmd_topten(                        /* TOPTEN [n] / [class] / GANGS [n]     */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_TOPTEN, unused)  */
{
     int rc;                       /* value returned to the dispatcher     */
     struct class cls;             /* class record read while searching    */
     int more;                     /* another class record was read        */
#ifndef GCWINNT

#endif
     rc=1;
#ifndef GCWINNT

#endif
     /* start without a class filter: list every class */
     ustate[usrnum].topclass=0;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /*
     TOPTEN {class}: walk through the class file and remember the class
     whose name starts with what the player typed.  When several match,
     the last one in the file wins.  The filtered list starts at rank 1.
     */
     if (margc == 2) {
#ifdef GCWINNT
          dfaSetBlk(classbb);
          for (more=dfaStepLO(&cls) ; more ; more=dfaStepNX(&cls)) {
#else
          setbtv(classbb);
          for (more=slobtv(&cls) ; more ; more=snxbtv(&cls)) {
#endif
               if (sameto(margv[1],cls.name)) {
                    ustate[usrnum].topclass=cls.number;
                    ustate[usrnum].toprank=1;
               }
          }
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
     }
#ifndef GCWINNT

#endif
     if (margc == 1) {
          /* plain TOPTEN: the best ten players */
          rc=RC_NOPROMPT;
          display_topten(TOPTEN_DEFAULT,topten);
     }
     else if (margc >= 2) {
          if (margc == 3) {
               /*
               TOPTEN GANGS {n} or TOPTEN {n} GANGS: the best n gangs.
               Only a sysop may ask for more than maxtop lines.
               */
               if (sameto(margv[1],"gangs")) {
                    if (atoi(margv[2]) > maxtop
                     && uflags[usrnum].sysop == 0) {
                         display_top_gangs(maxtop);
                    }
                    else {
                         display_top_gangs(atoi(margv[2]));
                    }
               }
               else if (sameto(margv[2],"gangs")) {
                    if (atoi(margv[1]) > maxtop
                     && uflags[usrnum].sysop == 0) {
                         display_top_gangs(maxtop);
                    }
                    else {
                         display_top_gangs(atoi(margv[1]));
                    }
               }
          }
          else if (ustate[usrnum].topclass != 0) {
               /* a class name was found above: list that class */
               display_topten(maxtop,topten);
#ifdef GCWINNT
                              rc=RC_NOPROMPT;
                              return(rc);
#else
               return(RC_NOPROMPT);
#endif
          }
          else if (sameto(margv[1],"gangs")) {
               /* TOPTEN GANGS: the best ten gangs */
               display_top_gangs(TOPTEN_DEFAULT);
          }
          else if (atoi(margv[1]) > 0) {
               /*
               TOPTEN {n}: the best n players.  Only a sysop may ask for
               more than maxtop lines; anybody else gets maxtop.
               */
               if (atoi(margv[1]) > maxtop
                && uflags[usrnum].sysop == 0) {
                    display_topten(maxtop,topten);
               }
               else {
                    display_topten(atoi(margv[1]),topten);
               }
               rc=RC_NOPROMPT;
#ifdef GCWINNT
                         }
                         else {
                              rc=0;
                         }
                         
                    }
#else
          }
          else {
               /* neither a number, a class nor GANGS */
               rc=0;
          }
     }
#endif
     else {
          rc=0;
     }
     return(rc);
}

/*
The SET command (CMD_SET, called by handle_commands() in LJNCMDS at
4:0C26): changes the player's personal options.

     SET {option}          with no value, most options are switched to
                           the other state (on becomes off and back)
     SET {option} {value}  sets the option to the value given
     SET STATLINE CUSTOM {text}, SET STATLINE FULL CUSTOM {text}
                           a status line of the player's own

Option words may be abbreviated (sameto()), values too.  The options
live in the player record: bits of player.settings (PS_...) and
player.flags (PF_...), and a few byte fields (fast talking, paging,
message level, colour palette, page/gossip/auction limits, sex).  The
status line and the talk mode are changed through the LJNUTIL helpers
for them (set_user_statline() and set_user_talk_fast()), which also
update the channel's state.

SET SUICIDE starts the dialogue for the password that the SUICIDE
command asks for: the player's next input lines go to the channel's
input handler (substates SUBST_SUICIDE_OLDPW and SUBST_SUICIDE_NEWPW).
SET GENDER costs gendergo gold (the GENDERGO option; a negative value
means the gender may not be changed at all).

Each option reports the new state to the player.  Returns 2 after SET
SUICIDE (the input handler then shows no prompt, since a password is
being asked for), 0 when a single word is not an option (handled as
"not a game command"), and 1 otherwise.  An option with an unknown
value gets a "Valid ... options" line; an unknown option followed by a
value is ignored without a word.
*/
int EXPORT
cmd_set(                           /* SET {option} [value]                 */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_SET, unused)     */
{
     int rc;                       /* value returned to the dispatcher     */
#ifdef GCWINNT
     char *src;               /* custom status line: text typed       */
     char *dst;               /* custom status line: channel's copy   */
#else
     char huge *src;               /* custom status line: text typed       */
     char huge *dst;               /* custom status line: channel's copy   */
#endif
     int val;                      /* MAXPAGES etc.: number typed          */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     if (margc == 2) {
          /*
          SET {option} on its own: switch the option to the other state
          (SET SUICIDE asks for a password, SET MAXPAGES for a number)
          */
          if (sameto(margv[1],"suicide")) {
               /*
               A player who already has a suicide password must give it
               first; the channel's input handler then asks for the new
               one.  Both are typed with '*' echoed, 8 characters at most.
               */
               if (plr->suicpw[0] != '\0') {
                    prf("Enter the current password:");
                    echsec('*',8);
                    usrptr->substt=SUBST_SUICIDE_OLDPW;
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    usrptr->substt=SUBST_SUICIDE_NEWPW;
                    echsec('*',8);
                    prf("\rEnter New Password:");
#ifdef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifndef GCWINNT
               tell_user(usrnum);
#endif
               rc=RC_NOPROMPT;
          }
          else if (sameto(margv[1],"keep")) {
               /* KEEP: keep some experience when dying or rerolling */
               if (plr->settings&PS_KEEPEXP) {
                    plr->settings&=~PS_KEEPEXP;
                    prf("If you die/reroll you will start with 0 "
                        "experience.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    plr->settings|=PS_KEEPEXP;
                    prf("If you die/reroll you will keep some of your "
                        "experience.\r");
                    /* the choice is stored, but the sysop's KEEPEXP */
                    /* option decides whether it counts              */
                    if (keepexp == 0) {
                         prf("(Currently disabled on this system)\r");
                    }
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"style")) {
               /* STYLE: technical or fantasy wording of messages */
               if (plr->settings&PS_TECHNICAL) {
                    plr->settings&=~PS_TECHNICAL;
                    prf("You will now receive fantasy style messages.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    plr->settings|=PS_TECHNICAL;
                    prf("You will now receive technical style "
                        "messages.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"gossip")) {
               /* GOSSIP: receive the gossip channel or not */
               if (plr->flags&PF_NOGOSSIP) {
                    plr->flags&=~PF_NOGOSSIP;
                    prf("You will now receive gossip messages.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    plr->flags|=PF_NOGOSSIP;
                    prf("You will no longer receive gossip messages.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"auction")) {
               /* AUCTION: receive the auction channel or not */
               if (plr->flags&PF_NOAUCTION) {
                    plr->flags&=~PF_NOAUCTION;
                    prf("You will now receive auction messages.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    plr->flags|=PF_NOAUCTION;
                    prf("You will no longer receive auction messages.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"speech") || sameto(margv[1],"talk")) {
               /*
               SPEECH or TALK: fast talking sends any line that is not a
               command to the room; slow talking needs the talk character
               (this toggle sets the record field directly, unlike SET
               TALK FAST/SLOW below, which calls set_user_talk_fast())
               */
               if (plr->fasttalk) {
                    plr->fasttalk=0;
                    prf("Talking mode is slow now.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    plr->fasttalk=1;
                    prf("Talking mode is fast now.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"responses")) {
               /* RESPONSES: brief or verbose replies when talking */
               if (plr->settings&PS_BRIEFTALK) {
                    plr->settings&=~PS_BRIEFTALK;
                    prf("Responses to talking will be verbose now.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    plr->settings|=PS_BRIEFTALK;
                    prf("Responses to talking will be brief now.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"interrupt")) {
               /* INTERRUPT: player-versus-player combat interrupts */
               /* the player's typing, or comes as normal messages   */
               if (plr->settings&PS_ATKINTERRUPT) {
                    plr->settings&=~PS_ATKINTERRUPT;
                    prf("PVP Combat will be displayed as normal "
                        "messages.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->settings|=PS_ATKINTERRUPT;
                    prf("PVP Combat will now interrupt your typing and "
                        "output.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"warning")) {
               /* WARNING: be warned and stopped before evil acts */
               if (plr->settings&PS_EVILWARN) {
                    plr->settings&=~PS_EVILWARN;
                    prf("You will no longer be stopped from performing "
                        "evil actions.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->settings|=PS_EVILWARN;
                    prf("You will now be warned and stopped from doing "
                        "most evil actions.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"telepath")) {
               /* TELEPATH: allow or block telepaths from others */
               if (plr->settings&PS_NOTELEPATH) {
                    plr->settings&=~PS_NOTELEPATH;
                    prf("Telepaths will no longer be blocked.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->settings|=PS_NOTELEPATH;
                    prf("Future telepaths will be blocked.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"entrances")) {
               /* ENTRANCES: see game broadcasts (entrances, exits) */
               if (plr->flags&PF_NOENTRYMSG) {
                    plr->flags&=~PF_NOENTRYMSG;
                    prf("You will now see game broadcasts such as user "
                        "entrances and exits.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->flags|=PF_NOENTRYMSG;
                    prf("You will no longer see game broadcasts such as "
                        "user entrances and exits.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"follow")) {
               /* FOLLOW: room descriptions while following someone */
               if (plr->settings&PS_BLINDFOLLOW) {
                    plr->settings&=~PS_BLINDFOLLOW;
                    prf("You will see your normal room descriptions when "
                        "following.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->settings|=PS_BLINDFOLLOW;
                    prf("You will only see the fact that you have moved "
                        "when following.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"receive")) {
               /* RECEIVE: accept items and currency from others */
               if (plr->settings&PS_NORECEIVE) {
                    plr->settings&=~PS_NORECEIVE;
                    prf("You will now accept items/currency from other "
                        "players.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->settings|=PS_NORECEIVE;
                    prf("You will refuse any gifts from other players.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"page")) {
               /* PAGE: allow pages from other users */
               if (plr->paging == 0) {
                    plr->paging=1;
                    prf("Paging is now set to Ok.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->paging=0;
                    prf("Paging is now set to Off.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"gang")) {
               /* GANG: list all gang members, or only those online */
               if (plr->flags&PF_GANGONLINE) {
                    plr->flags&=~PF_GANGONLINE;
                    prf("You will now see all gang members.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->flags|=PF_GANGONLINE;
                    prf("You will now only see online gang members.\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"maxpages")) {
               /* MAXPAGES needs a number */
               prf("Please specify the maximum number of pages: SET "
                   "MAXPAGES <n>\r");
               tell_user(usrnum);
          }
          else if (sameto(margv[1],"messages")) {
               /* MESSAGES: cycle High -> Low -> Medium -> High       */
               if (plr->msglevel == MLV_HIGH) {
                    plr->msglevel=MLV_LOW;
                    prf("Only important messages will be displayed "
                        "now.\r");
                    tell_user(usrnum);
               }
               else if (plr->msglevel == MLV_MEDIUM) {
                    plr->msglevel=MLV_HIGH;
                    prf("All messages will now be displayed.\r");
                    tell_user(usrnum);
               }
               else {
                    plr->msglevel=MLV_MEDIUM;
                    prf("Only some messages will be displayed now.\r");
                    tell_user(usrnum);
               }
          }
          else {
               /* not an option: let the dispatcher say so */
               rc=0;
          }
     }
     else if (margc == 3) {
          /*
          SET {option} {value}: set the option to the value given.  An
          option this list does not know is ignored without a word.
          */
          if (sameto(margv[1],"maxpages")) {
               /*
               MAXPAGES {n}: how many pages the player accepts per period
               (player.pagemax, a byte, so at most 255).  The value shown
               is the one stored.
               */
               val=atoi(margv[2]);
               if (val > MAXLIMIT) {
                    val=MAXLIMIT;
               }
               plr->pagemax=val;
               prf("Maxpages set to %d\r",plr->pagemax);
               tell_user(usrnum);
          }
          else if (sameto(margv[1],"maxgossip")) {
               /* gossips allowed per period, at most 255 */
               val=atoi(margv[2]);
               if (val > MAXLIMIT) {
                    val=MAXLIMIT;
               }
               plr->gossmax=val;
               prf("Max gossips set to %d\r",plr->gossmax);
               tell_user(usrnum);
          }
          else if (sameto(margv[1],"maxauction")) {
               /* auctions allowed per period, at most 255 */
               val=atoi(margv[2]);
               if (val > MAXLIMIT) {
                    val=MAXLIMIT;
               }
               plr->auctmax=val;
               prf("Max auctions set to %d\r",plr->auctmax);
               tell_user(usrnum);
          }
          else if (sameto(margv[1],"gender")) {
               /*
               GENDER MALE/FEMALE: costs gendergo gold, taken from the
               player's purse (deduct_currency()'s last argument 1 has it
               print the amount, inferred from the "You hand over" text
               around it).  A negative GENDERGO option forbids the
               change.  The player must be able to pay even when giving
               an invalid gender.
               */
               if (gendergo >= 0) {
                    if (check_currency(usrnum,0L,0L,(long)gendergo,0L,
                                       0L)) {
                         if (sameto(margv[2],"male")) {
                              plr->sex='M';
                              prf(ANSI_CLRLINE ANSI_WHITE);
                              if (gendergo > 0) {
                                   prf("You hand over");
                                   deduct_currency(usrnum,0L,0L,
                                                   (long)gendergo,0L,0L,1);
                                   prf(" and you are now male!\r");
#ifndef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
                              else {
                                   prf("You are now male!\r");
#ifndef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else if (sameto(margv[2],"female")) {
                              plr->sex='F';
                              prf(ANSI_CLRLINE ANSI_WHITE);
                              if (gendergo > 0) {
                                   prf("You hand over");
                                   deduct_currency(usrnum,0L,0L,
                                                   (long)gendergo,0L,0L,1);
                                   prf(" and you are now female!\r");
#ifndef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
                              else {
                                   prf("You are now female!\r");
#ifndef GCWINNT
                                   tell_user(usrnum);
#endif
                              }
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              prf("Valid gender options: MALE, FEMALE\r");
                              tell_user(usrnum);
                         }
                    }
                    else {
                         prf("You cannot afford to do that!\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    prf("You may not do that here!\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"style")) {
               /* STYLE TECHNICAL/FANTASY */
               if (sameto(margv[2],"technical")) {
                    plr->settings|=PS_TECHNICAL;
                    /* (sic) "techincal": the toggle above spells it */
                    /* right                                         */
                    prf("You will now receive techincal style "
                        "messages.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"fantasy")) {
                    plr->settings&=~PS_TECHNICAL;
                    prf("You will now receive fantasy style messages.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid style options: TECHNICAL, FANTASY\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"interrupt")) {
               /* INTERRUPT ON/OFF */
               if (sameto(margv[2],"On")) {
                    plr->settings|=PS_ATKINTERRUPT;
                    prf("PVP Combat will now interrupt your typing and "
                        "output.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Off")) {
                    plr->settings&=~PS_ATKINTERRUPT;
                    prf("PVP Combat will be displayed as normal "
                        "messages.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid interrupt options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"gossip")) {
               /* GOSSIP OFF/ON (the flag means "gossip blocked") */
               if (sameto(margv[2],"Off")) {
                    plr->flags|=PF_NOGOSSIP;
                    prf("You will no longer receive gossip messages.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"On")) {
                    plr->flags&=~PF_NOGOSSIP;
                    prf("You will now receive gossip messages.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid gossip options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"auction")) {
               /* AUCTION OFF/ON (the flag means "auction blocked") */
               if (sameto(margv[2],"Off")) {
                    plr->flags|=PF_NOAUCTION;
                    prf("You will no longer receive auction messages.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"On")) {
                    plr->flags&=~PF_NOAUCTION;
                    prf("You will now receive auction messages.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid auction options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"keep")) {
               /* KEEP OFF/ON: keep some experience on death/reroll */
               if (sameto(margv[2],"off")) {
                    plr->settings&=~PS_KEEPEXP;
                    prf("If you die/reroll you will start with 0 "
                        "experience.\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else if (sameto(margv[2],"on")) {
                    plr->settings|=PS_KEEPEXP;
                    prf("If you die/reroll you will keep some of your "
                        "experience.\r");
                    if (keepexp == 0) {
                         prf("(Currently disabled on this system)\r");
                    }
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid KEEP options: ON, OFF\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          else if (sameto(margv[1],"responses")) {
               /* RESPONSES BRIEF/VERBOSE */
               if (sameto(margv[2],"brief")) {
                    plr->settings|=PS_BRIEFTALK;
                    prf("Responses to talking will be brief now.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"verbose")) {
                    plr->settings&=~PS_BRIEFTALK;
                    prf("Responses to talking will be verbose now.\r");
                    tell_user(usrnum);
               }
               else {
                    /* (sic) the option is RESPONSES, not INTERRUPT */
                    prf("Valid interrupt options: BRIEF, VERBOSE\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"messages")) {
               /* MESSAGES HIGH/MEDIUM/LOW */
               if (sameto(margv[2],"High")) {
                    plr->msglevel=MLV_HIGH;
                    prf("All messages will now be displayed.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Medium")) {
                    plr->msglevel=MLV_MEDIUM;
                    prf("Only some messages will be displayed now.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Low")) {
                    plr->msglevel=MLV_LOW;
                    prf("Only important messages will be displayed "
                        "now.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid messaging options: High, Medium, Low\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"receive")) {
               /* RECEIVE ON/OFF (the flag means "refuse gifts") */
               if (sameto(margv[2],"On")) {
                    plr->settings&=~PS_NORECEIVE;
                    prf("You will now accept items/currency from other "
                        "players.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Off")) {
                    plr->settings|=PS_NORECEIVE;
                    prf("You will refuse any gifts from other players.\r");
                    tell_user(usrnum);
               }
               else {
                    /* (sic) the option is RECEIVE, not INTERRUPT */
                    prf("Valid interrupt options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"warning")) {
               /* WARNING ON/OFF: stop the player before evil acts */
               if (sameto(margv[2],"On")) {
                    plr->settings|=PS_EVILWARN;
                    prf("You will now be warned and stopped from doing "
                        "most evil actions.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Off")) {
                    plr->settings&=~PS_EVILWARN;
                    prf("You will no longer be stopped from performing "
                        "evil actions.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid warning options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"gang")) {
               /* GANG ONLINE/ALL: which members the gang list shows */
               if (sameto(margv[2],"online")) {
                    plr->flags|=PF_GANGONLINE;
                    prf("You will now only see online gang members.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"all")) {
                    plr->flags&=~PF_GANGONLINE;
                    prf("You will now see all gang members.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid gang options: Online, All\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"telepath")) {
               /* TELEPATH ON/OFF (the flag means "telepaths blocked") */
               if (sameto(margv[2],"On")) {
                    plr->settings&=~PS_NOTELEPATH;
                    prf("Telepaths will no longer be blocked.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Off")) {
                    plr->settings|=PS_NOTELEPATH;
                    prf("Future telepaths will be blocked.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid telepath options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"palette")) {
               /* PALETTE 0..3: the colour scheme of the display */
               if (sameto(margv[2],"0")) {
                    plr->palette=0;
                    prf("You will now use colour palette number 0.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"1")) {
                    plr->palette=1;
                    prf("You will now use colour palette number 1.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"2")) {
                    plr->palette=2;
                    prf("You will now use colour palette number 2.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"3")) {
                    plr->palette=3;
                    prf("You will now use colour palette number 3.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid palettes are: 0, 1, 2, 3\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"entrances")) {
               /* ENTRANCES ON/OFF (the flag blocks the broadcasts) */
               if (sameto(margv[2],"On")) {
                    plr->flags&=~PF_NOENTRYMSG;
                    prf("You will now see game broadcasts such as user "
                        "entrances and exits.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Off")) {
                    plr->flags|=PF_NOENTRYMSG;
                    prf("You will no longer see game broadcasts such as "
                        "user entrances and exits.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid entrance options: ON, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"page")) {
               /* PAGE ON (or OK)/OFF: may other users page this one */
               if (sameto(margv[2],"On") || sameto(margv[2],"Ok")) {
                    plr->paging=1;
                    prf("Paging is now set to Ok.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"Off")) {
                    plr->paging=0;
                    prf("Paging is now set to Off.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid page options: ON/OK, OFF\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"statline")) {
               /* STATLINE ON/OFF/FULL: set_user_statline() shows it */
               if (sameto(margv[2],"On")) {
                    set_user_statline(usrnum,SL_ON);
               }
               else if (sameto(margv[2],"Off")) {
                    set_user_statline(usrnum,SL_OFF);
               }
               else if (sameto(margv[2],"Full")) {
                    set_user_statline(usrnum,SL_FULL);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid statline options: ON, OFF, FULL, CUSTOM "
                        "xxx, FULL CUSTOM xxx\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"follow")) {
               /* FOLLOW BLIND/NORMAL: room descriptions when following */
               if (sameto(margv[2],"blind")) {
                    plr->settings|=PS_BLINDFOLLOW;
                    prf("You will only see the fact that you have moved "
                        "when following.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"normal")) {
                    plr->settings&=~PS_BLINDFOLLOW;
                    prf("You will see your normal room descriptions when "
                        "following.\r");
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid follow options: BLIND, NORMAL\r");
                    tell_user(usrnum);
               }
          }
          else if (sameto(margv[1],"speech") || sameto(margv[1],"talk")) {
               /* SPEECH/TALK FAST/SLOW, through set_user_talk_fast() */
               if (sameto(margv[2],"fast")) {
                    set_user_talk_fast(usrnum,1);
                    prf("Anything you type which is not recognized will "
                        "be sent to the room.\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"slow")) {
                    set_user_talk_fast(usrnum,0);
                    prf("To talk to the room, you must begin your line "
                        "with a %c\r",talkchar);
                    tell_user(usrnum);
               }
               else {
                    /* any other value: list the valid ones */
                    prf("Valid talk options: FAST, SLOW\r");
                    tell_user(usrnum);
               }
          }
     }
     else if (margc > 3) {
          /*
          SET STATLINE FULL CUSTOM {text} (SL_FULLCUSTOM) or SET STATLINE
          CUSTOM {text} (SL_CUSTOM): a status line of the player's own.
          Nothing else is accepted with this many words.
          */
          if (sameto(margv[1],"statline")) {
               if (margc > 4 && sameto(margv[2],"full")) {
                    if (sameto(margv[3],"custom")) {
                         set_user_statline(usrnum,SL_FULLCUSTOM);
                         /*
                         rstrin() puts the spaces back between the words,
                         so margv[4] now runs to the end of the line.  It
                         is cut to STATLINELEN (60) characters and copied
                         into the channel's statline[61].
                         */
                         rstrin();
                         if (strlen(margv[4]) > STATLINELEN) {
                              margv[4][STATLINELEN]='\0';
                         }
                         src=margv[4];
                         dst=ustate[usrnum].statline;
                         while (*src != '\0') {
                              *dst=*src;
                              src++;
                              dst++;
                         }
                         *dst='\0';
                         /*
                         The custom line is kept only in the permanent
                         record (genbb), so save that now.  The second
                         argument is the usual "keep some experience"
                         value: the player's KEEP setting and-ed with the
                         sysop's KEEPEXP option.  Nothing was printed, so
                         there is no tell_user() here.
                         */
                         save_permanent_info(usrnum,
                                   (plr->settings&PS_KEEPEXP)
                                   ? (keepexp ? 1 : 0) : 0);
#ifndef GCWINNT
                         return(rc);
#endif
                    }
               }
               else if (sameto(margv[2],"custom")) {
                    set_user_statline(usrnum,SL_CUSTOM);
                    /* the same as above with the text in margv[3] */
                    rstrin();
                    if (strlen(margv[3]) > STATLINELEN) {
                         margv[3][STATLINELEN]='\0';
                    }
                    src=margv[3];
                    dst=ustate[usrnum].statline;
                    while (*src != '\0') {
                         *dst=*src;
                         src++;
                         dst++;
                    }
                    *dst='\0';
                    save_permanent_info(usrnum,
                              (plr->settings&PS_KEEPEXP)
                              ? (keepexp ? 1 : 0) : 0);
#ifndef GCWINNT
                    return(rc);
#endif
               }
          }
     }
     else {
          /* SET alone: list the options */
          prf("Valid SET options: SUICIDE, MAXPAGES, MAXAUCTION, MAXGOSSIP, "
              "FOLLOW, INTERRUPT, RECEIVE, WARNING, TELEPATH, ENTRANCES, "
              "TALK, PALETTE, PAGE, KEEP\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
Works out what percentage part is of whole, for the experience display
of cmd_experience() (19:9F75).  Both numbers are first halved together
until part is at most 100 or whole at most 10000, so that part*100
cannot overflow 32 bits; a whole of 0 counts as 1 to avoid dividing by
zero.  Returns the percentage, cut to an int.
*/
STATIC int
calc_percent(                      /* part as a percentage of whole        */
unsigned long part,                /*   the part                           */
unsigned long whole)               /*   the whole                          */
{
     int pct;                      /* the result                           */

     /* scale both down together until the multiplication is safe */
     while (part > 100 && whole > 10000) {
          part>>=1;
          whole>>=1;
     }
     if (whole == 0) {
          whole=1;
     }
     pct=(int)(part*100/whole);
     return(pct);
}

/*
Works out how far a player has come towards the next level, in percent,
for the EXPERIENCE command (cmd_experience(), its only caller, 19:9FB2).
Since version 1.11 experience is kept as two numbers, a count of
billions (1,000,000,000) and the remainder below a billion, so a
32-bit long can no longer hold the whole total and a plain
"have*100/need" would overflow.

So both numbers are first squeezed into one 32-bit value each, by
dropping low digits.  The scale is chosen from the size of the
player's billions part.  The player's experience ("have") is counted
in some unit, and the experience needed ("need") in a unit 100 times
larger, so that have/need comes out directly as a percentage without
a multiplication by 100.  For example, from 1 to 10 billion "have" is
counted in hundreds (billions*10,000,000 + remainder/100) and "need"
in ten-thousands (billions*100,000 + remainder/10,000).

The result is an approximation for display only.  Quirks kept as
written:
  * In the cases from 11 billion up, the multiplier and divisor chosen
    for "need" do not keep this rule (for 11 to 100 billion the
    billions are counted in thousands but the remainder in
    hundred-thousands), so the percentage there can be far off.
  * The fourth case tests need_lo, the needed remainder, against
    100,000; have_lo or need_hi looks to have been meant.
  * Without billions, need_hi is multiplied by 1 when it is not 0.
A need of 0 is raised to 1 so that the division cannot fail.
*/
STATIC unsigned long                /*   returns an approximate percentage  */
calc_exp_percent(                  /* percent of the way to the next level */
unsigned long have_hi,             /*   player's experience, billions      */
unsigned long have_lo,             /*   player's experience, remainder     */
unsigned long need_hi,             /*   needed for next level, billions    */
unsigned long need_lo)             /*   needed for next level, remainder   */
{
     unsigned long have;           /* player's experience, scaled          */
     unsigned long need;           /* experience needed, scaled            */
     unsigned long pct;            /* the result                           */
     unsigned long divisor;        /* scale for need_lo (divided by this)  */
     unsigned long mult;           /* scale for need_hi (multiplied)       */
#ifndef GCWINNT

#endif
     /* scale the player's experience according to its billions part */
     if (have_hi <= 10 && have_hi > 0) {
          /* 1 to 10 billion: count in units of 100 */
          divisor=10000L;
          mult=100000L;
          if (have_lo > 100) {
               have=have_lo/100+have_hi*10000000L;
          }
          else {
               have=have_hi*10000000L;
          }
     }
     else if (have_hi <= 100 && have_hi > 10) {
          /* 11 to 100 billion: count in units of 1,000 */
          divisor=100000L;
          mult=1000000L;
          if (have_lo >= 1000) {
               have=have_lo/1000+have_hi*1000000L;
          }
          else {
               have=have_hi*1000000L;
          }
     }
     else if (have_hi <= 1000 && have_hi > 100) {
          /* 101 to 1,000 billion: count in units of 10,000 */
          divisor=1000000L;
          mult=10000L;
          if (have_lo >= 10000) {
               have=have_lo/10000+have_hi*100000L;
          }
          else {
               have=have_hi*100000L;
          }
     }
     else if (have_hi >= 10000000L && need_lo < 100000L) {
          /* (sic) an enormous billions count; tests need_lo, see above */
          divisor=1000000L;
          mult=100000L;
          if (have_lo != 0) {
               have=have_lo/10000+have_hi*100000L;
          }
          else {
               have=have_hi*100000L;
          }
     }
     else if (have_lo > 999999L) {
          /*
          No billions (or a billions count the cases above do not
          handle; then only the remainder is used): a remainder of a
          million or more is counted in hundreds.
          */
          divisor=10000L;
          mult=1L;
          have=have_lo/100;
     }
     else {
          /* under a million: counted in ones, "need" in hundreds */
          divisor=100L;
          mult=1L;
          have=have_lo;
     }
     /* scale the experience needed with the multiplier and divisor */
     /* chosen above (billions counted only up to 1,000)               */
     if (need_hi <= 10 && need_hi > 0) {
          if (need_lo > 0) {
               need=need_lo/divisor+need_hi*mult;
          }
          else {
               need=need_hi*mult;
          }
     }
     else if (need_hi <= 100 && need_hi > 10) {
          if (need_lo != 0) {
               need=need_lo/divisor+need_hi*mult;
          }
          else {
               need=need_hi*mult;
          }
     }
     else if (need_hi <= 1000 && need_hi > 100) {
          if (need_lo != 0) {
               need=need_lo/divisor+need_hi*mult;
          }
          else {
               need=need_hi*mult;
          }
     }
#ifdef GCWINNT
     else if (need_lo > 999999L) {
          need=need_lo/divisor;
     }
#endif
     else {
          need=need_lo/divisor;
     }
#ifndef GCWINNT
     /* never divide by zero */
#endif
     if (need <= 0) {
          need=1;
     }
     pct=have/need;
     return(pct);
}

/*
The EXPERIENCE command (CMD_EXPERIENCE, called by handle_commands() in
LJNCMDS at 4:0C37): EXPERIENCE shows the player's experience, his level,
the experience still needed for the next level, the total needed for it,
and how far along he is in percent.  EXPERIENCE takes no arguments, so
anything typed after it makes the command fall through (it returns 0, as
when there is no player).

Experience is kept as two numbers since version 1.11 (player.expbil,
whole billions, and player.exprem, the remainder below a billion).  A
character still on the old single-number system is converted first
(restructure_experience()).  The experience needed for the next level
comes from new_calc_exp_needed(), from the level and the race's and
class's experience percentages, in the same two-number form.

What the player sees is the "new" two-number display at the end.  When
the sysop debug level of the channel is on (uflags[usrnum].debug), the
sysop also gets the raw numbers and the display the old 32-bit
calculation would have given.

Quirks kept as written:
  * The old calculation's "experience needed" (expneeded) is never
    worked out; it stays 0, so the old display always shows 0 needed
    and a meaningless percentage (calc_percent() treats a total of 0
    as 1, which gives the experience times 100).
  * The "left" record is worked out with care (including a borrow from
    the billions, which also changes "need") but never shown; the
    display uses leftbil/leftrem, worked out again below.
  * When the player's race or class record is missing, "need" is never
    set but is still shown and freed (an uninitialised pointer).
  * The early "return(0)" after the argument check does not free the
    "left" record (a small memory leak).
  * The old display prints the long percentage with "%d", and the
    debug line prints the billions (a long) with "%d".
Returns 1 (the command was handled).
*/
int EXPORT
cmd_experience(                    /* EXPERIENCE command                   */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc=1;                     /* result: 1, the command was handled   */
     struct race *rac;             /* the player's race record             */
     struct class *cls;            /* the player's class record            */
     unsigned long expneeded=0;    /* old system: total needed (never set) */
     long expleft=0;               /* old system: still needed             */
     long pct=0;                   /* old system: percent of the way       */
     unsigned long newpct;         /* new system: percent of the way       */
     long leftbil=0;               /* new system: still needed, billions   */
     long leftrem=0;               /* new system: still needed, remainder  */
     unsigned long billion=BILLION;/* one billion experience points        */
     struct bigexp *need;          /* total needed for the next level      */
     struct bigexp *left;          /* still needed (worked out, not shown) */
#ifndef GCWINNT

#endif
     left=(struct bigexp *)alczer(sizeof(struct bigexp));
     left->expbil=0;
     left->exprem=0;
     /* no player, or something typed after the command: not handled */
#ifdef GCWINNT
     if (plr == NULL) {
          return(0);
     }
     if (margc > 1) {
#else
     if (plr == NULL || margc > 1) {
#endif
          return(0);
     }
     rac=get_race_data(plr->race);
     cls=get_class_data(plr->class);
     if (rac != NULL && cls != NULL) {
          /* bring an old character onto the two-number system first */
          if (!(plr->flags&PF_NEWEXP)) {
               restructure_experience(plr);
          }
          /* total needed for the next level, from level, race and class */
          need=new_calc_exp_needed(plr->level,rac->exp+cls->exp);
          if (uflags[usrnum].debug != 0) {
               /* sysop debugging: show the raw numbers */
               prf("\rCMD EXP : NEXT LEVEL EXP : BILLIONS %s REMAINDER %s\r",
                   spr("%lu",need->expbil),spr("%lu",need->exprem));
               prf("CMD EXP : CURRENT EXP : BILLIONS %s REMAINDER %s\r",
                   spr("%d",plr->expbil),spr("%lu",plr->exprem));
               tell_user(usrnum);
          }
          /* work out "left", the experience still needed (never shown) */
          if (plr->expbil >= need->expbil) {
#ifdef GCWINNT
               if (plr->expbil == 0) {
                    if (plr->exprem >= need->exprem) {
                         left->expbil=0;
                         left->exprem=0;
                    }
                    else {
                         left->expbil=0;
                         left->exprem=need->exprem-plr->exprem;
                    }
               }
               else {
#else
               if (plr->expbil != 0 || plr->exprem >= need->exprem) {
#endif
                    /*
                    (sic) with enough billions, and at least one, the
                    remainders are not compared at all
                    */
                    left->expbil=0;
                    left->exprem=0;
#ifndef GCWINNT
               }
               else {
                    left->expbil=0;
                    left->exprem=need->exprem-plr->exprem;
#endif
               }
          }
          else if (need->expbil > 0) {
               /*
               Borrow a billion when the remainder would go negative.
               (sic) This changes "need" itself, which is used again
               below: the total shown then has one billion too few
               and a remainder of more than nine digits.
               */
               if (need->exprem < plr->exprem) {
                    need->expbil--;
                    need->exprem+=billion;
               }
               left->expbil=need->expbil-plr->expbil;
               left->exprem=need->exprem-plr->exprem;
               /* carry whole billions back into the billions part */
               while (left->exprem >= billion) {
                    left->expbil++;
                    left->exprem-=billion;
               }
          }
          else if (plr->exprem >= need->exprem) {
               left->expbil=0;
               left->exprem=0;
          }
          else {
               left->expbil=0;
               left->exprem=need->exprem-plr->exprem;
          }
          /* old 32-bit calculation (expneeded is never set: see above) */
          expleft=expneeded-plr->exp;
          if (expleft < 0) {
               expleft=0;
          }
          pct=calc_percent(plr->exp,expneeded);
          /* new calculation: percentage, then what is still needed */
          newpct=calc_exp_percent(plr->expbil,plr->exprem,need->expbil,
                                  need->exprem);
          leftbil=need->expbil-plr->expbil;
          leftrem=need->exprem-plr->exprem;
          if (leftrem < 0) {
               /* borrow a billion from the billions part */
               leftbil--;
               leftrem=need->exprem+BILLION-plr->exprem;
          }
          if (leftbil < 0) {
               /* already past the next level: nothing left to gain */
               leftbil=0;
               leftrem=0;
          }
          /* never claim 100% before the player actually has enough */
          if (pct >= 100 && plr->exp < expneeded) {
               pct=99;
          }
     }
     if (uflags[usrnum].debug != 0) {
          /* sysop debugging: the display the old calculation gives */
          prf("CMD EXP : OLD CALC USING SINGLE PLACE-HOLDER\r");
          prf(ANSI_CLRLINE);
          prf("%sExp: %s%s %sLevel: %s%d%s Exp needed for next level: "
              "%s%s (%s) [%d%%]\r",
              ANSI_GREEN,ANSI_FGCYAN,spr("%lu",plr->exp),ANSI_FGGREEN,
              ANSI_FGCYAN,plr->level,ANSI_FGGREEN,ANSI_FGCYAN,
              spr("%lu",expleft),spr("%lu",expneeded),pct);
          tell_user(usrnum);
     }
     if (uflags[usrnum].debug != 0) {
          prf(ANSI_NORMAL);
          prf("CMD EXP : NEW CALC USING TWO PLACE-HOLDERS\r");
     }
     /*
     The display.  A number with a billions part is printed as the
     billions followed by the remainder padded to nine digits, which
     reads as one long number ("%lu%09lu").
     */
     prf("%sExp: %s%s %sLevel: %s%d%s Exp needed for next level: "
         "%s%s (%s) [%s%%]\r",
         ANSI_GREEN,ANSI_FGCYAN,
         plr->expbil != 0 ? spr("%lu%09lu",plr->expbil,plr->exprem)
                          : spr("%lu",plr->exprem),
         ANSI_FGGREEN,ANSI_FGCYAN,plr->level,ANSI_FGGREEN,ANSI_FGCYAN,
         leftbil != 0 ? spr("%lu%09lu",leftbil,leftrem)
                      : spr("%lu",leftrem),
         need->expbil != 0 ? spr("%lu%09lu",need->expbil,need->exprem)
                           : spr("%lu",need->exprem),
         spr("%lu",newpct));
     tell_user(usrnum);
     free(need);
     free(left);
     return(rc);
}

/*
The SHARE command (CMD_SHARE, called by handle_commands() in LJNCMDS at
4:0D18): SHARE {amount} {currency} [WITH ROOM/PARTY] hands out some of
the player's money in equal parts, to his party (the default) or to
everyone in the room.  This function only checks the input: the amount
must be a positive number, the currency one of the names in currnames[]
(a prefix is enough), the optional third word must start "with", and
"room" as the fourth word chooses the room.  share_currency() (LJNSUPP)
does the sharing and gives the result returned here.  A wrong input
shows the syntax.  Like any action, the command ends resting and
meditating; a valid attempt also ends sneaking and hiding.  Returns the
result of share_currency(), 1 when only the syntax was shown, and 0 when
there is no player record.
*/
int EXPORT
cmd_share(                         /* SHARE {amount} {currency} command    */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result (from share_currency())       */
     int amount;                   /* how much to share                    */
     int type;                     /* currency (CUR_), index in currnames[] */
     char inroom;                  /* 1 = share with the room, 0 = party   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* any action ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     if (margc < 3) {
          /* amount and currency are both needed */
          prf(ANSI_CLRLINE ANSI_LTREDBLK);
          prf("Syntax: SHARE {amount} {currency} [WITH ROOM/PARTY] - "
              "default: PARTY\r");
          tell_user(usrnum);
     }
     else {
          /* a visible act: no longer sneaking or hidden */
          plr->status&=~ST_SNEAKING;
          plr->hidden=0;
          amount=(int)atol(margv[1]);
          if (amount > 0) {
               /* which currency (a prefix of its name is enough) */
               type=match_string(margv[2],currnames,0);
#ifdef GCWINNT
               if (type != -1) {
                    if (margc == 3 || sameto(margv[3],"with")) {
                         inroom=0;
                         if (margc > 4 && sameto(margv[4],"room")) {
                              inroom=1;
                         }
                         rc=share_currency(usrnum,amount,type,inroom);
#else
               if (type != -1 && (margc == 3 || sameto(margv[3],"with"))) {
                    /* "WITH ROOM" shares with the room, anything else party */
                    inroom=0;
                    if (margc > 4 && sameto(margv[4],"room")) {
                         inroom=1;
#endif
                    }
#ifdef GCWINNT
                    else {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("Syntax: SHARE {amount} {currency} "
                         "[WITH ROOM/PARTY]\r");
                         tell_user(usrnum);
                    }
#else
                    rc=share_currency(usrnum,amount,type,inroom);
#endif
               }
               else {
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("Syntax: SHARE {amount} {currency} "
                        "[WITH ROOM/PARTY]\r");
                    tell_user(usrnum);
               }
          }
          else {
               prf(ANSI_CLRLINE ANSI_LTREDBLK);
               prf("Syntax: SHARE {amount} {currency} [WITH ROOM/PARTY]\r");
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The PROMOTE command (CMD_PROMOTE, called by handle_commands() in LJNCMDS
at 4:1079): PROMOTE {user name} lets a gang leader make one of his
gang's members a lieutenant.  Only the leader may do this (the gang
record's leader name must be the player's own name); for anyone else, or
with more than one word after the command, nothing happens.

The member is looked for among the players on line first
(find_any_action_target()).  One who is playing is promoted at once
(player.flags gets PF_LIEUTENANT) and told so.  Otherwise the name is
looked up in the user file (WCCUSERS): exactly as typed, then with its
first letter in upper case as the nearest name at or after it, then
the nearest at or before it.  A member found there gets PF_PROMOTED
in his record, which is written back (or inserted, if the record has
gone in the meantime), and he is told of his promotion at his next
logon.  The activity log is kept open while the command runs.

Returns 1 (the command was handled; every path that ends in the
user-file search returns 1 itself), or 0 when there is no player
record.

Quirks kept as written:
  * The player's own name gives the message "You may not demote
    yourself to lieutenant", worded as for DEMOTE.
  * Some paths return without closing the activity log (all the
    "return(1)" ones); only the others reach close_mmlog().
  * The "Syntax" message after an unknown name is never sent
    (tell_user() is not called on that path).
  * A member who is off line gets only PF_PROMOTED, not
    PF_LIEUTENANT; the notice at logon is expected to finish the job
    (inferred).
*/
int EXPORT
cmd_promote(                       /* PROMOTE {user name} command          */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result; also the user-file search    */
#ifdef GCWINNT
     unsigned target;                  /* channel of the member, 0 = off line  */
#else
     long target;                  /* channel of the member, 0 = off line  */
#endif
     int type;                     /* kind of thing found (FTT_)           */
     struct player *tplr;          /* the member's record                  */
     char *name;                   /* the name typed                       */
     struct gang *gng;             /* the player's gang                    */
#ifndef GCWINNT

#endif
     rc=1;
     tplr=(struct player *)recbuf;
     open_mmlog();
     if (plr == NULL) {
          return(0);
     }
     if (margc == 1) {
          /* no name given */
          prf(ANSI_LTREDBLK);
          prf("Syntax: PROMOTE {user name}\r");
          tell_user(usrnum);
     }
     else if (margc == 2 && plr->gang[0] != '\0') {
          /* only the gang's leader may promote */
          gng=get_gang_data(plr->gang);
          if (sameas(gng->leader,plr->firstname)) {
               /* look for the member among the players on line */
               target=find_any_action_target(plr->room,plr->map,margv[1],
                                             &type);
               if (usrnum == (int)target) {
                    /* (sic) the message speaks of demoting */
                    prf("You may not demote yourself to lieutenant. Your "
                        "gang needs a leader!\r");
                    tell_user(usrnum);
                    return(1);
               }
               if (target != 0) {
                    /* the member is playing: promote him at once */
                    tplr=get_player((int)target);
                    if (tplr != NULL) {
                         if (!sameas(tplr->gang,plr->gang)) {
                              prf("You may not promote somebody who is not "
                                  "in your gang!.\r");
                              tell_user(usrnum);
                              return(1);
                         }
                         if (sameas(tplr->firstname,gng->leader)) {
                              prf("You may not promote your gang leader!\r");
                              tell_user(usrnum);
                              return(1);
                         }
                         tplr->flags|=PF_LIEUTENANT;
                         prf("Your gang leader has promoted you to the rank "
                             "of lieutenant.\r");
                         tell_user((int)target);
                         prf("Gang member %s has been notified of their "
                             "promotion.\r",tplr->firstname);
                         tell_user(usrnum);
                         rc=1;
                    }
               }
               else {
                    /* off line: find the member's record in the user file */
                    name=margv[1];
#ifdef GCWINNT
                    dfaSetBlk(userbb);
                    rc=dfaAcqEQ(tplr,name,1);
#else
                    setbtv(userbb);
                    rc=acqbtv(tplr,name,1);
#endif
                    if (rc == 0) {
                         /* not exact: try the nearest names, capitalised */
                         *name=toupper(*name);
#ifdef GCWINNT
                         rc=dfaAcqGE(tplr,name,1);
#else
                         rc=agebtv(tplr,name,1);
#endif
                         if (rc != 0) {
                              if (!sameas(tplr->firstname,name)) {
#ifdef GCWINNT
                                   rc=dfaAcqLE(tplr,name,1);
#else
                                   rc=alebtv(tplr,name,1);
#endif
                                   if (rc != 0
                                    && !sameas(tplr->firstname,name)) {
                                        rc=0;
                                   }
                              }
                         }
                         else {
#ifdef GCWINNT
                              rc=dfaAcqLE(tplr,name,1);
#else
                              rc=alebtv(tplr,name,1);
#endif
                              if (rc != 0 && !sameas(tplr->firstname,name)) {
                                   rc=0;
                              }
                         }
                    }
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
                    if (rc == 0) {
                         /* (sic) no such player; the text is never sent */
                         prf(ANSI_LTREDBLK);
                         prf("Syntax: PROMOTE {user name}\r");
                         return(1);
                    }
                    if (sameas(tplr->gang,plr->gang)) {
                         if (tplr->flags&PF_LIEUTENANT) {
                              prf("Gang member %s is already a lieutenant in "
                                  "your gang.\r",tplr->firstname);
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              /* leave a notice, and save the record */
                              tplr->flags|=PF_PROMOTED;
#ifdef GCWINNT
                              dfaSetBlk(userbb);
                              if (dfaQueryEQ(tplr,0)) {
                                   dfaAbsRec(NULL,0);
                                   if (!dfaUpdateDup(tplr)) {
#else
                              setbtv(userbb);
                              if (qeqbtv(tplr,0)) {
                                   gcrbtv(NULL,0);
                                   if (!dupdbtv(tplr)) {
#endif
                                        internal_error("Failed (offgang) save "
                                             "player for promotion flag",-1);
                                   }
                              }
#ifdef GCWINNT
                              else if (!dfaInsertDup(tplr)) {
#else
                              else if (!dinsbtv(tplr)) {
#endif
                                   internal_error("Duplicate user (offgang) "
                                        "during promotion flag?",-1);
                              }
#ifdef GCWINNT
                              dfaRstBlk();
#else
                              rstbtv();
#endif
                              prf("Gang member %s will be notified of their "
                                  "promotion next time they log on.\r",
                                  tplr->firstname);
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
#ifndef GCWINNT
                         tell_user(usrnum);
#endif
                         return(1);
                    }
                    prf("Perhaps you should invite %s into your gang "
                        "first.\r",tplr->firstname);
                    tell_user(usrnum);
                    return(1);
               }
               /* put the input line back together (undo parsin()) */
               rstrin();
          }
     }
     close_mmlog();
     return(rc);
}

/*
The DEMOTE command (CMD_DEMOTE, called by handle_commands() in LJNCMDS
at 4:1089): DEMOTE {user name} lets a gang leader take the rank of
lieutenant away from one of his gang's members.  It works like
cmd_promote() above: only the gang's leader may use it, a member who is
playing loses PF_LIEUTENANT at once and is told, and a member who is off
line is looked up in the user file and gets PF_DEMOTED in his record, so
that he is told at his next logon.  Unlike PROMOTE it does not open the
activity log.

Returns 1 (the command was handled), or 0 when there is no player
record.

Quirks kept as written:
  * The test for "is not a lieutenant" is written "!flags&PF_LIEUTENANT",
    which C reads as "(!flags)&0x0100" and which is therefore always 0:
    the message "is not a lieutenant in your gang" is never shown, and
    an off-line member is always given the demotion notice.
  * The "Syntax" message after an unknown name is never sent
    (tell_user() is not called on that path).
  * A member who is off line keeps PF_LIEUTENANT; the notice at logon
    is expected to remove it (inferred).
*/
int EXPORT
cmd_demote(                        /* DEMOTE {user name} command           */
struct player *plr,                /*   player giving the command          */
int cmd)                           /*   command code (unused)              */
{
     int rc;                       /* result; also the user-file search    */
#ifdef GCWINNT
     unsigned target;                  /* channel of the member, 0 = off line  */
#else
     long target;                  /* channel of the member, 0 = off line  */
#endif
     int type;                     /* kind of thing found (FTT_)           */
     struct player *tplr;          /* the member's record                  */
     char *name;                   /* the name typed                       */
     struct gang *gng;             /* the player's gang                    */
#ifndef GCWINNT

#endif
     rc=1;
     tplr=(struct player *)recbuf;
     if (plr == NULL) {
          return(0);
     }
     if (margc == 1) {
          /* no name given */
          prf(ANSI_LTREDBLK);
          prf("Syntax: DEMOTE {user name}\r");
          tell_user(usrnum);
     }
     else if (margc == 2 && plr->gang[0] != '\0') {
          /* only the gang's leader may demote */
          gng=get_gang_data(plr->gang);
          if (sameas(gng->leader,plr->firstname)) {
               /* look for the member among the players on line */
               target=find_any_action_target(plr->room,plr->map,margv[1],
                                             &type);
               if (usrnum == (int)target) {
                    prf("You wish to demote yourself from leader of your "
                        "gang?\r");
                    tell_user(usrnum);
                    return(1);
               }
               if (target != 0) {
                    /* the member is playing: demote him at once */
                    tplr=get_player((int)target);
                    if (tplr != NULL) {
                         if (!sameas(tplr->gang,plr->gang)) {
                              prf("You may not demote someone who is not in "
                                  "your gang!\r");
                              tell_user(usrnum);
                              return(1);
                         }
                         tplr->flags&=~PF_LIEUTENANT;
                         prf("Your gang leader has demoted you.\r");
                         tell_user((int)target);
                         prf("Gang member %s has been notified of their "
                             "demotion.\r",tplr->firstname);
                         tell_user(usrnum);
                         rc=1;
                    }
               }
               else {
                    /* off line: find the member's record in the user file */
                    name=margv[1];
#ifdef GCWINNT
                    dfaSetBlk(userbb);
                    rc=dfaAcqEQ(tplr,name,1);
#else
                    setbtv(userbb);
                    rc=acqbtv(tplr,name,1);
#endif
                    if (rc == 0) {
                         /* not exact: try the nearest names, capitalised */
                         *name=toupper(*name);
#ifdef GCWINNT
                         rc=dfaAcqGE(tplr,name,1);
#else
                         rc=agebtv(tplr,name,1);
#endif
                         if (rc != 0) {
                              if (!sameas(tplr->firstname,name)) {
#ifdef GCWINNT
                                   rc=dfaAcqLE(tplr,name,1);
#else
                                   rc=alebtv(tplr,name,1);
#endif
                                   if (rc != 0
                                    && !sameas(tplr->firstname,name)) {
                                        rc=0;
                                   }
                              }
                         }
                         else {
#ifdef GCWINNT
                              rc=dfaAcqLE(tplr,name,1);
#else
                              rc=alebtv(tplr,name,1);
#endif
                              if (rc != 0 && !sameas(tplr->firstname,name)) {
                                   rc=0;
                              }
                         }
                    }
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
                    if (rc == 0) {
                         /* (sic) no such player; the text is never sent */
                         prf(ANSI_LTREDBLK);
                         prf("Syntax: DEMOTE {user name}\r");
                         return(1);
                    }
                    if (sameas(tplr->gang,plr->gang)) {
                         if (!tplr->flags&PF_LIEUTENANT) {
                              /* (sic) never true: see above */
                              prf("Gang member %s is not a lieutenant in "
                                  "your gang.\r",tplr->firstname);
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
                         else {
                              /* leave a notice, and save the record */
                              tplr->flags|=PF_DEMOTED;
#ifdef GCWINNT
                              dfaSetBlk(userbb);
                              if (dfaQueryEQ(tplr,0)) {
                                   dfaAbsRec(NULL,0);
                                   if (!dfaUpdateDup(tplr)) {
#else
                              setbtv(userbb);
                              if (qeqbtv(tplr,0)) {
                                   gcrbtv(NULL,0);
                                   if (!dupdbtv(tplr)) {
#endif
                                        internal_error("Failed (offgang) save "
                                             "player for demotion flag",-1);
                                   }
                              }
#ifdef GCWINNT
                              else if (!dfaInsertDup(tplr)) {
#else
                              else if (!dinsbtv(tplr)) {
#endif
                                   internal_error("Duplicate user (offgang) "
                                        "during demotion flag?",-1);
                              }
#ifdef GCWINNT
                              dfaRstBlk();
#else
                              rstbtv();
#endif
                              prf("Gang member %s will be notified of their "
                                  "demotion next time they log on.\r",
                                  tplr->firstname);
#ifdef GCWINNT
                              tell_user(usrnum);
#endif
                         }
#ifndef GCWINNT
                         tell_user(usrnum);
#endif
                         return(1);
                    }
                    prf("You may not demote somebody who is not in your "
                        "gang.\r");
                    tell_user(usrnum);
                    return(1);
               }
               /* put the input line back together (undo parsin()) */
               rstrin();
          }
     }
     return(rc);
}
