/***************************************************************************
 *                                                                         *
 *   LJNCMDB.C                                                             *
 *                                                                         *
 *   Player commands, second part (use .. purge).  Each cmd_...()          *
 *   function here carries out one command a player types in the game.     *
 *   The command dispatcher handle_commands() (LJNCMDS) calls them with    *
 *   the player's record and the command's table number (CMD_...) after    *
 *   the input has been parsed into margc/margv; most return 1 when they   *
 *   handled the command and 0 when it was not theirs or was malformed.    *
 *   The file covers items (use and read, get, drop, hide and stash,       *
 *   light, eat, drink, give, equip, ready, wear, arm and wield), magic    *
 *   (cast and invoke, purge a spell from the spellbook), the bank         *
 *   (deposit, withdraw, bankbook; borrow and repay are empty stubs in     *
 *   this version), moving through exits and disarming the traps on them,  *
 *   leaving the game (quit, suicide and reroll), the gossip, auction and  *
 *   global channels, appraising an item in a shop, and the SYSOP command  *
 *   with all of its sub-commands.  One SYSOP sub-command prints           *
 *   diagnostic details, among them the BBS registration number (bturno)   *
 *   and whether demo mode is on.  The game rules behind these commands    *
 *   live in the other objects; the functions here check the player's      *
 *   input, report what happened to the player and the room, and call      *
 *   into those objects.                                                   *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/*
This file has no variables of its own.  Its data segment (seg61, 0x28D0
bytes, no relocations) holds nothing but the string literals of the
functions below, from offset 0000 on: the first one is
"%sSyntax: Read {Item}\r", which cmd_use() prints for READ without an
argument (23:0036).  No instruction in seg23:0000-9C9D reads or writes
seg61 except to pass the address of a string (the data cross-reference
has no seg61 row), and no other segment refers to seg61.  So the file has no
function-static variables either.
*/
#ifndef GCWINNT

/*
How this file is compiled.  It is built like the rest of the module
(Borland C++ 4.52 with the SDK's MAKDLL.CFG options).  From cmd_drop()
(23:625F), the first function after cmd_sysop(), to the end of the file,
the original's code is that of a build without global register
allocation (-Oe) and without dead-code elimination (-Ob).  The line

     #pragma option -O-e -O-b

before cmd_drop() switches the two off.  In this whole file the line
changes nothing: compiling cmd_sysop() already turns both off for the
rest of the file (see the note where the line stands).  It is kept so
that the file states the options its last part is built with, and so
that a check of the later functions alone builds them right.  It
changes the code only, never the data.

Every function compiles to the original's bytes, at its original
address.
*/
#endif

/*
What find_action_target() and find_item_in_inventory() (LJNFIND) are
asked to search (their flags argument), and what find_action_target()
reports it found (its *type result).  The names and values are the ones
LJNFIND and LJNACTS use for the same bits (CONFIRMED there, 31:0077-0837).
*/
#define SRCH_MONSTERS  0x0001      /* active monsters in the room          */
#define SRCH_USERS     0x0002      /* players in the room                  */
#define SRCH_INVENTORY 0x0004      /* anything the player carries          */
#define SRCH_UNWORN    0x0008      /*   only carried items not in use      */
#define SRCH_FLOOR     0x0010      /* items in the room                    */
#define SRCH_SPELLS    0x0020      /* spells in the player's spell book    */
#define SRCH_NOTSELF   0x0080      /* players: leave out the searcher      */
#define SRCH_FOOD      0x0100      /* inventory: food only                 */
#define SRCH_DRINK     0x0200      /* inventory: drinks only               */
#define SRCH_LIGHT     0x0400      /* inventory: light sources only        */
#define SRCH_ANYTHING  0xF037      /* monsters, users, inventory, floor    */
                                   /*   and spells, plus the bits 0xF000,  */
                                   /*   which the search never             */
                                   /*   tests (why they are set is unknown) */

#define FTT_NONE       0x00        /* nothing matched the name             */
#define FTT_USER       0x01        /* a player (the id is a channel)       */
#define FTT_MONSTER    0x02        /* an active monster                    */
#define FTT_FLOOR      0x04        /* an item in the room                  */
#define FTT_INVENTORY  0x08        /* an item the player carries           */
#define FTT_SPELL      0x10        /* a spell in the player's spell book   */
#define FTT_MULTIPLE   0x20        /* added when more than one matched     */

/* tournament (LJNLOG, seg76:0009): the TOURNAMENT_PLAY option */
#define TOURN_ON       2           /* tournament play is on                */

/* STATIC functions, in code order */
STATIC char arena_has_users(void); /* is anyone in a Colliseum room?       */

/*
USE and READ: use an item the player carries, optionally on a target.
handle_commands() (LJNCMDS) calls it for CMD_USE ("USE {item}
[{target}]") and CMD_READ ("READ {item}").

The item is looked up in the player's inventory.  It must have uses
(charges) left, user_can_use() must allow the player to use it (the
item's class and race limits), and an item that has a wear location
must be worn (a weapon must be the one wielded).  What happens next
depends on the rest of the line:
  - nothing more: a light source is lit (cmd_light()), anything else is
    used with no target;
  - a key: the next word is read as a direction, and the key is used on
    the exit that way;
  - anything else: the rest of the line names a target (a player, a
    monster, an item or a spell), and the item is used on it.
When the item was used, one charge is taken off it.

Without a matching item, READ falls back to LOOK (so that READ also
works on things in the room, such as signs; inferred), and USE tries
the room's own special command text (WCCTEXT) before saying "You don't
have ...".

Returns 1 when the command was handled (also after a refusal, which has
been shown to the player), 0 when the player record is missing, or what
cmd_light() or cmd_look() returned when it handed the command on.
*/
int EXPORT
cmd_use(                           /* USE or READ an item                  */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   CMD_USE or CMD_READ                */
{
     int rc;                       /* what to return                       */
     int found;                    /* parse_command() matched a word       */
     int charges;                  /* uses left on the item                */
     int words;                    /* words of the line the item name took */
     struct item *itm;             /* the item to use                      */
     int dir;                      /* key: direction (command code) given  */
     char used;                    /* item was really used: take a charge  */
     char slot;                    /* find_item_in_inventory() output      */
     long target;                  /* what find_action_target() found      */
     int type;                     /* its kind (FTT_...)                   */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* number of matches of a search        */
     char worn;                    /* the item is in a worn slot           */
     long itemnum;                 /* item number of the item to use       */
     struct room *rm;              /* the player's room                    */
     int i;
#ifndef GCWINNT

#endif
     rc=1;
     /*
     Not needed (found is always set before it is tested), but it keeps
     found in memory: without this line the compiler keeps it in a
     register and the code differs from the original (23:02CF).
     */
     found=0;
     if (plr == NULL) {
          return(0);
     }
     /* the command alone, without an item: show the syntax */
     if (margc == 1) {
          if (cmd == CMD_READ) {
               prf("%sSyntax: Read {Item}\r",ANSI_LTREDBLK);
          }
          else {
               prf("%sSyntax: USE {Item to use} [{target}]\r",ANSI_LTREDBLK);
          }
          tell_user(usrnum);
#ifndef GCWINNT
          return(rc);
#endif
     }
#ifdef GCWINNT
     else {
          rstrin();
          count=0;
          itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&slot,&count,
                                     SRCH_INVENTORY);
          /* more than one item matched: the search already listed them */
          if (count > 1) {
               terminate_multiple_matches(0);
               return(1);
#else
     /*
     Look for the item among what the player carries.  rstrin() first
     puts the rest of the line back together, so that a name of several
     words can match; the search reports how many words it used.
     */
     rstrin();
     count=0;
     itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&slot,&count,
                                SRCH_INVENTORY);
     /* more than one item matched: the search already listed them */
     if (count > 1) {
          terminate_multiple_matches(0);
          return(1);
     }
     terminate_multiple_matches(1);
     if (itm != NULL && charges != 0) {
          itemnum=itm->number;
          /* class, race and other limits of the item */
          if (!user_can_use(plr,itm)) {
               prf("You may not use that item!\r");
               tell_user(usrnum);
               return(rc);
#endif
          }
#ifdef GCWINNT
          terminate_multiple_matches(1);
          if (itm != NULL && charges != 0) {
               itemnum=itm->number;
               /* class, race and other limits of the item */
               if (!user_can_use(plr,itm)) {
                    prf("You may not use that item!\r");
#else
          itm=get_item_data(itemnum);
          switch (itm->worn) {
          case WORN_NOWHERE:
               /* a weapon can only be used while it is wielded */
               if (itm->type == ITEM_WEAPON && itm->number != plr->weapon) {
                    prf("You must have that item readied to use it!\r");
#endif
                    tell_user(usrnum);
                    return(rc);
               }
#ifdef GCWINNT
               itm=get_item_data(itemnum);
               switch (itm->worn) {
               case WORN_NOWHERE:
                    /* a weapon can only be used while it is wielded */
                    if (itm->type == ITEM_WEAPON && itm->number != plr->weapon) {
                         prf("You must have that item readied to use it!\r");
                         tell_user(usrnum);
                         return(rc);
#else
               break;
          default:
               /* anything with a wear location must be worn to be used */
               worn=0;
               for (i=0 ; i < NWORN ; i++) {
                    if (plr->worn[i] == itm->number) {
                         worn=1;
#endif
                    }
#ifdef GCWINNT
                    break;
               default:
                    /* anything with a wear location must be worn to be used */
                    worn=0;
                    for (i=0 ; i < NWORN ; i++) {
                         if (plr->worn[i] == itm->number) {
                              worn=1;
                         }
                    }
                    if (!worn) {
                         prf("You must be wearing that item to use it!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
                    break;
#endif
               }
#ifdef GCWINNT
               /*
               Split the line into words again to see what follows the name:
               margv[0] is the command and the name took the next "words"
               words, so margv[words+1] is the first word after it.
               */
               parsin();
               if (margc == words+1) {
                    /* nothing after the item's name */
#else
               if (!worn) {
                    prf("You must be wearing that item to use it!\r");
                    tell_user(usrnum);
                    return(rc);
               }
               break;
          }
          /*
          Split the line into words again to see what follows the name:
          margv[0] is the command and the name took the next "words"
          words, so margv[words+1] is the first word after it.
          */
          parsin();
          if (margc == words+1) {
               /* nothing after the item's name */
               if (itm->type == ITEM_LIGHT) {
                    /* using a light source lights it: LIGHT does that */
                    plr->status&=~ST_RESTING;
                    plr->status2&=~ST2_MEDITATING;
                    return(cmd_light(plr,cmd));
               }
               else {
                    used=use_no_target(itm,usrnum,cmd);
               }
          }
          else {
               rstrin();
               /*
               A key is used on an exit: the next word must be a
               direction.  The code for that is written once, in the
               switch below, and reached from here with a goto (the
               original's code at 23:01AF jumps to it, 23:02A3).
               */
               if (itm->type == ITEM_KEY) {
                    goto use_key;
               }
               /* the rest of the line names the target */
               target=find_action_target(plr->room,plr->map,margv[words+1],
                                         &type,&extra,&count,
                                         SRCH_ANYTHING);
               /* several things matched: they have been listed */
               if (type&FTT_MULTIPLE) {
                    terminate_multiple_matches(0);
                    return(1);
               }
               terminate_multiple_matches(1);
               /* sysop debug output (SYSOP DEBUG) */
               if (uflags[usrnum].debug) {
                    /*
                    (sic) the format has two %d but only the type is
                    passed: the second number shows whatever is on
                    the stack.
                    */
                    prf("Target type: %d, target: %d\r",type);
                    tell_user(usrnum);
               }
               switch (type) {
               /*
               Nothing usable was found (or the type is unknown): the
               item is used as if no target had been named.  The light
               source block is the same as the one above; the compiler
               keeps only this copy (23:019C jumps to 23:0270).
               */
               default:
               case FTT_NONE:
#endif
                    if (itm->type == ITEM_LIGHT) {
#ifdef GCWINNT
                         /* using a light source lights it: LIGHT does that */
#endif
                         plr->status&=~ST_RESTING;
                         plr->status2&=~ST2_MEDITATING;
                         return(cmd_light(plr,cmd));
                    }
#ifndef GCWINNT
                    else if (itm->type == ITEM_KEY) {
use_key:
                         /*
                         A key: the next word must be a direction
                         (parse_command() gives the codes 0-9 for the
                         ten directions, CMD_NORTH .. CMD_DOWN), and the
                         key is used on the exit that way.
                         */
                         plr->status&=~ST_RESTING;
                         found=parse_command(&dir,margv[words+1]);
                         if (found != 0 && dir < NDIRS) {
                              used=use_no_target(itm,usrnum,dir);
                         }
                         else {
                              used=0;
                         }
                    }
#endif
                    else {
                         used=use_no_target(itm,usrnum,cmd);
                    }
#ifdef GCWINNT
               }
               else {
                    rstrin();
                    /*
                    A key is used on an exit: the next word must be a
                    direction.  The code for that is written once, in the
                    switch below, and reached from here with a goto (the
                    original's code at 23:01AF jumps to it, 23:02A3).
                    */
                    if (itm->type == ITEM_KEY) {
                         goto use_key;
                    }
                    /* the rest of the line names the target */
                    target=find_action_target(plr->room,plr->map,margv[words+1],
                                              &type,&extra,&count,
                                              SRCH_ANYTHING);
                    /* several things matched: they have been listed */
                    if (type&FTT_MULTIPLE) {
                         terminate_multiple_matches(0);
                         return(1);
                    }
                    terminate_multiple_matches(1);
                    /* sysop debug output (SYSOP DEBUG) */
                    if (uflags[usrnum].debug) {
                         /*
                         (sic) the format has two %d but only the type is
                         passed: the second number shows whatever is on
                         the stack.
                         */
                         prf("Target type: %d, target: %d\r",type);
                         tell_user(usrnum);
                    }
                    switch (type) {
                    /*
                    Nothing usable was found (or the type is unknown): the
                    item is used as if no target had been named.  The light
                    source block is the same as the one above; the compiler
                    keeps only this copy (23:019C jumps to 23:0270).
                    */
                    default:
                    case FTT_NONE:
                         if (itm->type == ITEM_LIGHT) {
                              plr->status&=~ST_RESTING;
                              plr->status2&=~ST2_MEDITATING;
                              return(cmd_light(plr,cmd));
                         }
                         else if (itm->type == ITEM_KEY) {
use_key:
                              /*
                              A key: the next word must be a direction
                              (parse_command() gives the codes 0-9 for the
                              ten directions, CMD_NORTH .. CMD_DOWN), and the
                              key is used on the exit that way.
                              */
                              plr->status&=~ST_RESTING;
                              found=parse_command(&dir,margv[words+1]);
                              if (found != 0 && dir < NDIRS) {
                                   used=use_no_target(itm,usrnum,dir);
                              }
                              else {
                                   used=0;
                              }
                         }
                         else {
                              used=use_no_target(itm,usrnum,cmd);
                         }
                         break;
                    case FTT_USER:
                         used=use_player_target(itm,usrnum,target,cmd);
                         break;
                    case FTT_MONSTER:
                         used=use_monster_target(itm,usrnum,target,cmd);
                         break;
                    case FTT_FLOOR:
                         used=use_item_target(itm,usrnum,target,cmd);
                         break;
                    case FTT_INVENTORY:
                         used=use_item_target(itm,usrnum,target,cmd);
                         break;
                    case FTT_SPELL:
                         used=use_spell_target(itm,usrnum,target,cmd);
                         break;
                    }
               }
               /* the use may have changed the item: fetch it again (inferred) */
               itm=get_item_data(itemnum);
               if (used) {
                    /* using an item ends resting and meditating */
                    plr->status&=~ST_RESTING;
                    plr->status2&=~ST2_MEDITATING;
                    /* one use fewer (deduct_item_charge(), LJNUTIL) */
                    deduct_item_charge(usrnum,itm,&charges);
#else
                    break;
               case FTT_USER:
                    used=use_player_target(itm,usrnum,target,cmd);
                    break;
               case FTT_MONSTER:
                    used=use_monster_target(itm,usrnum,target,cmd);
                    break;
               case FTT_FLOOR:
               case FTT_INVENTORY:
                    used=use_item_target(itm,usrnum,target,cmd);
                    break;
               case FTT_SPELL:
                    used=use_spell_target(itm,usrnum,target,cmd);
                    break;
#endif
               }
          }
#ifdef GCWINNT
          else if (itm != NULL && charges == 0) {
               /* the item is there but used up */
               prf(ANSI_LTREDBLK);
               prf("There are no more uses in %s.\r",itm->name);
               tell_user(usrnum);
          }
          else if (cmd == CMD_READ) {
               /* no such item: READ looks at the thing instead */
#else
          /* the use may have changed the item: fetch it again (inferred) */
          itm=get_item_data(itemnum);
          if (used) {
               /* using an item ends resting and meditating */
#endif
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
#ifdef GCWINNT
               rc=cmd_look(plr,cmd);
#else
               /* one use fewer (deduct_item_charge(), LJNUTIL) */
               deduct_item_charge(usrnum,itm,&charges);
#endif
          }
#ifdef GCWINNT
          else {
               /*
               No such item: the room may have a command text of its own
               (WCCTEXT) that knows what USE ... means here.
               */
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL && rm->cmdtext != 0
                && perform_special_command(usrnum,rm->cmdtext)) {
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    return(1);
               }
               prf(ANSI_LTREDBLK);
               prf("You don't have %s.\r",margv[1]);
#else
     }
     else if (itm != NULL && charges == 0) {
          /* the item is there but used up */
          prf(ANSI_LTREDBLK);
          prf("There are no more uses in %s.\r",itm->name);
          tell_user(usrnum);
     }
     else if (cmd == CMD_READ) {
          /* no such item: READ looks at the thing instead */
          plr->status&=~ST_RESTING;
          plr->status2&=~ST2_MEDITATING;
          rc=cmd_look(plr,cmd);
     }
     else {
          /*
          No such item: the room may have a command text of its own
          (WCCTEXT) that knows what USE ... means here.
          */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->cmdtext != 0
           && perform_special_command(usrnum,rm->cmdtext)) {
               prf_prompt(usrnum);
#endif
               tell_user(usrnum);
#ifndef GCWINNT
               return(1);
#endif
          }
#ifndef GCWINNT
          prf(ANSI_LTREDBLK);
          prf("You don't have %s.\r",margv[1]);
          tell_user(usrnum);
#endif
     }
     return(rc);
}

/*
CAST and INVOKE: cast a spell (or, for a Kai, invoke a power) from the
player's spell book, optionally at a target.  handle_commands() (LJNCMDS)
calls it with argbase 1, the spell name being the second word ("CAST
{spell} [{target}]"); execute_input() (LJNPEND) calls it with argbase 0
for a line that starts with the name of a spell in the spell book.

Kai characters (class magery Kai) must INVOKE, everyone else must CAST;
a class with no magery has nothing to cast.  Being afraid, or bound by
Magebind/Kai Bind, stops it.  CAST with no spell name repeats the last
autocombat spell when there is one (restart_autocombat()).

The spell is looked up in the spell book, then checked for the player's
class and level (user_can_use_spell()).  With nothing after its name it
is cast without a target; otherwise the rest of the line names the
target, searched for with the kinds of target the spell allows and,
when that finds nothing, once more among everything.  A player, a
monster or a carried item can be targeted; an item on the floor or
anything else is refused.  Any running autocombat is stopped first.

Returns 1 (handled; also after a refusal, which has been shown), or 0
when the player or the class record is missing or the command code is
neither CAST nor INVOKE.
*/
int EXPORT
cmd_cast(                          /* CAST a spell or INVOKE a power       */
struct player *plr,                /*   player typing the command          */
int cmd,                           /*   CMD_CAST or CMD_INVOKE             */
int argbase)                       /*   margv[] index of the spell name    */
{
     int rc;                       /* what to return                       */
     struct class *cls;            /* the player's class                   */
     int words;                    /* words of the line the spell name took */
     int type;                     /* kind of target found (FTT_...)       */
     long target;                  /* the target found                     */
     struct spell *spl;            /* the spell to cast                    */
     struct player *tplr;          /* a player targeted                    */
     char attack;                  /* passed on to cast_user_target()      */
     int extra;                    /* find_action_target() output, unused  */
     int count;                    /* number of matches of a search        */

#ifdef GCWINNT
     argbase=argbase;
#endif
     rc=1;
#ifndef GCWINNT
     /*
     (sic) set to 1 here and set to 1 again below when the target is a
     player we are fighting, so it is always 1; the original evidently
     meant to start with 0.
     */
#endif
     attack=1;
     if (plr == NULL) {
          return(0);
     }
     /* the Flee ability makes a player too afraid to cast */
     if (plr->status2&ST2_AFRAID) {
          prf("You are too afraid!\r");
          tell_user(usrnum);
          return(rc);
     }
     /* casting is an action: no longer "just arrived", resting, meditating */
     plr->status&=~ST_JUSTARRIVED;
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return(0);
     }
     switch (cmd) {
     case CMD_INVOKE:
          /* only Kai invoke powers */
          if (cls->magery != MAGERY_KAI) {
               prf(ANSI_CLRLINE);
               if (cls->magery != MAGERY_NONE) {
                    prf("You may not invoke... You are not KAI!  "
                        "You must cast your spells.\r");
               }
               else {
                    prf("You have no powers to invoke!\r");
               }
               tell_user(usrnum);
               return(rc);
          }
          /* the Kai Bind ability blocks all powers */
          if (user_has_ability(ABL_KAIBIND,-1,plr)) {
               prf(ANSI_LTREDBLK);
               prf("Your power fails!\r");
               tell_user(usrnum);
               return(rc);
          }
          /* INVOKE typed alone */
          if (margc <= 1 && argbase == 1) {
               prf(ANSI_LTREDBLK);
               prf("Syntax: INVOKE {power} [{target}]\r");
               tell_user(usrnum);
               return(rc);
          }
          break;
     case CMD_CAST:
          /* Kai must invoke, and a class without magery has no spells */
          if (cls->magery == MAGERY_KAI) {
               prf(ANSI_CLRLINE);
               prf("You may not cast... You are KAI!  You must invoke your "
                   "powers.\r");
               tell_user(usrnum);
               return(rc);
          }
          if (cls->magery == MAGERY_NONE) {
               prf(ANSI_CLRLINE);
               prf("You have no spells to cast!\r");
               tell_user(usrnum);
               return(rc);
          }
          /* the Magebind ability blocks all spells */
          if (user_has_ability(ABL_MAGEBIND,-1,plr)) {
               prf(ANSI_LTREDBLK);
               prf("Your spell fails!\r");
               tell_user(usrnum);
               return(rc);
          }
          /*
          CAST typed alone: stop the current autocombat round and repeat
          the last autocombat spell if there is one; otherwise show the
          syntax.
          */
          if (margc == 1 && argbase == 1) {
               if (is_inside_autocombat(usrnum)) {
                    display_autocombat_broken(usrnum,FALSE);
               }
               kill_autocombat(usrnum,TRUE);
#ifdef GCWINNT
               if (!restart_autocombat(usrnum,TRUE)) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: CAST {spell} [{target}]\r");
                    tell_user(usrnum);
#else
               if (restart_autocombat(usrnum,TRUE)) {
                    return(rc);
#endif
               }
#ifndef GCWINNT
               prf(ANSI_LTREDBLK);
               prf("Syntax: CAST {spell} [{target}]\r");
               tell_user(usrnum);
#endif
               return(rc);
          }
          break;
     default:
          return(0);
     }
     /* casting gives the player away: no longer sneaking or hidden */
     plr->status&=~ST_SNEAKING;
     plr->hidden=0;
     /*
     Find the spell in the spell book.  rstrin() first puts the rest of
     the line back together so that a name of several words can match.
     The fourth argument is 1 after CAST/INVOKE and 0 for a spell name
     typed as a command; by its name it allows a partial match
     (inferred, LJNFIND).
     */
     rstrin();
     count=0;
     spl=find_spell_in_spellbook(usrnum,margv[argbase],&words,
                                 argbase == 0 ? FALSE : TRUE,&count);
     /* sysop debug output: matches, words used, spell number */
     if (uflags[usrnum].debug) {
          prf("find spell: %d/%d/%d\r",count,words,
              spl != NULL ? spl->number : -1);
          tell_user(usrnum);
     }
     /* several spells matched: they have been listed */
     if (count > 1) {
          terminate_multiple_matches(0);
          return(1);
     }
     terminate_multiple_matches(1);
     if (spl != NULL) {
          /* work on a private copy of the spell record (freed below) */
          spl=alloc_get_spell_data(spl->number);
          if (!user_can_use_spell(plr,spl)) {
               prf("You may not cast this spell.\r");
               tell_user(usrnum);
          }
          else {
               /* split the line again to see what follows the spell name */
               parsin();
               if (margc == argbase+words) {
                    /* no target named: cast it without one */
                    if (is_inside_autocombat(usrnum)) {
                         display_autocombat_broken(usrnum,FALSE);
                    }
                    kill_autocombat(usrnum,TRUE);
                    /*
                    Cast it (mode 0: typed by the player; the item code
                    in LJNUSE passes 1).  The casting routine tells the
                    players what happened (inferred).  The original
                    tests the result with nothing in either branch; the
                    compiler still emits the test and two jumps
                    (23:0887-0890), so the empty if/else stays.  The
                    same goes for the other cast_..._target() calls.
                    */
                    if (cast_no_target(spl,usrnum,0)) {
                    }
#ifndef GCWINNT
                    else {
                    }
#endif
               }
               else {
                    /*
                    Find the target among the kinds of thing the spell
                    can be cast at (get_spell_match_type() turns the
                    spell's target type into search flags).
                    */
                    rstrin();
                    target=find_action_target(plr->room,plr->map,
                                              margv[argbase+words],&type,
                                              &extra,&count,
                                              get_spell_match_type(spl));
                    if (type&FTT_MULTIPLE) {
                         terminate_multiple_matches(0);
                         free_spell_data(&spl);
                         return(1);
                    }
                    terminate_multiple_matches(1);
                    /*
                    Nothing of the right kind: search everything, so that
                    the player is told why the target is wrong rather
                    than that it is not there (purpose inferred).  This
                    time a multiple match is not refused: the flag is
                    simply cleared.
                    */
                    if (type == FTT_NONE) {
                         target=find_action_target(plr->room,plr->map,
                                                   margv[argbase+words],
                                                   &type,&extra,&count,
                                                   SRCH_ANYTHING);
                         terminate_multiple_matches(1);
                         type&=~FTT_MULTIPLE;
                    }
                    /*
                    Nothing at all.  This message block is the same as the
                    one for a hidden player below; the compiler keeps only
                    that copy (23:0987 jumps to 23:0A19).
                    */
                    if (type == FTT_NONE) {
                         prf(ANSI_LTREDBLK);
                         prf("You do not see %s here!\r",margv[argbase+words]);
                         tell_user(usrnum);
                    }
                    else if (type == FTT_USER) {
                         /* another player (target is the channel number) */
                         if (is_combatting_user(usrnum,(int)target)) {
                              attack=1;
                         }
                         if (is_inside_autocombat(usrnum)) {
                              display_autocombat_broken(usrnum,FALSE);
                         }
                         kill_autocombat(usrnum,TRUE);
                         tplr=get_player((int)target);
                         /* a hidden player cannot be targeted unseen */
                         if (tplr != NULL && tplr->hidden
                          && !(plr->status&ST_SEEHIDDEN)) {
                              prf(ANSI_LTREDBLK);
                              prf("You do not see %s here!\r",
                                  margv[argbase+words]);
                              tell_user(usrnum);
                         }
#ifdef GCWINNT
                         else if (cast_user_target(spl,usrnum,target,0,
                                                  attack)) {
#else
                         else if (cast_user_target(spl,usrnum,target,0,
                                                   attack)) {
                         }
                         else {
#endif
                         }
                    }
                    else if (type == FTT_MONSTER) {
                         /* a monster in the room */
                         if (is_inside_autocombat(usrnum)) {
                              display_autocombat_broken(usrnum,FALSE);
                         }
                         kill_autocombat(usrnum,TRUE);
                         if (cast_monster_target(spl,usrnum,target,0)) {
                         }
#ifndef GCWINNT
                         else {
                         }
#endif
                    }
                    else if (type == FTT_INVENTORY) {
                         /* an item the player carries */
                         if (is_inside_autocombat(usrnum)) {
                              display_autocombat_broken(usrnum,FALSE);
                         }
                         kill_autocombat(usrnum,TRUE);
                         if (cast_item_target(spl,usrnum,target,0)) {
#ifndef GCWINNT
                         }
                         else {
#endif
                         }
                    }
                    else if (type == FTT_FLOOR) {
                         /* spells work only on items the player carries */
                         if (is_inside_autocombat(usrnum)) {
                              display_autocombat_broken(usrnum,FALSE);
                         }
                         kill_autocombat(usrnum,TRUE);
                         prf(ANSI_LTREDBLK);
                         prf("You are not carrying %s.\r",
                             margv[argbase+words]);
                         tell_user(usrnum);
                    }
                    else {
                         /* anything else (a spell in the spell book) */
                         if (is_inside_autocombat(usrnum)) {
                              display_autocombat_broken(usrnum,FALSE);
                         }
                         kill_autocombat(usrnum,TRUE);
                         prf(ANSI_LTREDBLK);
                         prf("Why would you want to cast a spell on that?\r");
                         tell_user(usrnum);
                    }
               }
          }
          free_spell_data(&spl);
     }
     else {
          /* no spell of that name in the spell book */
          prf(ANSI_LTREDBLK);
          prf("You do not know how to cast %s.\r",margv[argbase]);
          tell_user(usrnum);
     }
     return(rc);
}

/*
QUIT (Q or QUIT, and X typed alone at the game prompt): leave the game.
The player does not leave at once: he sits down to meditate, a command
delay is added, and the ST_EXITING flag is set.  While the flag is set
execute_input() (LJNPEND) accepts nothing but BREAK from him; the game
cycle takes him out of the realm once the wait is over (inferred
from the flag's users and the message).  A mortally wounded player (no
hit points left) may not quit.

Called by handle_commands() (LJNCMDS), by execute_input() (LJNPEND) for
"x", and by mud_agent_write() (LJNMISC4) for the client request
sau:exitmud.  Returns 2 when the exit has started, 1 when the player
was refused, 0 when the player record is missing.
*/
int EXPORT
cmd_quit(                          /* start leaving the game               */
struct player *plr)                /*   player typing the command          */
{
     if (plr == NULL) {
          return(0);
     }
     /* no escaping death by quitting */
     if (plr->hp <= 0) {
          prf("You may not exit MajorMud while you are mortally wounded!\r");
          tell_user(usrnum);
          return(1);
     }
     /*
     Evaluate the text variables PAUSE_FU and FU_PAUSE if another module
     has registered them (LJNSUPP; which add-on uses them is unknown).
     */
     call_fu_pause_vars();
     /* leave any autocombat the player is in */
     if (is_inside_autocombat(usrnum)) {
          display_autocombat_broken(usrnum,FALSE);
     }
     kill_autocombat(usrnum,TRUE);
     prf("You will exit after a period of silent meditation.\r.");
     tell_user(usrnum);
     /*
     6 ticks of command delay: the time spent meditating before the
     exit (inferred).  add_delay() also turns the channel's echo off;
     with no typed lines queued it is turned back on at once.
     */
     add_delay(usrnum,6);
     if (!commands_pending(usrnum)) {
          echonu(usrnum);
     }
     /* make sure the channel's input is not locked out (onoff 0) */
     btulok(usrnum,0);
     /* leaving the game: out of hiding, no longer sneaking */
     plr->status|=ST_EXITING;
     plr->hidden=0;
     plr->status&=~ST_SNEAKING;
     /* withdraw any gang invitations the player has (NULL: all gangs) */
     clear_gang_invitations(usrnum,NULL);
     /* tell the room, with a prompt for everyone who sees it */
     prf(ANSI_CLRLINE);
     prf("%s sits down and meditates.\r",plr->firstname);
     tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
               TELL_NOCOLOR);
     return(2);
}

/*
The GET command: "GET {item}" picks up an item lying in the room, "GET
{amount} {currency}" picks up that many coins, and "GET {currency}" picks
up as many coins of that kind as the player can carry.  Called by the
command dispatcher handle_commands() (LJNCMDS) with the player's record;
the command number is not used.

What happens, in order:
  * Picking something up stops resting and meditating.
  * The player's typed words are rejoined (rstrin()), so margv[1] holds
    the whole rest of the line ("long sword", "100 gold") and item names
    with spaces work.
  * If an item of that name lies in the room (hidden ones included), it
    is taken out of the room and put into the player's inventory.  If
    he cannot take it (too heavy, no free slot, a limited item already
    in play), it goes back into the room exactly as it was (hidden or
    not, same charges).  add_item_to_inventory() has then already put
    its refusal ("You cannot carry that much!") into the output buffer,
    and this function does not send it itself.
  * Otherwise the words are taken as coins.  The player may pick up at
    most three coins per unit of carrying capacity he has left
    (maxcoins).  With an amount, the coins come from the pile in plain
    sight if it holds enough, else from the hidden pile (STASH) if that
    holds enough; the two are never combined.  Without an amount, only
    the pile in plain sight is taken.  If the coins then make the load
    too heavy, they go back one at a time (at most 500), and the amount
    reported is what he kept.
  * Finally the encumbrance and the secondary stats are recomputed,
    since the load may have changed.

Always returns 1 (the command was handled), except when the player
pointer or the room record is missing, when it returns 0.

Quirk kept from the original: with an amount, if the player can carry
no more coins at all, the amount becomes 0, the 0 coins are "taken" and
he is told "You picked up 0 ..." (the variant without an amount says
"You don't see any ..." instead).  The amount must be from 1 to 99998:
99999 itself is refused, although the syntax line does not say so.
*/
int EXPORT
cmd_get(                           /* GET: pick up an item or coins        */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command number (not used)          */
{
     int rc;                       /* result: always 1 (handled)           */
     struct item *itm;             /* the item picked up                   */
     char hidden;                  /* was the item hidden in the room?     */
     int charges;                  /* the item's remaining charges         */
     int idx;                      /* currency (CUR_...)                   */
     int found;                    /* were the coins there to pick up?     */
     struct room *rm;              /* the room the player stands in        */
     long maxwgt;                  /* most weight the player can carry     */
     int cnt;                      /* coins put back for being too heavy   */
     long itemno;                  /* number of the item picked up         */
     long amount;                  /* number of coins to pick up           */
     long maxcoins;                /* most coins he can still carry        */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     /* bending down for something ends resting and meditation */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
     /* "GET" on its own: say how to use it */
     if (margc == 1) {
          prf(ANSI_LTREDBLK);
          prf("Syntax: GET {Item Name}\r");
          tell_user(usrnum);
     }
     else {
          /* rejoin the words: margv[1] is now the rest of the line */
          rstrin();
          /* first try an item of that name lying here (even if hidden) */
          itm=remove_item_from_room(plr->room,plr->map,margv[1],&hidden,
               &charges);
          if (itm != NULL) {
               itemno=itm->number;
               /* itemno 0: the record itself is handed over, not a number */
               if (add_item_to_inventory(usrnum,0L,charges,itm)) {
                    /* taken: tell the player and the room */
                    itm=get_item_data(itemno);
                    prf(ANSI_CLRLINE);
                    prf("You took %s.\r",itm->name);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("%s picks up %s.\r",plr->firstname,itm->name);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    /*
                    He cannot take it: put it back where it was, hidden
                    or not, with its charges.  The refusal text is left
                    in the output buffer by add_item_to_inventory().
                    */
                    add_item_to_room(plr->room,plr->map,itemno,hidden,
                         charges);
               }
          }
          else {
               /*
               No such item, so the words must name coins.  Work out how
               many more he can carry: three coins for every unit of
               weight he has left after his items and his coins.
               */
               maxwgt=get_max_weight(-1,plr);
               maxcoins=(maxwgt-plr->wgt-get_coin_weight(-1,plr))*3;
               if (maxcoins < 0) {
                    maxcoins=0;
               }
               /* "GET {amount} {currency}" */
               if (margc >= 3) {
                    amount=atol(margv[1]);
                    if (amount > 0 && amount < 99999L) {
                         /* no more than he can carry */
                         if (amount > maxcoins) {
                              amount=maxcoins;
                         }
                         /* currnames[] has the plural names, "gold crowns" */
                         idx=match_string(margv[2],currnames,0);
                         if (idx != -1) {
                              found=0;
                              rm=get_room_data(plr->room,plr->map);
                              if (rm == NULL) {
                                   return(0);
                              }
                              /*
                              The same steps for each currency: take the
                              coins from the pile in plain sight, or else
                              from the hidden pile, whichever holds the
                              whole amount.
                              */
                              switch (idx) {
                              default:
                                   /*
                                   Not one of the five currencies.
                                   (The original lists this case
                                   first: its code comes first.)
                                   */
                                   internal_error("get currency",usrnum);
                                   break;
                              case CUR_COPPER:
                                   /* enough lying in plain sight? */
                                   if (rm->copper >= amount) {
                                        /* from the floor into his purse */
                                        plr->copper+=amount;
                                        rm->copper-=amount;
                                        /*
                                        Too heavy now?  Put coins back one
                                        at a time until he can carry the
                                        load, has none left, has put back
                                        500, or has nothing left of what
                                        he took.
                                        */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->copper > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->copper--;
                                             rm->copper++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   /* else enough hidden here (STASH)? */
                                   else if (rm->hidcopper >= amount) {
                                        /* hidden pile into his purse */
                                        plr->copper+=amount;
                                        rm->hidcopper-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->copper > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->copper--;
                                             rm->hidcopper++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   break;
                              case CUR_SILVER:
                                   /* enough lying in plain sight? */
                                   if (rm->silver >= amount) {
                                        /* from the floor into his purse */
                                        plr->silver+=amount;
                                        rm->silver-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->silver > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->silver--;
                                             rm->silver++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   /* else enough hidden here (STASH)? */
                                   else if (rm->hidsilver >= amount) {
                                        /* hidden pile into his purse */
                                        plr->silver+=amount;
                                        rm->hidsilver-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->silver > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->silver--;
                                             rm->hidsilver++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   break;
                              case CUR_GOLD:
                                   /* enough lying in plain sight? */
                                   if (rm->gold >= amount) {
                                        /* from the floor into his purse */
                                        plr->gold+=amount;
                                        rm->gold-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->gold > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->gold--;
                                             rm->gold++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   /* else enough hidden here (STASH)? */
                                   else if (rm->hidgold >= amount) {
                                        /* hidden pile into his purse */
                                        plr->gold+=amount;
                                        rm->hidgold-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->gold > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->gold--;
                                             rm->hidgold++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   break;
                              case CUR_PLATINUM:
                                   /* enough lying in plain sight? */
                                   if (rm->platinum >= amount) {
                                        /* from the floor into his purse */
                                        plr->platinum+=amount;
                                        rm->platinum-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->platinum > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->platinum--;
                                             rm->platinum++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   /* else enough hidden here (STASH)? */
                                   else if (rm->hidplatinum >= amount) {
                                        /* hidden pile into his purse */
                                        plr->platinum+=amount;
                                        rm->hidplatinum-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->platinum > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->platinum--;
                                             rm->hidplatinum++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   break;
                              case CUR_RUNIC:
                                   /* enough lying in plain sight? */
                                   if (rm->runic >= amount) {
                                        /* from the floor into his purse */
                                        plr->runic+=amount;
                                        rm->runic-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->runic > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->runic--;
                                             rm->runic++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   /* else enough hidden here (STASH)? */
                                   else if (rm->hidrunic >= amount) {
                                        /* hidden pile into his purse */
                                        plr->runic+=amount;
                                        rm->hidrunic-=amount;
                                        /* too heavy now?  as above */
                                        cnt=0;
                                        while (plr->wgt+get_coin_weight(-1,plr)
                                                  > maxwgt
                                         && plr->runic > 0
                                         && cnt < 500 && amount > 0) {
                                             cnt++;
                                             plr->runic--;
                                             rm->hidrunic++;
                                             amount--;
                                        }
                                        found=1;
                                   }
                                   break;
                              }
                              if (found) {
                                   /* the room's coins changed: save it */
                                   rm->changed=1;
                                   /* "You picked up 25 gold crowns" */
                                   prf(ANSI_CLRLINE);
                                   prf(ANSI_NORMAL);
                                   prf("You picked up %s %s\r",
                                        spr("%lu",amount),
                                        proper_currency_name(amount,idx));
                                   tell_user(usrnum);
                                   prf(ANSI_CLRLINE ANSI_BROWN);
                                   prf("%s picks up some %s.\r",
                                        plr->firstname,currnames[idx]);
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_HIGH,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              }
                              else {
                                   /* neither pile holds that many */
                                   prf(ANSI_NORMAL);
                                   prf("You don't see %s %s\r",
                                        spr("%lu",amount),
                                        proper_currency_name(amount,idx));
                                   tell_user(usrnum);
                              }
                         }
                         else {
                              /* the second word is not a currency */
                              prf(ANSI_LTREDBLK);
                              prf("Syntax: GET %s {Currency}\r",
                                   spr("%lu",amount));
                              tell_user(usrnum);
                         }
                    }
                    else {
                         /* the amount is not a number from 1 to 99998 */
                         prf(ANSI_LTREDBLK);
                         prf("Syntax: GET {Amount} {Currency}\r");
                         tell_user(usrnum);
                    }
               }
               /* "GET {currency}": as many as he can carry */
               else if (margc == 2) {
                    idx=match_string(margv[1],currnames,0);
                    if (idx != -1) {
                         found=0;
                         rm=get_room_data(plr->room,plr->map);
                         if (rm == NULL) {
                              return(0);
                         }
                         /* the hidden pile is left alone here */
                         switch (idx) {
                         default:
                              /*
                              Not one of the five currencies.
                              (The original lists this case
                              first: its code comes first.)
                              */
                              internal_error("get currency",usrnum);
                              break;
                         case CUR_COPPER:
                              /* all in plain sight, up to maxcoins */
                              amount=rm->copper;
                              if (amount > maxcoins) {
                                   amount=maxcoins;
                              }
                              if (amount > 0) {
                                   /* from the floor into his purse */
                                   plr->copper+=amount;
                                   rm->copper-=amount;
                                   /* too heavy now?  as above */
                                   cnt=0;
                                   while (plr->wgt+get_coin_weight(-1,plr)
                                             > maxwgt
                                    && plr->copper > 0
                                    && cnt < 500 && amount > 0) {
                                        cnt++;
                                        plr->copper--;
                                        rm->copper++;
                                        amount--;
                                   }
                                   found=1;
                              }
                              break;
                         case CUR_SILVER:
                              /* all in plain sight, up to maxcoins */
                              amount=rm->silver;
                              if (amount > maxcoins) {
                                   amount=maxcoins;
                              }
                              if (amount > 0) {
                                   /* from the floor into his purse */
                                   plr->silver+=amount;
                                   rm->silver-=amount;
                                   /* too heavy now?  as above */
                                   cnt=0;
                                   while (plr->wgt+get_coin_weight(-1,plr)
                                             > maxwgt
                                    && plr->silver > 0
                                    && cnt < 500 && amount > 0) {
                                        cnt++;
                                        plr->silver--;
                                        rm->silver++;
                                        amount--;
                                   }
                                   found=1;
                              }
                              break;
                         case CUR_GOLD:
                              /* all in plain sight, up to maxcoins */
                              amount=rm->gold;
                              if (amount > maxcoins) {
                                   amount=maxcoins;
                              }
                              if (amount > 0) {
                                   /* from the floor into his purse */
                                   plr->gold+=amount;
                                   rm->gold-=amount;
                                   /* too heavy now?  as above */
                                   cnt=0;
                                   while (plr->wgt+get_coin_weight(-1,plr)
                                             > maxwgt
                                    && plr->gold > 0
                                    && cnt < 500 && amount > 0) {
                                        cnt++;
                                        plr->gold--;
                                        rm->gold++;
                                        amount--;
                                   }
                                   found=1;
                              }
                              break;
                         case CUR_PLATINUM:
                              /* all in plain sight, up to maxcoins */
                              amount=rm->platinum;
                              if (amount > maxcoins) {
                                   amount=maxcoins;
                              }
                              if (amount > 0) {
                                   /* from the floor into his purse */
                                   plr->platinum+=amount;
                                   rm->platinum-=amount;
                                   /* too heavy now?  as above */
                                   cnt=0;
                                   while (plr->wgt+get_coin_weight(-1,plr)
                                             > maxwgt
                                    && plr->platinum > 0
                                    && cnt < 500 && amount > 0) {
                                        cnt++;
                                        plr->platinum--;
                                        rm->platinum++;
                                        amount--;
                                   }
                                   found=1;
                              }
                              break;
                         case CUR_RUNIC:
                              /* all in plain sight, up to maxcoins */
                              amount=rm->runic;
                              if (amount > maxcoins) {
                                   amount=maxcoins;
                              }
                              if (amount > 0) {
                                   /* from the floor into his purse */
                                   plr->runic+=amount;
                                   rm->runic-=amount;
                                   /* too heavy now?  as above */
                                   cnt=0;
                                   while (plr->wgt+get_coin_weight(-1,plr)
                                             > maxwgt
                                    && plr->runic > 0
                                    && cnt < 500 && amount > 0) {
                                        cnt++;
                                        plr->runic--;
                                        rm->runic++;
                                        amount--;
                                   }
                                   found=1;
                              }
                              break;
                         }
                         if (found) {
                              /* the room's coins changed: save it */
                              rm->changed=1;
                              prf(ANSI_CLRLINE);
                              prf(ANSI_NORMAL);
                              prf("You picked up %s %s\r",spr("%lu",amount),
                                   proper_currency_name(amount,idx));
                              tell_user(usrnum);
                              prf(ANSI_CLRLINE ANSI_BROWN);
                              prf("%s picks up some %s.\r",plr->firstname,
                                   currnames[idx]);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                   TRN_HIGH,TRB_ALL,TELL_PROMPT,
                                   TELL_NOCOLOR);
                         }
                         else {
                              /* none lying here (or he can carry none) */
                              prf(ANSI_NORMAL);
                              prf("You don't see any %s\r",currnames[idx]);
                              tell_user(usrnum);
                         }
                    }
                    else {
                         /* neither an item nor a currency */
                         prf(ANSI_LTREDBLK);
                         prf("You don't see %s here.\r",margv[1]);
                         tell_user(usrnum);
                    }
               }
               else {
                    /*
                    Not reached in practice: margc is at least 2 here.
                    The compiler shares this code with the case above.
                    */
                    prf(ANSI_LTREDBLK);
                    prf("You don't see %s here.\r",margv[1]);
                    tell_user(usrnum);
               }
          }
     }
     /* the load carried may have changed: recompute what depends on it */
     get_encumbrance_percent(-1,plr);
     calculate_secondary_stats(usrnum,2);
     return(rc);
}

/*
Is anyone fighting in the Colliseum?  Goes through every user channel and
returns 1 as soon as it finds a player in the game who stands in a room
of type ROOM_COLLISEUM (5), 0 when there is none.  SYSOP ARENA NORMAL
and SYSOP ARENA COMBAT (cmd_sysop(), 23:3A2B and 23:3A78) ask this before
they switch whether a death in the "arena rooms" counts, and refuse
("You cannot switch arena mode while users are currently in arena
rooms!") while anyone is there.  So the sysop command's "arena rooms"
are the Colliseum rooms, not those of type ROOM_ARENA (2).
*/
STATIC char                        /*   returns 1 if someone is there      */
arena_has_users(void)              /* anyone in a Colliseum room?          */
{
     int unum;                     /* user channel being looked at         */
     struct player *tplr;          /* that user's character                */
     struct room *rm;              /* the room the character stands in     */

     for (unum=0 ; unum < nterms ; unum++) {
          /* only players who are in the game, with a character loaded */
          if (user_is_in_game(unum)) {
               tplr=get_player(unum);
               if (tplr != NULL) {
                    /* look at the type of the room he stands in */
                    rm=get_room_data(tplr->room,tplr->map);
                    if (rm != NULL && rm->type == ROOM_COLLISEUM) {
                         return(1);
                    }
               }
          }
     }
     return(0);
}

#ifdef GCWINNT
/*
The SYSOP command: the operator's console inside the game.

An operator types SYSOP followed by a sub-command word and its
arguments.  handle_commands() (LJNCMDS) has already split the typed line
into margc and margv[], so margv[1] is the sub-command and margv[2],
margv[3] ... are its arguments.  This one function is a long if / else-if
chain with one branch per sub-command.  Most branches build their answer
with prf() and then send it to the operator with tell_user(usrnum).

Who may use it.  The caller needs the SYSOP key or the GAMEOP key
(uflags[usrnum].sysop / .gameop).  Most sub-commands then ask for one
more key whose name comes from the module's INI file (sysbufferskey,
sysgotokey ...); an empty key name means that no extra key is needed.  A
few developer tools also test devlevel / devmode and codectwinks == 78
(twinkcode); the INI meaning of those two is inferred from their names.
Without the SYSOP and GAMEOP keys the function returns 0.

Sub-commands, in code order:
     LANCE          registration and user-limit diagnostics (any player)
     (nothing)      list the sub-commands
     DEBUG          set the operator's debug level
     MONSTER        generate a monster
     DUMP           dump the active monsters (beta builds only)
     RESET          regenerate the monsters of a room or the area
     BUFFERS        statistics of the record buffers
     RELOAD         re-read the INI file and re-open the log
     INITIALIZE     rebuild the buffers
     SUMMON         conjure an item or a spell
     EXPRESS_TRAIN  jump to a room number
     GOTO           jump to a named town
     LIGHTNING      strike a player with lightning
     TRANSFER, VALUES, EMULATE, NOEMULATE   developer tools
     STATUS         show a player or a room
     DISBAND, DISABLE, ENABLE, GANGSIZE     gang maintenance
     SPEAK, ARENA   broadcast a line; show or switch the arena mode
     GOD            edit another player
     LIST, REPORT   lists and reports        MAP   draw the nearby map
     CONFIGURE      show or change run-time settings
     TWEAK          edit the operator's own character (developer)

Returns: 1 when the command was handled (also after most errors), 0 when
the caller holds neither key, and 2 for LIST GANG and REPORT, whose
routines draw their own screen (inferred from the dispatcher: execute_input
tests for 2 and then sends no prompt).

Side effects: whatever the sub-command changes in the game.  Every
sub-command typed with a word after SYSOP is logged to the MMLOG file when
logsyscmds is on.

Registration.  The LANCE sub-command prints the BBS registration number
(bturno), the user limit and the demo-mode state.  GOTO checks
is_addon_activated() before it moves anybody to an add-on town.  Both
are kept exactly as the original has them.

Security note (defensive): LANCE runs before the key test, so any player
can read the registration number.  The fix is to move the branch below
the test.  The GOD and TWEAK branches rewrite player records and should
stay behind their keys.
*/
#else
/*
The SYSOP command: the operator's console inside the game.

An operator types SYSOP followed by a sub-command word and its
arguments.  handle_commands() (LJNCMDS) has already split the typed line
into margc and margv[], so margv[1] is the sub-command and margv[2],
margv[3] ... are its arguments.  This one function is a long if / else-if
chain with one branch per sub-command.  Most branches build their answer
with prf() and then send it to the operator with tell_user(usrnum).

Who may use it.  The caller needs the SYSOP key or the GAMEOP key
(uflags[usrnum].sysop / .gameop).  Most sub-commands then ask for one
more key whose name comes from the module's INI file (sysbufferskey,
sysgotokey ...); an empty key name means that no extra key is needed.  A
few developer tools also test devlevel / devmode and codectwinks == 78
(twinkcode); the INI meaning of those two is inferred from their names.
Without the SYSOP and GAMEOP keys the function returns 0.

Sub-commands, in code order:
     LANCE          registration and user-limit diagnostics (any player)
     (nothing)      list the sub-commands
     DEBUG          set the operator's debug level
     MONSTER        generate a monster
     DUMP           dump the active monsters (beta builds only)
     RESET          regenerate the monsters of a room or the area
     BUFFERS        statistics of the record buffers
     RELOAD         re-read the INI file and re-open the log
     INITIALIZE     rebuild the buffers
     SUMMON         conjure an item or a spell
     EXPRESS_TRAIN  jump to a room number
     GOTO           jump to a named town
     LIGHTNING      strike a player with lightning
     TRANSFER, VALUES, EMULATE, NOEMULATE   developer tools
     STATUS         show a player or a room
     DISBAND, DISABLE, ENABLE, GANGSIZE     gang maintenance
     SPEAK, ARENA   broadcast a line; show or switch the arena mode
     GOD            edit another player
     LIST, REPORT   lists and reports        MAP   draw the nearby map
     CONFIGURE      show or change run-time settings
     TWEAK          edit the operator's own character (developer)

Returns: 1 when the command was handled (also after most errors), 0 when
the caller holds neither key, and 2 for LIST GANG and REPORT, whose
routines draw their own screen (inferred from the dispatcher: execute_input
tests for 2 and then sends no prompt).

Side effects: whatever the sub-command changes in the game.  Every
sub-command typed with a word after SYSOP is logged to the MMLOG file when
logsyscmds is on.

Registration.  The LANCE sub-command prints the BBS registration number
(bturno), the user limit and the demo-mode state.  GOTO checks
is_addon_activated() before it moves anybody to an add-on town.  Both
are kept exactly as the original has them.

Security note (defensive): LANCE runs before the key test, so any player
can read the registration number.  The fix is to move the branch below
the test.  The GOD and TWEAK branches rewrite player records and should
stay behind their keys.

Build note: this function compiles to the original's exact bytes.
Many branches below end the same way (an "add sp" after a call, or
"prf(...); tell_user(usrnum);"), and the compiler keeps one copy of
such an ending and turns the others into jumps to it, choosing the kept
copies for the whole function at once.  The jumps it leaves behind,
unreachable, show how the original was written, and this source follows
them: every branch simply falls through to the one "return(rc);" at the
end (the only other returns, "return(1)" and "return(0)", give another
answer); RESET ROOM uses the prompt shared by all of RESET; each GOTO
refusal and the list of places send their own prompt; and TWEAK CLEAR
declares its own work variables.  The same behaviour written another
way (an early "return(rc);" in a branch, for example) compiles to other
kept copies and does not match.

The function is too large for BC 4.52's global register allocation (its
working tables would pass 64 KB).  The compiler then quietly gives up
and drops dead-code elimination and global register allocation, for this
function and for the rest of the file (confirmed with a copy of the
compiler that skips the check; see the note above cmd_drop()).  That is
why the unreachable jumps stay in the code and why the function saves SI
and DI without using them.
*/
#endif
int EXPORT
cmd_sysop(                         /* SYSOP command and its sub-commands   */
struct player *plr,                /*   the sysop giving the command       */
int cmd)                           /*   command code (CMD_SYSOP, unused)   */
{
     long twinkcode;
     int rc;
     struct item *itm;
     struct spell *spl;
     int cnt;
     struct player *tplr;
     unsigned long lnum;
     int num;

     /*
     rc is the answer for the dispatcher: 1 = handled, 0 = not handled, 2 =
     handled and no prompt wanted.
     */
     rc=1;
     /*
     The developer code that codectwinks (from the INI file) must equal for
     DEBUG, MONSTER, SUMMON, EXPRESS_TRAIN and TWEAK.
     */
     twinkcode=78L;
     /* No player record behind this channel: nothing to do. */
     if (plr == NULL) {
          return(0);
     }
     /*
     SYSOP LANCE: a diagnostic page. (sic) It runs before the key test, so it
     answers every player; the chain below then continues, and an operator also
     gets "Command not recognized."
     */
     if (margc == 2 && sameas(margv[1],"lance")) {
          /* tv: index of the BBS text variable TCP_IP. */
          int tv;

          /* Say so when this copy runs as a demo. */
          if (demomode) {
               prf("Demo mode enabled");
          }
          /* The BBS registration number. */
          prf("Reg# %s\r",bturno);
          /* The number of users the game accepts (maxingame). */
          prf("Lcon %d\r",maxingame);
          /*
          When the BBS defines a TCP_IP text variable, show what its routine
          returns, and note a sub-BBS.
          */
          tv=findtvar("TCP_IP");
          if (tv != -1 && txtvars[tv].varrou != NULL) {
               prf("IP: :%s:\r",(*txtvars[tv].varrou)());
               if (subbbs) {
                    prf("SBBS Active\r");
               }
          }
          /* The hit-point level at which a character dies. */
          prf("Death Setting: %d\r",deathhp);
          tell_user(usrnum);
     }
     /* Everybody below needs the SYSOP key or the GAMEOP key. */
     if (uflags[usrnum].sysop == 0 && uflags[usrnum].gameop == 0) {
          rc=0;
     }
     /*
     SYSOP alone: list the sub-commands. The first nine are open to every
     operator.
     */
     else if (margc == 1) {
          prf("Available SYSOP sub-commands (all preceded by SYSOP):\r");
          prf("  BUFFERS   -- Statistics on the memory buffers used "
              "[Clear/Save]\r");
          prf("  STATUS    -- View the status of another user or room [SYS "
              "STAT ROOM n]\r");
          prf("  MAP       -- Display a generated map of this area\r");
          prf("  GOD       -- Modify certain parameters of other players\r");
          prf("  LIST      -- List things such as USERS\r");
          prf("  REPORT    -- Various Game reports\r");
          prf("  LIGHTNING -- Force lightning to strike a user\r");
          prf("  GOTO      -- Teleport yourself to named locations\r");
          prf("  RELOAD    -- Reload settings from wccmmud.ini\r");
          /* The rest are for the SYSOP key only. */
          if (uflags[usrnum].sysop) {
               prf("  INITIALIZE-- Re-initialize MajorMUD buffers\r");
               prf("  CONFIGURE -- Configure runtime parameters\r");
               prf("  RESET     -- Reset room or area monster generation\r");
               prf("  DISBAND   -- Disband a gang\r");
               prf("  DISABLE   -- Remove a gang from the topten gangs\r");
               prf("  ENABLE    -- Allow a gang back onto the topten gangs\r");
               prf("  GANGSIZE  -- Adjust gang size\r");
               prf("  ARENA     -- Change the status of the arenas\r");
          }
          /* Send the list. */
          tell_user(usrnum);
     }
     else {
          /*
          Log the command (user id and the typed line) when the INI file asks
          for it. rstrin() puts the raw line back in input; parsin() splits it
          again.
          */
          if (logsyscmds) {
               rstrin();
#ifdef GCWINNT
               MMLog("Sysop Command by %s: %s\r\n",plr->userid,input);
#else
               mmlog("Sysop Command by %s: %s\r\n",plr->userid,input);
#endif
               parsin();
          }
          /*
          SYSOP DEBUG [OFF | ON | PARTIAL | BUFFERS]: set the operator's debug
          level. Needs the SYSOP key, devlevel 1 and the developer code. Alone
          it flips between off and on.
          */
          if (uflags[usrnum].sysop && devlevel == 1
           && sameto(margv[1],"debug") && codectwinks == twinkcode) {
               if (margc == 2) {
                    uflags[usrnum].debug=!uflags[usrnum].debug;
               }
               else if (margc >= 3) {
                    if (sameto(margv[2],"off")) {
                         uflags[usrnum].debug=DBG_OFF;
                    }
                    else if (sameto(margv[2],"on")) {
                         uflags[usrnum].debug=DBG_ON;
                    }
                    else if (sameto(margv[2],"partial")) {
                         uflags[usrnum].debug=DBG_PARTIAL;
                    }
                    else if (sameto(margv[2],"buffers")) {
                         uflags[usrnum].debug=DBG_BUFFERS;
                    }
               }
               /* Report the level now in force. */
               prf("Sysop debug mode set to %d\r",uflags[usrnum].debug);
               tell_user(usrnum);
          }
          /*
          SYSOP MONSTER [number [room [map [minlevel [maxlevel]]]]]: make a
          monster appear. Not in demo mode; needs the SYSOP key and the
          developer code. Missing arguments default to the operator's room and
          map and the level range 0 to 9999.
          */
          else if (!demomode && uflags[usrnum].sysop
           && sameto(margv[1],"monster") && codectwinks == twinkcode) {
               /*
               No number: generate_monster() is given monster 0 (a random one,
               inferred).
               */
               if (margc == 2) {
                    generate_monster(plr->room,plr->map,-1,0L,0,9999,-1,0,1);
               }
               /* MONSTER <number>. */
               else if (margc == 3) {
                    generate_monster(plr->room,plr->map,-1,
                                    (long)atoi(margv[2]),
                                     0,9999,-1,0,1);
               }
               /* MONSTER <number> <room>. */
               else if (margc == 4) {
                    generate_monster(atol(margv[3]),plr->map,-1,
                                     (long)atoi(margv[2]),0,9999,-1,0,1);
               }
               /* MONSTER <number> <room> <map>. */
               else if (margc == 5) {
                    generate_monster(atol(margv[3]),atol(margv[4]),-1,
                                     (long)atoi(margv[2]),0,9999,-1,0,1);
               }
               /* MONSTER <number> <room> <map> <min level>. */
               else if (margc == 6) {
                    generate_monster(atol(margv[3]),atol(margv[4]),-1,
                                     (long)atoi(margv[2]),atoi(margv[5]),9999,
                                     -1,0,1);
               }
               /* MONSTER <number> <room> <map> <min level> <max level>. */
               else if (margc == 7) {
                    generate_monster(atol(margv[3]),atol(margv[4]),-1,
                                     (long)atoi(margv[2]),atoi(margv[5]),
                                     atoi(margv[6]),-1,0,1);
               }
               /* Any other word count: show the syntax. */
               else {
                    prf("Syntax: SYSOP MONSTER <number> <room> <map> <min "
                        "level> <max level>\n");
                    tell_user(usrnum);
               }
          }
          /*
          SYSOP DUMP: write the active monsters to the log. strstr() makes it
          work only when the version text contains "beta", so it does nothing
          in the released 1.11p.
          */
          else if (sameto(margv[1],"dump") && uflags[usrnum].sysop
           && strstr("1.11p","beta") != NULL) {
               dump_active_monster_stats();
               dump_active_monsters();
          }
          /*
          SYSOP RESET [ROOM <room> [map] | AREA | EXPERIENCE]: make monsters
          regenerate. Needs the SYSOP key and the key named by sysrstrooms.
          */
          else if (sameto(margv[1],"reset") && uflags[usrnum].sysop
           && haskey(sysrstrooms)) {
               /*
               RESET ROOM <room> [map]: a room, on the operator's map unless a
               map is given.
               */
               if (margc > 3 && sameas(margv[2],"room")) {
                    if (margc == 4) {
                         reset_room_monster_gen((long)atoi(margv[3]),plr->map,
                                                0);
                         prf("Done\r");
                    }
                    else {
                         reset_room_monster_gen((long)atoi(margv[3]),
                                                (long)atoi(margv[4]),0);
                         prf("Done\r");
                    }
               }
#ifdef GCWINNT
               /* Exactly one argument: ROOM, AREA or EXPERIENCE. */
               else if (margc == 3) {
                    if (sameas(margv[2],"room")) {
                         reset_room_monster_gen(plr->room,plr->map,0);
                         prf("Done\r");
                    }
                    else if (sameas(margv[2],"area")) {
#else
               /* Exactly one argument that is not ROOM: AREA or EXPERIENCE. */
               else if (margc == 3 && !sameas(margv[2],"room")) {
                    if (sameas(margv[2],"area")) {
#endif
                         /*
                         RESET AREA: the last argument 1 asks for the whole
                         area (inferred) instead of one room.
                         */
                         reset_room_monster_gen(plr->room,plr->map,1);
                         prf("Done\r");
                    }
                    /*
                    RESET EXPERIENCE: toggle the "new experience format" flag
                    on the operator's own record. If set: clear it and zero
                    both experience counters. If not set: convert the
                    experience with restructure_experience() and mark it.
                    */
                    else if (sameas(margv[2],"experience")) {
                         if (plr->flags&PF_NEWEXP) {
                              plr->expbil=0L;
                              plr->exprem=0L;
                              prf("Done - Exp flag Unmarked\r");
                              plr->flags&=~PF_NEWEXP;
                         }
                         else {
                              prf("Done - Exp flag marked - Exp "
                                  "restructured\r");
                              restructure_experience(plr);
                              plr->status2|=ST2_EXPMARKED;
                         }
                    }
                    /* Any other word: show the syntax. */
                    else {
                         prf("Syntax: SYSOP RESET <room/area>\r");
                    }
               }
#ifdef GCWINNT
               /*
               RESET alone: regenerate the operator's own room.
               */
#else
               /*
               RESET alone (or RESET ROOM without a number): regenerate the
               operator's own room.
               */
#endif
               else {
                    reset_room_monster_gen(plr->room,plr->map,0);
                    prf("Done\r");
               }
               /* One prompt for every RESET result. */
               tell_user(usrnum);
          }
          /*
          SYSOP BUFFERS [CLEAR | SAVE [n]]: statistics of the record buffers.
          CLEAR zeroes the counters; SAVE shows them and then writes the
          buffers out (n is passed on). Needs the key in sysbufferskey, if one
          is set.
          */
          else if (sameto(margv[1],"buffers")
           && (sysbufferskey[0] == '\0' || haskey(sysbufferskey))) {
               if (margc == 3 && sameto(margv[2],"clear")) {
                    clear_statistics();
                    display_buffer_statistics();
               }
               else if (margc >= 3 && sameto(margv[2],"save")) {
                    display_buffer_statistics();
                    save_buffers(margc == 4 ? atoi(margv[3]) : 0);
               }
               else {
                    display_buffer_statistics();
               }
          }
          /*
          SYSOP RELOAD: read the INI file again, then close and re-open the log
          so a changed log name or switch takes effect.
          */
          else if (sameto(margv[1],"reload")) {
               load_mud_ini();
               close_mmlog();
               open_mmlog();
               prf("INI Settings reloaded.\r");
               tell_user(usrnum);
          }
          /*
          SYSOP INITIALIZE [rate [RECOVER]]: rebuild the buffers. SYSOP key
          only. Without a rate the current one stays; with RECOVER the second
          argument is 1 (recovery form, inferred).
          */
          else if (sameto(margv[1],"initialize") && uflags[usrnum].sysop) {
               if (margc == 2) {
                    reinitialize_buffers(0,0);
               }
               else if (margc == 3) {
                    /* The rate must be a non-zero number. */
                    cnt=atoi(margv[2]);
                    if (cnt != 0) {
                         reinitialize_buffers(cnt,0);
                    }
                    else {
                         prf("Syntax: SYSOP INITIALIZE {rate} [RECOVER]\r");
                         tell_user(usrnum);
                    }
               }
               else if (margc == 4) {
                    /* With RECOVER it must be a positive number. */
                    cnt=atoi(margv[2]);
                    if (cnt > 0) {
                         if (sameto(margv[3],"recover")) {
                              reinitialize_buffers(cnt,1);
                         }
                         else {
                              reinitialize_buffers(cnt,0);
                         }
                    }
                    else {
                         prf("Syntax: SYSOP INITIALIZE {rate} [RECOVER]\r");
                         tell_user(usrnum);
                    }
               }
          }
          /*
          SYSOP SUMMON <name>: conjure an item into the pack, or else a spell
          into the spell book. SYSOP key and the developer code needed. The
          record is flagged (immortal=1) as edited by an operator.
          */
          else if (uflags[usrnum].sysop && sameto(margv[1],"summon")
           && margc > 2 && codectwinks == twinkcode) {
               rstrin();
               /* Look the name up among the items; cnt counts the matches. */
               itm=get_item_from_name(margv[2],NULL,&cnt);
               if (itm != NULL) {
                    plr->immortal=1;
                    prf("%s conjured.\r",itm->name);
                    add_item_to_inventory(usrnum,0L,-2,itm);
               }
               else {
                    /* Not an item: try the spells. */
                    spl=get_spell_from_name(margv[2]);
                    if (spl != NULL) {
                         plr->immortal=1;
                         prf("%s conjured.\r",spl->name);
                         add_spell_to_spellbook(usrnum,spl->number);
                    }
                    /* Nothing matched at all. */
                    else if (cnt == 0) {
                         prf("No item or spell by that name exists!\r");
                         tell_user(usrnum);
                    }
               }
          }
          /*
          SYSOP EXPRESS_TRAIN <room> [map]: move the operator to a room number.
          SYSOP key and the developer code needed. Nothing is printed.
          */
          else if (uflags[usrnum].sysop && sameto(margv[1],"express_train")
           && margc > 2 && codectwinks == twinkcode) {
               /*
               lnum is the destination room; only positive numbers are
               accepted.
               */
               lnum=atol(margv[2]);
               if (lnum > 0) {
                    /*
                    The map is the one given, or the operator's own when it is
                    missing or below 1.
                    */
                    if (margc > 3) {
                         num=atoi(margv[3]);
                         if (num < 1) {
                              num=(int)plr->map;
                         }
                    }
                    else {
                         num=(int)plr->map;
                    }
                    /*
                    Stop dragging anybody and stop following anybody, then
                    move.
                    */
                    plr->dragging=-1;
                    stop_following(usrnum,-1);
                    set_user_location(usrnum,lnum,(long)num,0);
               }
          }
          /*
          SYSOP GOTO <place>: move the operator to a named place. Not in demo
          mode; needs the key in sysgotokey, if one is set.
          */
          else if (!demomode && sameto(margv[1],"goto") && margc > 2
           && (sysgotokey[0] == '\0' || haskey(sysgotokey))) {
               /* Leave any drag or follow first. */
               plr->dragging=-1;
               stop_following(usrnum,-1);
               /* No jumping out of a fight. */
               if (is_inside_autocombat(usrnum) || is_being_attacked(usrnum)) {
                    prf("You may not be in autocombat when you do that.\r");
                    tell_user(usrnum);
               }
               /* No jumping during a PVP retaliation period. */
               else if (is_in_retaliation(usrnum)) {
                    prf("You may not teleport during a PVP retaliation "
                        "period.\r");
                    tell_user(usrnum);
               }
               /* Newhaven: room 2150 of map 1. */
               else if (sameto(margv[2],"newhaven")) {
                    set_user_location(usrnum,2150L,1L,0);
               }
               /*
               Silvermere: the reincarnation room (reincroom, from the INI
               file) of map 1.
               */
               else if (sameto(margv[2],"silvermere")) {
                    set_user_location(usrnum,reincroom,1L,0);
               }
               /* Support (SYSOP key only): room 164 of map 1. */
               else if (sameto(margv[2],"support") && uflags[usrnum].sysop) {
                    set_user_location(usrnum,164L,1L,0);
               }
               /*
               The three add-on towns. is_addon_activated(n) says whether the
               add-on has been bought; if not, the operator is told which one
               is missing. RHUDAUR is add-on 2: room 2519 of map 2.
               */
               else if (sameto(margv[2],"rhudaur")) {
                    if (is_addon_activated(2L)) {
                         set_user_location(usrnum,2519L,2L,0);
                    }
                    else {
                         prf(ANSI_CLRLINE);
                         prf("%sYou must purchase the %s%s%s before you may "
                             "move through this exit.\r",
                             ANSI_GREY,ANSI_WHITE,
                             get_addon_name(2L),ANSI_GREY);
                         tell_user(usrnum);
                    }
               }
               /* KHAZARAD is add-on 6: room 1249 of map 6. */
               else if (sameto(margv[2],"khazarad")) {
                    if (is_addon_activated(6L)) {
                         set_user_location(usrnum,1249L,6L,0);
                    }
                    else {
                         prf(ANSI_CLRLINE);
                         prf("%sYou must purchase the %s%s%s before you may "
                             "move through this exit.\r",
                             ANSI_GREY,ANSI_WHITE,
                             get_addon_name(6L),ANSI_GREY);
                         tell_user(usrnum);
                    }
               }
               /* LOSTCITY is add-on 16: room 426 of map 16. */
               else if (sameto(margv[2],"lostcity")) {
                    if (is_addon_activated(16L)) {
                         set_user_location(usrnum,426L,16L,0);
                    }
                    else {
                         prf(ANSI_CLRLINE);
                         prf("%sYou must purchase the %s%s%s before you may "
                             "move through this exit.\r",
                             ANSI_GREY,ANSI_WHITE,
                             get_addon_name(16L),ANSI_GREY);
                         tell_user(usrnum);
                    }
               }
               /* Unknown place: list the places. */
               else {
                    prf("Current GOTO locations: NEWHAVEN, SILVERMERE, "
                        "SUPPORT, RHUDAUR,\r");
                    prf("                        KHAZARAD, LOSTCITY\r");
                    tell_user(usrnum);
               }
          }
          /*
          SYSOP LIGHTNING <user>: strike a player with lightning for 25% to 50%
          of his maximum hit points. Not in demo mode; needs the key in
          syslightkey, if one is set. The victim must be at legal level 5
          (get_legal_level, evil side, inferred) unless the INI switch lightevy
          allows everybody.
          */
          else if (!demomode && sameto(margv[1],"lightning")
           && (syslightkey[0] == '\0' || haskey(syslightkey))) {
               if (margc > 2) {
                    /*
                    Find the player by number or name; -2 means the kernel has
                    already answered (several matches), so stop quietly.
                    */
                    num=get_user_number(margv[2],0);
                    if (num == -2) {
                         return(1);
                    }
                    if (num >= 0 && num < nterms) {
                         tplr=get_player(num);
                         if (tplr != NULL
                          && (lightevy || get_legal_level(tplr->evil) == 5)) {
                              /*
                              dmg: the damage; wasup: was the victim conscious
                              before; lo, hi: the damage range.
                              */
                              int dmg;
                              char wasup;
                              int lo,hi;

                              wasup=0;
                              /*
                              The range is 25% to 50% of maximum hit points; lo
                              is kept at or below hi.
                              */
                              lo=(int)(((long)tplr->maxhp*25L)/100L);
                              hi=(int)(((long)tplr->maxhp*50L)/100L);
                              if (lo > hi) {
                                   lo=hi;
                              }
                              /* dmg = a random number from lo to hi. */
                              dmg=genrdn(0,hi-lo+1);
                              dmg+=lo;
                              /*
                              Remember whether the victim was above 0 hit
                              points.
                              */
                              if (tplr->hp > 0) {
                                   wasup=1;
                              }
                              /* Hit him, and tell him in yellow. */
                              tplr->hp-=dmg;
                              prf(ANSI_CLRLINE ANSI_YELLOW);
                              prf("A bolt of lightning from the heavens "
                                  "strikes you for %d points damage!\r",
                                  dmg);
                              tell_user(num);
                              /* Tell everybody else in the room. */
                              prf(ANSI_CLRLINE ANSI_YELLOW);
                              prf("A bolt of lightning just struck %s!\r",
                                  tplr->firstname);
                              tell_room(tplr->map,tplr->room,num,-1,TRN_ALWAYS,
                                        TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                              /*
                              A conscious victim now below 0 hit points: stop
                              resting and meditating and knock him out.
                              */
                              if (wasup && tplr->hp < 0) {
                                   tplr->status&=~ST_RESTING;
                                   tplr->status2&=~ST2_MEDITATING;
                                   knock_out_user(-1,tplr);
                              }
                              /*
                              Notify the BBS operators who was struck and by
                              whom.
                              */
                              shocst("MajorMUD - "
                                     "Notice","Lightning struck: %s by %s",
                                     tplr->firstname,plr->userid);
                              prf("Done\r");
                              tell_user(usrnum);
                         }
                         else {
                              /*
                              The victim does not qualify (or is not playing).
                              */
                              prf("You may not lightning that user.\r");
                              tell_user(usrnum);
                         }
                    }
               }
               else {
                    /* No user given: show the syntax. */
                    prf("SYSOP LIGHTNING <userid>\r");
                    tell_user(usrnum);
               }
          }
          /*
          SYSOP TRANSFER (developer level 1, SYSOP key): show the last line
          this operator typed.
          */
          else if (devlevel == 1 && uflags[usrnum].sysop
           && sameto(margv[1],"transfer")) {
               prf("Info: %s\r",ustate[usrnum].lastinput);
               tell_user(usrnum);
          }
          /*
          SYSOP VALUES [user] (developer level 2, SYSOP key): display the
          combat attack values of a player, by default the operator himself.
          atktype and atkmove are first set to 5 ("normal", per MAJORMUD.H).
          */
          else if (devlevel == 2 && uflags[usrnum].sysop
           && sameto(margv[1],"values")) {
               atktype=atkmove=5;
               /* The user is given as a user number, or by name below. */
#ifdef GCWINNT
               if (margc > 2) {
                    lnum=atol(margv[2]);
               }
               else {
                    lnum=usrnum;
               }
#else
               lnum=(margc > 2) ? atol(margv[2]) : usrnum;
#endif
               if (lnum > 0 && lnum < nterms) {
                    display_attack_values((int)lnum);
               }
               else {
                    num=get_user_number(margv[2],0);
                    if (num == -2) {
                         return(1);
                    }
                    if (num >= 0) {
                         display_attack_values(num);
                    }
                    else {
                         prf("Cannot find user %s\r",margv[2]);
                         tell_user(usrnum);
                    }
               }
          }
          /*
          SYSOP STATUS [ROOM <room> [map] | <user>]: show a player's status
          page or the data of a room. Not in demo mode; needs the key in
          sysstatkey, if one is set. With no argument it describes the
          operator's own surroundings (room 0, map 0 means "here", inferred).
          */
          else if (!demomode && sameto(margv[1],"status")
           && (sysstatkey[0] == '\0' || haskey(sysstatkey))) {
               if (margc > 2) {
                    /* STATUS ROOM <room> [map]: the map defaults to 1. */
                    if (sameas(margv[2],"room") && margc > 3) {
                         lnum=atol(margv[3]);
                         if (margc == 5) {
                              num=atoi(margv[4]);
                         }
                         else {
                              num=1;
                         }
                         display_debug_room_stats(lnum,(long)num,usrnum);
                    }
                    /* STATUS <user>: a channel number or a name. */
                    else {
                         lnum=atol(margv[2]);
                         if (lnum > 0 && lnum < nterms) {
                              show_status((int)lnum);
                         }
                         else {
                              num=get_user_number(margv[2],0);
                              if (num == -2) {
                                   return(1);
                              }
                              if (num >= 0) {
                                   show_status(num);
                              }
                              else {
                                   prf("Cannot find user %s\r",margv[2]);
                                   tell_user(usrnum);
                              }
                         }
                    }
               }
               else {
                    display_debug_room_stats(0L,0L,usrnum);
               }
          }
          /*
          SYSOP DISBAND <gang>: dissolve a gang. Not in demo mode; needs the
          SYSOP key or the key in sysdisbandkey. The gang is flagged disbanded
          and to be deleted; it goes at the next cleanup.
          */
          else if (!demomode && sameto(margv[1],"disband")
           && (uflags[usrnum].sysop
            || (sysdisbandkey[0] != '\0' && haskey(sysdisbandkey)))) {
               prf(ANSI_CLRLINE);
               if (margc == 2) {
                    prf("Syntax: SYSOP DISBAND <gangname>\r");
               }
               else {
                    struct gang *gng;

                    /*
                    rstrin() restores the typed line so the gang name keeps its
                    case.
                    */
                    rstrin();
                    gng=get_gang_data(margv[2]);
                    if (gng != NULL) {
                         gng->flags|=GF_DISBANDED;
                         gng->flags|=GF_DELETE;
                         gng->modified=1;
                         prf("Gang %s has been disbanded and will be deleted "
                             "at cleanup.\r",
                             margv[2]);
                    }
                    else {
                         prf("Gang %s not found.\r",margv[2]);
                    }
               }
               /* One prompt for every result of the command. */
               tell_user(usrnum);
          }
          /*
          SYSOP SPEAK <text>: a line from the heavens to everybody in the game.
          Needs the key in sysspeakkey, if one is set.
          */
          else if (sameto(margv[1],"speak")
           && (sysspeakkey[0] == '\0' || haskey(sysspeakkey))) {
               rstrin();
               prf(ANSI_CLRLINE);
               prf("%s\r",margv[2]);
               tell_game(usrnum,TGM_ALL,TELL_PROMPT,maxclr+1);
               prf("You have spoken.\r");
               tell_user(usrnum);
          }
          /*
          SYSOP ARENA [STATUS | NORMAL | COMBAT]: show or switch the arena
          mode. Not in demo mode; SYSOP key only. In normal mode (arenasafe)
          death in an arena room does not count. The mode cannot change while
          somebody is in an arena room.
          */
          else if (!demomode && sameto(margv[1],"arena")
           && uflags[usrnum].sysop) {
               prf(ANSI_CLRLINE);
               /* No word, or STATUS: report the mode. */
               if (margc == 2 || (margc == 3 && sameto(margv[2],"status"))) {
                    if (arenasafe) {
                         prf("Arena rooms are in normal mode (death does not "
                             "count)\r");
                    }
                    else {
                         prf("Arena rooms are in combat mode (death DOES "
                             "count)\r");
                    }
               }
               /* NORMAL or COMBAT: switch if allowed. */
               else if (margc == 3) {
                    if (sameto(margv[2],"normal")) {
                         if (arenasafe) {
                              prf("Arena rooms are already in normal mode.\r");
                         }
                         else if (arena_has_users()) {
                              prf("You cannot switch arena mode while users "
                                  "are currently in arena rooms!\r");
                         }
                         else {
                              arenasafe=1;
                              prf("Arena rooms are now in normal mode (death "
                                  "does not count)\r");
                         }
                    }
                    else if (sameto(margv[2],"combat")) {
                         if (arenasafe) {
                              if (arena_has_users()) {
                                   prf("You cannot switch arena mode while "
                                       "users are currently in arena "
                                       "rooms!\r");
                              }
                              else {
                                   arenasafe=0;
                                   prf("Arena rooms are now in combat mode "
                                       "(death DOES count)\r");
                              }
                         }
                         else {
                              prf("Arena rooms are already in combat mode.\r");
                         }
                    }
                    else {
                         prf("Syntax: SYSOP ARENA [status/normal/combat]\r");
                    }
               }
               else {
                    prf("Syntax: SYSOP ARENA [status/normal/combat]\r");
               }
               /* One prompt for every ARENA answer. */
               tell_user(usrnum);
          }
          /*
          SYSOP DISABLE <gang>: keep a gang off the top gangs list (flag set).
          Not in demo mode; SYSOP key and the key named by sysdisgangs.
          */
          else if (!demomode && sameto(margv[1],"disable")
           && uflags[usrnum].sysop && haskey(sysdisgangs)) {
               prf(ANSI_CLRLINE);
               if (margc == 2) {
                    prf("Syntax: SYSOP DISABLE <gangname>\r");
               }
               else {
                    struct gang *gng;

                    rstrin();
                    gng=get_gang_data(margv[2]);
                    if (gng != NULL) {
                         gng->flags|=GF_HIDDEN;
                         gng->modified=1;
                         prf("Gang %s has been disabled and will not appear "
                             "on the top gangs.\r",
                             margv[2]);
                    }
                    else {
                         prf("Gang %s not found.\r",margv[2]);
                    }
               }
               /* One prompt for every result of the command. */
               tell_user(usrnum);
          }
          /*
          SYSOP ENABLE <gang>: put a disabled gang back on the top gangs list.
          */
          else if (!demomode && sameto(margv[1],"enable")
           && uflags[usrnum].sysop && haskey(sysdisgangs)) {
               prf(ANSI_CLRLINE);
               if (margc == 2) {
                    prf("Syntax: SYSOP ENABLE <gangname>\r");
               }
               else {
                    struct gang *gng;

                    rstrin();
                    gng=get_gang_data(margv[2]);
                    if (gng != NULL) {
                         gng->flags&=~GF_HIDDEN;
                         gng->modified=1;
                         prf("Gang %s has been enabled and will appear on the "
                             "top gangs listing again.\r",
                             margv[2]);
                    }
                    else {
                         prf("Gang %s not found.\r",margv[2]);
                    }
               }
               /* One prompt for every result of the command. */
               tell_user(usrnum);
          }
          /*
          SYSOP GANGSIZE <n> <gang>: set the member count of a gang. Not in
          demo mode; SYSOP key only. n may not be 0.
          */
          else if (!demomode && sameto(margv[1],"gangsize")
           && uflags[usrnum].sysop) {
               if (margc < 4) {
                    prf("Syntax: SYSOP GANGSIZE <n> <gangname>\r");
               }
               else {
                    struct gang *gng;

                    rstrin();
                    gng=get_gang_data(margv[3]);
                    num=atoi(margv[2]);
                    if (gng != NULL) {
                         if (num != 0) {
                              gng->members=num;
                              gng->modified=1;
                              prf("Gang %s has been resized to %d.\r",margv[3],
                                  gng->members);
                         }
                         else {
                              prf("You cannot set the gangsize to 0\r");
                         }
                    }
                    else {
                         prf("Gang %s not found.\r",margv[3]);
                    }
               }
               /* One prompt for every result of the command. */
               tell_user(usrnum);
          }
          /*
          SYSOP GOD <user> <command> ...: edit another player. The user is a
          channel number or a name. Four words are the display and alignment
          commands, five or six words are the ADD, CLEAR, SPEAK, CHANGE,
          DISABLE, ENABLE and VERIFY commands. Each command needs its own key
          if one is set in the INI file.
          */
          else if (!demomode && sameto(margv[1],"god")) {
               /* GOD alone: show the syntax and the options. */
               if (margc == 2) {
                    prf("Syntax: SYSOP GOD <user> <command>\r");
                    prf("Valid options: ADD LIFE, CLEAR SUICIDE, ADD EVIL n, "
                        "SPEAK xxx, ");
                    prf("CHANGE NAME, DISABLE TOPTEN, ENABLE TOPTEN, "
                        "INVENTORY, PROFILE, ");
                    prf("SPELLS, POWERS, GOOD, SAINT, NEUTRAL, LAWFUL, "
                        "UNLAWFUL, RETRAIN, ABILITIES\r");
                    prf("VERIFY ABILITIES, STATUS, INFO, CHANGE SEX, JAIL\r");
                    tell_user(usrnum);
               }
               else {
                    /* The user is given as a number or a name. */
                    lnum=atol(margv[2]);
                    num=(lnum > 0) ? (int)lnum : get_user_number(margv[2],0);
                    /* -2: the kernel has already answered. */
                    if (num == -2) {
                         return(1);
                    }
                    if (num >= 0 && num < nterms) {
                         /*
                         The target must be playing, not just logged on to the
                         BBS.
                         */
                         if (!user_is_in_game(num)) {
                              return(1);
                         }
                         /*
                         Four words (or fewer): the display and alignment
                         commands.
                         */
                         if (margc < 5) {
                              /*
                              GOD <user> INVENTORY: show what he carries. The
                              key is sysuserinfokey, if set.
                              */
                              if (margc == 4 && sameto(margv[3],"inventory")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   display_inventory_items(num);
                              }
                              /* PROFILE: his profile page. */
                              else if (margc == 4 && sameto(margv[3],"profile")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   display_profile(num);
                              }
                              /* SPELLS: his spell book. */
                              else if (margc == 4 && sameto(margv[3],"spells")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   display_users_spells(num,CMD_SPELLS);
                              }
                              /*
                              POWERS: his powers (the same routine with a
                              different mode).
                              */
                              else if (margc == 4 && sameto(margv[3],"powers")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   display_users_spells(num,CMD_POWERS);
                              }
                              /* ABILITIES: his abilities. */
                              else if (margc == 4
                               && sameto(margv[3],"abilities")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   display_user_abilities(num);
                              }
                              /* STATUS: his status page. */
                              else if (margc == 4 && sameto(margv[3],"status")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   show_status(num);
                              }
                              /*
                              INFO: his status page, BBS user id and inventory
                              in one go, with a "Hit any key" pause;
                              USF_SYSOPLIST makes the next key press page
                              through the list.
                              */
                              else if (margc == 4 && sameto(margv[3],"info")
                               && (sysuserinfokey[0] == '\0'
                                || haskey(sysuserinfokey))) {
                                   btuxnf(usrnum,0,-19,22,"Hit any key to "
                                                          "continue...");
                                   show_status(num);
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        prf("BBS Userid: %s\r",tplr->userid);
                                   }
                                   display_inventory_items(num);
                                   ustate[usrnum].flags|=USF_SYSOPLIST;
                                   ustate[usrnum].listmax=0;
                                   ustate[usrnum].listidx=num;
                              }
                              /*
                              RETRAIN: set his unspent character points to -1,
                              which makes him retrain his stats at the next
                              login (inferred from the message text). Key:
                              sysretrainkey.
                              */
                              else if (margc == 4 && sameto(margv[3],"retrain")
                               && (sysretrainkey[0] == '\0'
                                || haskey(sysretrainkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->cp=-1;
                                        prf("The next time %s logs into "
                                            "MajorMUD they will have to "
                                            "retrain their stats.\r",
                                            tplr->firstname);
                                        tell_user(usrnum);
                                   }
                              }
                              /*
                              GOOD: evil level -51. The five alignment commands
                              need the key in sysalignkey, if set.
                              */
                              else if (margc == 4 && sameto(margv[3],"good")
                               && (sysalignkey[0] == '\0'
                                || haskey(sysalignkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->evil=-51;
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /* SAINT: evil level -201. */
                              else if (margc == 4 && sameto(margv[3],"saint")
                               && (sysalignkey[0] == '\0'
                                || haskey(sysalignkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->evil=-201;
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /* NEUTRAL: evil level 0. */
                              else if (margc == 4 && sameto(margv[3],"neutral")
                               && (sysalignkey[0] == '\0'
                                || haskey(sysalignkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->evil=0;
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /*
                              LAWFUL: lawful level -10 and evil level -51.
                              */
                              else if (margc == 4 && sameto(margv[3],"lawful")
                               && (sysalignkey[0] == '\0'
                                || haskey(sysalignkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->lawful=-10;
                                        tplr->evil=-51;
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /*
                              UNLAWFUL: lawful level 0 and evil level at least
                              40.
                              */
                              else if (margc == 4
                               && sameto(margv[3],"unlawful")
                               && (sysalignkey[0] == '\0'
                                || haskey(sysalignkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->lawful=0;
                                        if (tplr->evil < 40) {
                                             tplr->evil=40;
                                        }
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /*
                              JAIL: run the sysop text block for him (inferred
                              to put him in jail). Key: sysjailkey.
                              */
                              else if (margc == 4 && sameto(margv[3],"jail")
                               && (sysjailkey[0] == '\0'
                                || haskey(sysjailkey))) {
                                   perform_sysop_text_block(num);
                                   prf("Done\r");
                                   tell_user(usrnum);
                              }
                              /* Not one of those: show the options. */
                              else {
                                   prf("Valid options: ADD LIFE, CLEAR "
                                       "SUICIDE, ADD EVIL n, SPEAK xxx, ");
                                   prf("CHANGE NAME, DISABLE TOPTEN, ENABLE "
                                       "TOPTEN, INVENTORY, PROFILE, ");
                                   prf("SPELLS, POWERS, GOOD, SAINT, NEUTRAL, "
                                       "LAWFUL, UNLAWFUL, RETRAIN\r");
                                   prf("VERIFY ABILITIES, STATUS, INFO, "
                                       "CHANGE SEX, JAIL\r");
                                   tell_user(usrnum);
                              }
                         }
                         /*
                         Five or six words. GOD <user> ADD LIFE | ADD EVIL [n].
                         */
                         else if (sameto(margv[3],"add")) {
                              /*
                              ADD LIFE: one more life, but not above 9; the BBS
                              operators are told. Key: sysaddlifekey.
                              */
                              if (sameto(margv[4],"life")
                               && (sysaddlifekey[0] == '\0'
                                || haskey(sysaddlifekey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL && tplr->lives < 9) {
                                        shocst("MajorMUD - "
                                               "Notice","%s added life to %s",
                                               plr->userid,tplr->userid);
                                        tplr->lives++;
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /*
                              ADD EVIL [n]: add n to his evil level, or reset
                              it to 0 without n. Key: syseditevilkey.
                              */
                              else if (sameto(margv[4],"evil")
                               && (syseditevilkey[0] == '\0'
                                || haskey(syseditevilkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        if (margc == 6) {
                                             num=atoi(margv[5]);
                                             tplr->evil+=num;
                                             prf("Done\r");
                                             tell_user(usrnum);
                                        }
                                        else {
                                             tplr->evil=0;
                                             prf("Done\r");
                                             tell_user(usrnum);
                                        }
                                   }
                              }
                              else {
                                   prf("No add command done.\r");
                                   tell_user(usrnum);
                              }
                         }
                         /*
                         GOD <user> CLEAR SUICIDE: wipe his suicide password.
                         Key: sysclrsuicidekey.
                         */
                         else if (sameto(margv[3],"clear")) {
                              if (sameto(margv[4],"suicide")
                               && (sysclrsuicidekey[0] == '\0'
                                || haskey(sysclrsuicidekey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        strcpy(tplr->suicpw,"\0");
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              else {
                                   prf("No clear command done.\r");
                                   tell_user(usrnum);
                              }
                         }
                         /*
                         GOD <user> SPEAK <text>: put words in his ears; he
                         sees "The gods tell you: ...". Key: sysspeakkey.
                         */
                         else if (sameto(margv[3],"speak")
                          && (sysspeakkey[0] == '\0' || haskey(sysspeakkey))) {
                              rstrin();
                              prf("The gods tell you: %s\r",margv[4]);
                              prf_prompt(num);
                              tell_user(num);
                              prf("You have spoken.\r");
                              tell_user(usrnum);
                         }
                         /*
                         GOD <user> CHANGE NAME <name> | GANG <name> | SEX.
                         Key: syschangekey.
                         */
                         else if (sameto(margv[3],"change")
                          && (syschangekey[0] == '\0'
                          || haskey(syschangekey))) {
                              /*
                              CHANGE NAME: at most 10 letters, not an existing
                              name, not a number.
                              */
                              if (margc == 6 && sameto(margv[4],"name")) {
                                   if (strlen(margv[5]) > 10) {
                                        prf("That name is too LONG.\r");
                                        tell_user(usrnum);
                                   }
                                   else if (find_user_name(margv[5])
                                         || atoi(margv[5]) != 0) {
                                        prf("You may not use that name.\r");
                                        tell_user(usrnum);
                                   }
                                   else {
                                        tplr=get_player(num);
                                        if (tplr != NULL) {
                                             /*
                                             Blank the 11-byte name field, copy
                                             the new name in and rebuild the
                                             user list (slow; the operator is
                                             warned).
                                             */
                                             for (num=0 ; num < 11 ; num++) {
                                                  tplr->firstname[num]='\0';
                                             }
                                             strcpy(tplr->firstname,margv[5]);
                                        }
                                        rebuild_user_list();
                                        prf("Name changed -- Warning, this "
                                            "function should NOT be used \r");
                                        prf("on a routine basis as it may not "
                                            "change all that is required.\r");
                                        prf("NOTE also that you probably just "
                                            "had a VERY LONG system pause and "
                                            "that is expected.\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /*
                              CHANGE GANG <name>: his gang name, cut to 20
                              letters. The gang member counts are not adjusted.
                              */
                              else if (margc > 5 && sameto(margv[4],"gang")) {
                                   rstrin();
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        prf("%s's gangname changed from %s "
                                            "to ",
                                            tplr->firstname,tplr->gang);
                                        setmem(tplr->gang,20,0);
                                        strncpy(tplr->gang,margv[5],20);
                                        tplr->gang[20]='\0';
                                        prf("%s.\r",tplr->gang);
                                        prf("You must manually update each "
                                            "gang's user counts.\r");
                                        tell_user(usrnum);
                                   }
                              }
                              /* CHANGE SEX: swap male and female. */
                              else if (margc >= 5 && sameto(margv[4],"sex")) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        prf("%s has been changed to "
                                            "a ",tplr->firstname);
                                        switch (tplr->sex) {
                                        case 'M':
                                        default:
                                             prf("female.\r");
                                             tplr->sex='F';
                                             break;
                                        case 'F':
                                             prf("male.\r");
                                             tplr->sex='M';
                                             break;
                                        }
                                        tell_user(usrnum);
                                   }
                              }
                              /* Not NAME, GANG or SEX. */
                              else {
                                   prf("No change command done.\r");
                                   tell_user(usrnum);
                              }
                         }
                         /*
                         GOD <user> DISABLE TOPTEN: keep him off the top-ten
                         lists. Key: systoptenkey. (sic) It returns without
                         printing anything.
                         */
                         else if (sameto(margv[3],"disable")) {
                              if (sameto(margv[4],"topten")
                               && (systoptenkey[0] == '\0'
                                || haskey(systoptenkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->settings|=PS_NOTOPTEN;
                                   }
                              }
                              else {
                                   prf("No disable command done.\r");
                                   tell_user(usrnum);
                              }
                         }
                         /* GOD <user> ENABLE TOPTEN: put him back. */
                         else if (sameto(margv[3],"enable")) {
                              if (sameto(margv[4],"topten")
                               && (systoptenkey[0] == '\0'
                                || haskey(systoptenkey))) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        tplr->settings&=~PS_NOTOPTEN;
                                        prf("Done\r");
                                        tell_user(usrnum);
                                   }
                              }
                              else {
                                   prf("No enable command done.\r");
                                   tell_user(usrnum);
                              }
                         }
                         /*
                         GOD <user> VERIFY ABILITIES: convert an old-format
                         ability list (convert_old_abilities).
                         */
                         else if (sameto(margv[3],"verify")) {
                              if (sameto(margv[4],"abilities")) {
                                   tplr=get_player(num);
                                   if (tplr != NULL) {
                                        convert_old_abilities(tplr);
                                        prf("Done\r");
                                   }
                                   else {
                                        prf("User not found.\r");
                                   }
                              }
                              else {
                                   prf("You may only verify abilities.\r");
                              }
                              /* One prompt for all three answers. */
                              tell_user(usrnum);
                         }
                         /* Any other command word. */
                         else {
                              prf("No god command executed.\r");
                              tell_user(usrnum);
                         }
                    }
                    /* No such player. */
                    else {
                         prf("Cannot find user %s\r",margv[2]);
                         tell_user(usrnum);
                    }
               }
          }
          /*
          SYSOP EMULATE [user] (developer level 2, SYSOP key, not in demo
          mode): see the game as another player. Without a user it lists the
          running emulations.
          */
          else if (!demomode && devlevel == 2 && uflags[usrnum].sysop
           && sameto(margv[1],"emulate")) {
               if (margc > 2) {
                    lnum=atol(margv[2]);
                    if (lnum > 0) {
                         start_emulation((int)lnum);
                    }
                    else {
                         num=get_user_number(margv[2],0);
                         if (num == -2) {
                              return(1);
                         }
                         if (num >= 0 && num < nterms) {
                              start_emulation(num);
                         }
                         else {
                              prf("Cannot find user %s\r",margv[2]);
                              tell_user(usrnum);
                         }
                    }
               }
               else {
                    show_current_emulations();
               }
          }
          /*
          SYSOP NOEMULATE <user> (developer level 2, SYSOP key): stop that.
          */
          else if (!demomode && devlevel == 2 && uflags[usrnum].sysop
           && sameto(margv[1],"noemulate") && margc > 2) {
               lnum=atol(margv[2]);
               if (lnum > 0) {
                    stop_emulation((int)lnum);
               }
               else {
                    num=get_user_number(margv[2],0);
                    if (num == -2) {
                         return(1);
                    }
                    if (num < nterms) {
                         stop_emulation(num);
                    }
                    else {
                         prf("Cannot find user %s\r",margv[2]);
                         tell_user(usrnum);
                    }
               }
          }
          /*
          SYSOP LIST <what> [...]: lists of game data. Developers (devmode and
          the SYSOP key) get the full set; other operators get USERS, EVIL,
          NEWLIMITED, LIMITED_ITEMS and GANG, each behind its INI key.
          */
          else if (sameto(margv[1],"list")) {
               if (margc > 2) {
                    /* The developer lists first. */
                    if (devmode && uflags[usrnum].sysop) {
                         if (sameto(margv[2],"items")) {
                              display_list_of_all_items();
                         }
                         else if (sameto(margv[2],"known_monsters")) {
#ifdef GCWINNT
                              display_list_of_all_known_monsters();
#else
                              display_list_of_all_known_monste();
#endif
                         }
                         else if (sameto(margv[2],"newlimited")
                          && (syslistlimkey[0] == '\0'
                           || haskey(syslistlimkey))) {
#ifdef GCWINNT
                              display_new_list_of_limited_items();
#else
                              display_new_list_of_limited_item();
#endif
                         }
                         else if (sameto(margv[2],"limited_items")
                          && (syslistlimkey[0] == '\0'
                           || haskey(syslistlimkey))) {
                              display_list_of_limited_items();
                         }
                         else if (sameto(margv[2],"active_monsters")) {
#ifdef GCWINNT
                              display_list_of_all_active_monsters(
                                   margc == 3 ? 1 : atoi(margv[3]),
                                   margc <= 4 ? 10 : atoi(margv[4]));
#else
                              display_list_of_all_active_monst(
                                   margc == 3 ? 1 : atoi(margv[3]),
                                   margc <= 4 ? 10 : atoi(margv[4]));
#endif
                         }
                         else if (sameto(margv[2],"spells")) {
                              display_list_of_all_spells();
                         }
                         else if (sameto(margv[2],"users")
                          && (syslistuserkey[0] == '\0'
                           || haskey(syslistuserkey))) {
                              display_scan_of_users(1);
                         }
                         else if (sameto(margv[2],"evil")
                          && (syslistuserkey[0] == '\0'
                           || haskey(syslistuserkey))) {
                              display_scan_of_users(2);
                         }
                         /* LIST TEXT <number>. */
                         else if (sameto(margv[2],"text")) {
                              if (margc == 4) {
#ifdef GCWINNT
                                   display_LONG_text(atol(margv[3]),NULL);
#else
                                   display_long_text(atol(margv[3]),NULL);
#endif
                              }
                         }
                         else if (sameto(margv[2],"restock")) {
                              if (margc > 3) {
                                   lnum=atol(margv[3]);
                              }
                              else {
                                   lnum=0L;
                              }
                              display_all_restocking_required(lnum);
                         }
                         /*
                         LIST GANG <gang>: rc is 2 because the routine draws
                         its own screen.
                         */
                         else if (sameto(margv[2],"gang")
                          && (syslistlimkey[0] == '\0'
                           || haskey(syslistlimkey))) {
                              if (margc >= 4) {
                                   rstrin();
                                   rc=2;
                                   display_gang_members(margv[3],usrnum);
                              }
                         }
                         /* Unknown developer list. */
                         else {
                              prf("No List command done.\r");
                              tell_user(usrnum);
                         }
                    }
                    /* The same lists for operators who are not developers. */
                    else if (sameto(margv[2],"users")
                     && (syslistuserkey[0] == '\0'
                     || haskey(syslistuserkey))) {
                         display_scan_of_users(1);
                    }
                    else if (sameto(margv[2],"evil")
                     && (syslistuserkey[0] == '\0'
                     || haskey(syslistuserkey))) {
                         display_scan_of_users(2);
                    }
                    else if (sameto(margv[2],"newlimited")
                     && (syslistlimkey[0] == '\0' || haskey(syslistlimkey))) {
#ifdef GCWINNT
                         display_new_list_of_limited_items();
#else
                         display_new_list_of_limited_item();
#endif
                    }
                    else if (sameto(margv[2],"limited_items")
                     && (syslistlimkey[0] == '\0' || haskey(syslistlimkey))) {
                         display_list_of_limited_items();
                    }
                    /* LIST GANG <gang>. */
                    else if (margc >= 4 && sameto(margv[2],"gang")
                     && (syslistlimkey[0] == '\0' || haskey(syslistlimkey))) {
                         rstrin();
                         rc=2;
                         display_gang_members(margv[3],usrnum);
                    }
                    /* Unknown list. */
                    else {
                         prf("No list command done.\r");
                         tell_user(usrnum);
                    }
               }
               /* LIST alone: show the lists. */
               else {
                    prf("Valid lists: USERS, EVIL, GANG <gangname>, "
                        "LIMITED_ITEMS, NEWLIMITED (monster | map (map_no) | "
                        "user (user_name) | name item_name)\r");
                    if (devmode && uflags[usrnum].sysop) {
                         prf("             ITEMS, KNOWN_MONSTERS, "
                             "ACTIVE_MONSTERS, SPELLS, TEXT, RESTOCK\r");
                    }
                    tell_user(usrnum);
               }
          }
          /*
          SYSOP REPORT [USERS [n] | NOTOPTEN | MEMORY]: reports. Needs the key
          in sysrptkey, if set.
          */
          else if (sameto(margv[1],"report")
           && (sysrptkey[0] == '\0' || haskey(sysrptkey))) {
               if (margc == 2) {
                    prf("Current reporting options are:\r");
                    prf("USERS, NOTOPTEN\r");
                    tell_user(usrnum);
               }
               else if (sameto(margv[2],"users")) {
                    if (margc == 4) {
                         display_sysop_user_report(usrnum,0,margv[3]);
                    }
                    else {
                         display_sysop_user_report(usrnum,0,NULL);
                    }
                    rc=2;
               }
               else if (sameto(margv[2],"notopten")) {
                    display_sysop_user_report(usrnum,1,NULL);
                    rc=2;
               }
               /* (sic) MEMORY is accepted but does nothing. */
               else if (sameto(margv[2],"memory")) {
               }
          }
          /*
          SYSOP MAP: draw a map of the surroundings into the file ljn$$tmp.map
          (26 columns by 7 rows, inferred from the last two arguments).
          */
          else if (sameto(margv[1],"map")
           && (sysmapkey[0] == '\0' || haskey(sysmapkey))) {
               printmap(plr->room,plr->map,"ljn$$tmp.map",0,26,7);
          }
          /*
          SYSOP CONFIGURE SHOW | GENRATE <n> | MINWAIT <n> | MAXUSERS <n>: show
          or change run-time settings. SYSOP key only.
          */
          else if (sameto(margv[1],"configure") && uflags[usrnum].sysop) {
               /* Three words: only SHOW. */
               if (margc == 3) {
                    if (sameto(margv[2],"show")) {
                         prf("Current Configuration Settings:\r");
                         /* The first two lines are for developers only. */
                         if (devmode) {
                              prf("Monster Generation Rate:     %d "
                                  "seconds\r",seccreate);
                              prf("Minutes before regenerating: %d "
                                  "minutes\r",regenmins);
                         }
                         prf("Normal Credit Consumption:   %d\r",gamcrd);
                         prf("Exempt Credit Conusmption:   %d\r",realcrd);
                         prf("Free time for exempt users:  %d\r",freemin);
                         prf("Maximum users in game:       %d\r",maxingame);
                         prf("Current pollrate:            %d\r",pollrate);
                         prf("Current initrate:            %d\r",initrate);
                         if (tracklim) {
                              prf("Limited item tracking enabled\r");
                         }
                         prf("Logfile: %s\r\n",mmlogfile);
                         tell_user(usrnum);
                    }
                    /* (sic) No prompt follows this message. */
                    else {
                         prf("No configure command done.\r");
                    }
               }
               /* Four words or more: change a setting. */
               else if (margc > 3) {
                    /*
                    GENRATE <n>: the monster generation rate in seconds
                    (developers, n above 0).
                    */
                    if (!demomode && devmode && uflags[usrnum].sysop
                     && sameto(margv[2],"genrate")) {
                         num=atoi(margv[3]);
                         /*
                         (sic) A value that is not accepted changes nothing
                         and sends no answer, not even the prompt.
                         */
                         if (num > 0) {
                              seccreate=num;
                              prf("Monster Generation Rate: %d "
                                  "seconds\r",seccreate);
                              tell_user(usrnum);
                         }
                    }
                    /*
                    MINWAIT <n>: minutes before a room regenerates (developers,
                    n of 0 or more).
                    */
                    else if (!demomode && devmode && uflags[usrnum].sysop
                     && sameto(margv[2],"minwait")) {
                         num=atoi(margv[3]);
                         /* (sic) The same here: no answer for a bad value. */
                         if (num >= 0) {
                              regenmins=num;
                              prf("Minutes before regenerating: %d "
                                  "minutes\r",regenmins);
                              tell_user(usrnum);
                         }
                    }
                    /*
                    MAXUSERS <n>: users allowed in the game, kept between 1 and
                    licusers.
                    */
                    else if (!demomode && sameto(margv[2],"maxusers")) {
                         num=atoi(margv[3]);
                         if (licusers < num) {
                              num=licusers;
                         }
                         if (num < 1) {
                              num=1;
                         }
                         maxingame=num;
                         prf("The maximum number of users in the game is now "
                             "%d.\r",
                             maxingame);
                         tell_user(usrnum);
                    }
                    /* Unknown option. */
                    else {
                         prf("Invalid option!\r");
                         tell_user(usrnum);
                    }
               }
               /* Two words or three that are not SHOW: show the choices. */
               else {
                    if (devmode && uflags[usrnum].sysop) {
                         prf("Valid options: SHOW, GENRATE, MINWAIT, "
                             "MAXUSERS\r");
                    }
                    else {
                         prf("Valid options: SHOW, MAXUSERS\r");
                    }
                    tell_user(usrnum);
               }
          }
          /*
          SYSOP TWEAK CLEAR | <field> <value>: edit the operator's own
          character. SYSOP key and the developer code needed. Only works at
          devlevel 1; otherwise nothing happens.
          */
          else if (uflags[usrnum].sysop && sameto(margv[1],"tweak")
           && codectwinks == twinkcode) {
               if (devlevel == 1) {
                    if (margc == 3) {
                         /*
                         TWEAK CLEAR: take away everything he carries: the
                         pack, the worn items and the keys, and zero the money.
                         */
                         if (sameto(margv[2],"clear")) {
                              /*
                              Work variables of TWEAK CLEAR: i is the slot
                              number, titm the item in the slot.
                              */
                              int i;
                              struct item *titm;

                              /*
                              Pack: release each item's logical record and
                              empty the slot.
                              */
                              for (i=0 ; i < NINVITEMS ; i++) {
                                   if (plr->items[i] != 0L) {
                                        titm=get_item_data(plr->items[i]);
                                        if (titm != NULL) {
                                             remove_logical_from_user(titm,
                                                  plr->userid);
                                        }
                                   }
                                   plr->items[i]=0L;
                              }
                              /*
                              Worn items: remove their ability effects and
                              empty the slot.
                              */
                              for (i=0 ; i < NWORN ; i++) {
                                   if (plr->worn[i] != 0L) {
                                        titm=get_item_data(plr->worn[i]);
                                        unequip_apply_item_abilities(usrnum,
                                             plr,titm);
                                   }
                                   plr->worn[i]=0L;
                              }
                              /* Keys: the same, and reset the use counts. */
                              for (i=0 ; i < NKEYS ; i++) {
                                   if (plr->keys[i] != 0L) {
                                        titm=get_item_data(plr->keys[i]);
                                        unequip_apply_item_abilities(usrnum,
                                             plr,titm);
                                        if (titm != NULL) {
                                             remove_logical_from_user(titm,
                                                  plr->userid);
                                        }
                                   }
                                   plr->keys[i]=0L;
                                   plr->keyuses[i]=-2;
                              }
                              /* Zero the carried weight and every coin. */
                              plr->wgt=0;
                              plr->runic=0L;
                              plr->platinum=0L;
                              plr->gold=0L;
                              plr->silver=0L;
                              plr->copper=0L;
                              /* Report, then send the prompt. */
                              prf("Done.\r");
                              tell_user(usrnum);
                         }
                         /* Any other word with three words: say so. */
                         else {
                              prf("No command done.\r");
                              tell_user(usrnum);
                         }
                    }
                    /*
                    TWEAK <field> <value>: set one field; every form marks the
                    record (immortal=1).
                    */
                    else if (margc > 3) {
                         /* HP: current and maximum hit points. */
                         if (sameto(margv[2],"hp")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->hp=num;
                                   plr->maxhp=num;
                                   plr->immortal=1;
                              }
                         }
                         /*
                         RANDOMHP: the stored random hit points; the old value
                         is shown.
                         */
                         else if (sameto(margv[2],"randomhp")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   prf("Before: %d\n",plr->randomhp);
                                   tell_user(usrnum);
                                   plr->randomhp=num;
                                   plr->immortal=1;
                              }
                         }
                         /*
                         The six stats are each set as the current and as the
                         base value: INTELLECT, WISDOM, STRENGTH, HEALTH,
                         AGILITY and CHARM.
                         */
                         else if (sameto(margv[2],"intellect")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->intel=num;
                                   plr->basint=num;
                                   plr->immortal=1;
                              }
                         }
                         else if (sameto(margv[2],"wisdom")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->wil=num;
                                   plr->baswil=num;
                                   plr->immortal=1;
                              }
                         }
                         else if (sameto(margv[2],"strength")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->str=num;
                                   plr->basstr=num;
                                   plr->immortal=1;
                              }
                         }
                         else if (sameto(margv[2],"health")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->hea=num;
                                   plr->bashea=num;
                                   plr->immortal=1;
                              }
                         }
                         else if (sameto(margv[2],"agility")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->agi=num;
                                   plr->basagi=num;
                                   plr->immortal=1;
                              }
                         }
                         else if (sameto(margv[2],"charm")) {
                              num=atoi(margv[3]);
                              if (num > 0) {
                                   plr->cha=num;
                                   plr->bascha=num;
                                   plr->immortal=1;
                              }
                         }
                         /* EXPERIENCE: add (not set) that much experience. */
                         else if (sameto(margv[2],"experience")) {
                              lnum=atol(margv[3]);
                              add_experience(usrnum,lnum,1);
                              plr->immortal=1;
                         }
                         /*
                         LIGHT: change the light level by the number, and show
                         the result.
                         */
                         else if (sameto(margv[2],"light")) {
                              num=atoi(margv[3]);
                              plr->light+=num;
                              plr->immortal=1;
                              prf("New light level: %d\r",plr->light);
                              tell_user(usrnum);
                         }
                         /* LIVES, LEVEL and CLASS: set the number. */
                         else if (sameto(margv[2],"lives")) {
                              num=atoi(margv[3]);
                              plr->lives=num;
                              plr->immortal=1;
                         }
                         else if (sameto(margv[2],"level")) {
                              num=atoi(margv[3]);
                              plr->level=num;
                              plr->immortal=1;
                         }
                         else if (sameto(margv[2],"class")) {
                              num=atoi(margv[3]);
                              plr->class=num;
                              plr->immortal=1;
                         }
                         /*
                         RACE: 0 undoes a race change (clears the flag); any
                         other number sets the race.
                         */
                         else if (sameto(margv[2],"race")) {
                              num=atoi(margv[3]);
                              if (num == 0) {
                                   plr->flags&=~PF_RACECHANGED;
                                   plr->racechg=0L;
                              }
                              else {
                                   plr->race=num;
                              }
                              plr->immortal=1;
                         }
                         /* REVISION: the record version number. */
                         else if (sameto(margv[2],"revision")) {
                              plr->version=atoi(margv[3]);
                              plr->immortal=1;
                         }
                         /* MANA: current and maximum mana. */
                         else if (sameto(margv[2],"mana")) {
                              num=atoi(margv[3]);
                              plr->maxmana=num;
                              plr->mana=num;
                              plr->immortal=1;
                         }
                         /*
                         COPPER, GOLD, USERDEFINED (the runic coins) and EVIL:
                         add the number to what he has.
                         */
                         else if (sameto(margv[2],"copper")) {
                              num=atoi(margv[3]);
                              plr->copper+=num;
                              plr->immortal=1;
                         }
                         else if (sameto(margv[2],"gold")) {
                              num=atoi(margv[3]);
                              plr->gold+=num;
                              plr->immortal=1;
                         }
                         else if (sameto(margv[2],"userdefined")) {
                              num=atoi(margv[3]);
                              plr->runic+=num;
                              plr->immortal=1;
                         }
                         else if (sameto(margv[2],"evil")) {
                              num=atoi(margv[3]);
                              plr->evil+=num;
                              plr->immortal=1;
                         }
                         /* Unknown field. */
                         else {
                              prf("No change made.\r");
                              tell_user(usrnum);
                         }
                         /*
                         Derive the secondary stats again from the new values;
                         no prompt follows.
                         */
                         calculate_secondary_stats(usrnum,1);
                    }
                    /*
                    Too few words: list what can be edited. (sic) The usage
                    text says "sysop edit clear".
                    */
                    else {
                         prf("Valid edits: HP, Intellect, Wisdom, Strength, "
                             "Health, Agility, Charm,\r");
                         prf("             Experience, Light, Level, Mana, "
                             "Gold, UserDefined, Evil\r");
                         prf("             Class, Race, Lives, Copper, "
                             "revision\r");
                         prf("OR sysop edit clear\r");
                         tell_user(usrnum);
                    }
               }
          }
          /* None of the above. */
          else {
               prf("Command not recognized.\r");
               tell_user(usrnum);
          }
     }
     /* Return the answer chosen above. */
     return(rc);
}

#ifndef GCWINNT
/*
Compiler options for the rest of the file.  From here to the end the
original's code is that of a build without global register allocation
(-Oe) and without dead-code elimination (-Ob), both of which MAKDLL.CFG
turns on for the rest of the module; the -O-x form switches one
optimisation off.  The options stay in force to the end of the file.

In this whole file the line changes no byte: without it the object is
the same (CONFIRMED, 2026-10-13).  Compiling
cmd_sysop() turns both optimisations off by itself for everything that
follows: with cmd_sysop() cut down to an empty body and no pragma,
cmd_drop() differs at +1 (the SDK's 0x1E frame), and with the full
cmd_sysop() and no pragma every later function matches.  cmd_sysop()
is too large for the compiler's global register allocation, which gives
up and switches both optimisations off from then on (CONFIRMED: with
that check disabled, cmd_sysop() compiles to 0x3F13 bytes).  The
original's bytes agree: in seg23 a jump to the very next instruction,
which dead-code elimination removes, appears only inside cmd_sysop()
(23:49FE, 23:6258) and from cmd_drop() on.  So the original source most
likely had no such line.  It stays here because a check of the later
functions without cmd_sysop() (fragment 625F) needs it, and it does no
harm.

Evidence for the options: built without cmd_sysop() (fragment 625F),
cmd_drop() and cmd_hide() compile to the original's bytes with this
line and differ without it (cmd_drop() at +1: the SDK options give a
0x1E frame against the original's 0x1C), with -O-e alone (at +0x1C) and
with "-Od -Ol" (at +0x1C).  They save both SI and DI only because they
use both (dropped and currency, rc and hidden), so their prologues alone
could not show where the region starts; cmd_sysop() before them starts
out with the SDK options (it saves SI and DI and uses neither, the mark
of -Oe).  From cmd_light() (23:7071) on, the prologues show it
directly: cmd_light() saves only SI; cmd_eat(), cmd_drink() and
cmd_purge() save neither, and a function that saves neither gives every
return its own "pop ds; leave; retf" (cmd_appraise() 23:9A37 and
23:9A68).  Dead-code elimination would fold away jumps the original
keeps (cmd_repay() 23:8992 "jne 8996" followed by "jmp 8996").
LJNSPELL's last two functions were compiled the same way.
*/
#pragma option -O-e -O-b

#endif
/*
The DROP command: puts a carried item, or some coins, on the floor of the
room the player stands in.  Called by handle_commands() (LJNCMDS) for
CMD_DROP.

"DROP {item}" looks the name up in the inventory.  Items marked no-drop
are refused, and so is a cursed item the player is wearing, unless a
second copy of it is carried.  If the item is the readied light source
it is put out first (remove_armour()).  The item then moves from the
inventory into the room; when the room's item list is full it goes back
into the inventory and the player is told there is no room.

"DROP {amount} {currency}" moves that many coins of one kind from the
player's purse onto the floor, if the player has that many.

Afterwards the player's encumbrance and the statistics that depend on it
are worked out again.  Returns 1 (handled), or 0 when there is no player
record.
*/
int EXPORT
cmd_drop(                          /* DROP {item} or {amount} {currency}   */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_DROP, unused)    */
{
#ifdef GCWINNT
     int charges;
          int words;
          int dropped;
          char invslot;
          int rc;
          struct item *itm;
          struct room *rm;
          int currency;
          int cnt;                      /* match count, then copies carried     */
#else
     int dropped;                  /* the coins were moved to the floor    */
     int currency;                 /* currency named (CUR_...), -1 unknown */
     int charges;                  /* uses left on the carried copy        */
     int words;                    /* find_item_in_inventory(): words used */
     char invslot;                 /* find_item_in_inventory(): slot found */
     int rc;                       /* value returned to the dispatcher     */
     struct item *itm;             /* item named by the player             */
     struct room *rm;              /* the room the player is standing in   */
     int cnt;                      /* match count, then copies carried     */
#endif
     int i;                        /* inventory slot counter               */
     long itemno;                  /* number of the item being dropped     */
#ifdef GCWINNT
     long amount;
          rc=1;
#else
     long amount;                  /* coins the player wants to drop       */

     rc=1;
#endif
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
          /* DROP on its own: show the syntax */
          prf(ANSI_LTREDBLK);
          prf("Syntax: DROP {Item Name}\r");
          tell_user(usrnum);
     }
     else {
          /* which carried item does the player mean? (any item) */
          rstrin();
          cnt=0;
          itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&invslot,
                                     &cnt,SRCH_INVENTORY);
#ifndef GCWINNT

#endif
          /*
          Several items fit the name: the "which one did you mean?" list
          has been offered to the player, so stop here.
          */
          if (cnt > 1) {
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
#ifndef GCWINNT

#endif
          if (itm != NULL) {
               itemno=itm->number;
#ifndef GCWINNT

#endif
               /* items marked no-drop always stay with the player */
               if (itm->nodrop) {
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("You may not drop that item!\r");
                    tell_user(usrnum);
                    return(rc);
               }
#ifndef GCWINNT

#endif
               /*
               A cursed item the player is wearing cannot be got rid of,
               unless the player carries a second copy of it.
               */
               if ((item_has_ability(ABL_CURSED,0L,itm)
                 || item_has_ability(ABL_MAJORCURSE,0L,itm))
                && user_is_wearing(usrnum,itemno)) {
                    cnt=0;
                    for (i=0 ; i < NINVITEMS ; i++) {
                         if (plr->items[i] == itm->number) {
                              cnt++;
                         }
                    }
                    if (cnt < 2) {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You may not drop that item!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
               }
#ifndef GCWINNT

#endif
               /* dropping the readied light source puts it out first */
               if (invslot == plr->readied) {
                    remove_armour(usrnum,margv[1],0);
               }
#ifndef GCWINNT

#endif
               /* move the item from the inventory to the floor */
               itm=get_item_data(itemno);
               remove_item_from_inventory(usrnum,itemno,&charges,NULL);
               if (add_item_to_room(plr->room,plr->map,itemno,0,charges)
                != -1) {
                    prf(ANSI_CLRLINE);
                    prf("You dropped %s.\r",itm->name);
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("%s dropped %s.\r",plr->firstname,itm->name);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_HIGH,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
               }
               else {
                    /* the room's item list is full: give it back */
                    add_item_to_inventory(usrnum,0L,charges,itm);
                    prf(ANSI_LTREDBLK);
                    prf("There is no room to drop %s here.\r",itm->name);
                    tell_user(usrnum);
               }
          }
          else {
               /* no such item: perhaps "DROP {amount} {currency}" */
               if (margc >= 3) {
#ifndef GCWINNT

#endif
                    amount=atol(margv[1]);
                    if (amount > 0) {
                         currency=match_string(margv[2],currnames,0);
                         if (currency != -1) {
                              /*
                              Move the coins from the purse to the floor
                              if the player has that many; the room
                              record is marked changed so that the coins
                              are saved with it.
                              */
                              dropped=0;
                              rm=get_room_data(plr->room,plr->map);
                              switch (currency) {
                              default:
                                   internal_error("drop currency",usrnum);
                                   break;
                              case CUR_COPPER:
                                   if (plr->copper >= amount) {
                                        plr->copper-=amount;
                                        rm->copper+=amount;
                                        rm->changed=1;
                                        dropped=1;
                                        break;
                                   }
                                   break;
                              case CUR_SILVER:
                                   if (plr->silver >= amount) {
                                        plr->silver-=amount;
                                        rm->silver+=amount;
                                        rm->changed=1;
                                        dropped=1;
                                        break;
                                   }
                                   break;
                              case CUR_GOLD:
                                   if (plr->gold >= amount) {
                                        plr->gold-=amount;
                                        rm->gold+=amount;
                                        rm->changed=1;
                                        dropped=1;
                                        break;
                                   }
                                   break;
                              case CUR_PLATINUM:
                                   if (plr->platinum >= amount) {
                                        plr->platinum-=amount;
                                        rm->platinum+=amount;
                                        rm->changed=1;
                                        dropped=1;
                                        break;
                                   }
                                   break;
                              case CUR_RUNIC:
                                   if (plr->runic >= amount) {
                                        plr->runic-=amount;
                                        rm->runic+=amount;
                                        rm->changed=1;
                                        dropped=1;
                                        break;
                                   }
                                   break;
                              }
                              if (dropped) {
                                   prf(ANSI_CLRLINE ANSI_NORMAL);
                                   prf("You dropped %s %s.\r",
                                       spr("%lu",amount),
                                       proper_currency_name(amount,currency));
                                   tell_user(usrnum);
                                   prf(ANSI_CLRLINE ANSI_BROWN);
                                   prf("%s dropped some %s.\r",
                                       plr->firstname,currnames[currency]);
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_HIGH,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
                              }
                              else {
                                   prf(ANSI_CLRLINE);
                                   prf(ANSI_LTREDBLK);
                                   prf("You don't have %s %s to drop!\r",
                                       spr("%lu",amount),
                                       proper_currency_name(amount,currency));
                                   tell_user(usrnum);
                              }
                         }
                         else {
                              /* the second word is not a currency */
                              prf(ANSI_CLRLINE);
                              prf(ANSI_LTREDBLK);
                              prf("Syntax: DROP %s {Currency}\r",
                                  spr("%lu",amount));
                              tell_user(usrnum);
                         }
                    }
                    else {
                         /* zero or a negative amount */
                         prf(ANSI_LTREDBLK);
                         prf("Syntax: DROP {Amount} {Currency}\r");
                         tell_user(usrnum);
                    }
               }
               else {
                    prf(ANSI_LTREDBLK);
                    prf("You don't have %s to drop!\r",margv[1]);
                    tell_user(usrnum);
               }
          }
     }
#ifndef GCWINNT

#endif
     /* the load carried has changed: recompute what depends on it */
     get_encumbrance_percent(-1,plr);
     calculate_secondary_stats(usrnum,2);
     return(rc);
}

/*
The HIDE command.  On its own, HIDE makes the player try to hide in the
room; "HIDE {item}" hides a carried item in the room, and "HIDE {amount}
{currency}" hides coins there.  Called by handle_commands() (LJNCMDS) for
CMD_HIDE.

Hiding oneself first gives up any earlier hiding.  It is not possible
while the player is in autocombat, is being fought or attacked, or a
monster here could attack; the player is then told "You don't think you
are hidden" at once.  Being held or knocked down also stops it, and the
command delay must have run out.  The attempt costs one tick of delay
and succeeds when genrdn(0,100) comes in under the hide/sneak chance
from calc_hide_sneak_chance().  As with SNEAK, the player is not told the
true result: a failed attempt looks like a success unless a second roll
comes in under the player's perception.

Items and coins are hidden like DROP drops them (see cmd_drop()), except
that they go into the room's hidden item list and hidden coin totals,
where only a search finds them, and that the player must be able to see
(can_see()).

Returns 2 after an attempt to hide oneself (the delay is running), 0
when there is no player record or when "HIDE {word}" names neither an
item nor an amount of coins (handle_commands() then treats the line as
something else), and 1 otherwise.
*/
int EXPORT
cmd_hide(                          /* HIDE [{item} or {amount} {currency}] */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_HIDE, unused)    */
{
     int rc;                       /* value returned to the dispatcher     */
#ifndef GCWINNT
     int hidden;                   /* the coins were hidden in the room    */
#endif
     int charges;                  /* uses left on the carried copy        */
     int words;                    /* find_item_in_inventory(): words used */
#ifdef GCWINNT
     int hidden;                   /* the coins were hidden in the room    */
#endif
     char invslot;                 /* find_item_in_inventory(): slot found */
     int currency;                 /* currency named (CUR_...), -1 unknown */
     struct item *itm;             /* item named by the player             */
     struct room *rm;              /* the room the player is standing in   */
     int cnt;                      /* match count, then copies carried     */
     int i;                        /* inventory slot counter               */
     int light;                    /* can_see(): light level (not used)    */
     char *lightdesc;              /* can_see(): light description (unused)*/
     int chance;                   /* percent chance to hide successfully  */
     long itemno;                  /* number of the item being hidden      */
     long amount;                  /* coins the player wants to hide       */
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
          /* HIDE on its own: the player tries to hide in the room */
          plr->hidden=0;
          rc=2;
          if (is_inside_autocombat(usrnum) || is_being_attacked(usrnum)
           || plr->attackers > 0 || monster_could_attack(-1,plr)) {
               /* nobody can hide in the middle of a fight */
               prf("Attempting to hide...");
               tell_user(usrnum);
               prf(" You don't think you are hidden.\r");
               tell_user(usrnum);
               add_delay(usrnum,1);
          }
          else if (plr->status2&ST2_HELD) {
               prf("You can't seem to move anywhere to hide!\r");
               tell_user(usrnum);
          }
          else if (plr->status2&ST2_KNOCKEDDOWN) {
               prf("You are too stunned to move anywhere to hide!\r");
               tell_user(usrnum);
          }
          else if (delay_done(usrnum)) {
               /* the attempt costs one tick of command delay */
               prf(ANSI_CLRLINE);
               add_delay(usrnum,1);
               prf("Attempting to hide...");
               tell_user(usrnum);
#ifndef GCWINNT

#endif
               /* roll against the hide/sneak chance; 95 is its maximum */
               chance=calc_hide_sneak_chance(plr,95,usrnum);
               if (genrdn(0,100) < chance) {
                    plr->hidden=1;
                    prf("\r");
               }
               else if (genrdn(0,100) < plr->perception) {
                    /* failed, and the player's perception caught it */
                    prf(" You don't think you are hidden.\r");
               }
               else {
                    /* failed, but the player does not notice */
                    prf("\r");
               }
               tell_user(usrnum);
          }
          else {
               prf(ANSI_CLRLINE);
               prf("You must wait before you may do that!\r");
               tell_user(usrnum);
          }
     }
     else {
          /* which carried item does the player mean? (any item) */
          rstrin();
          cnt=0;
          itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&invslot,
                                     &cnt,SRCH_INVENTORY);
#ifndef GCWINNT

#endif
          /* several items fit the name: the player has been asked */
          if (cnt > 1) {
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
#ifndef GCWINNT

#endif
          if (itm != NULL) {
               itemno=itm->number;
#ifndef GCWINNT

#endif
               /* items marked no-drop cannot be hidden either */
               if (itm->nodrop) {
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("You may not hide that item!\r");
                    tell_user(usrnum);
                    return(rc);
               }
#ifndef GCWINNT

#endif
               /*
               A cursed item the player is wearing cannot be got rid of,
               unless the player carries a second copy of it.
               */
               if ((item_has_ability(ABL_CURSED,0L,itm)
                 || item_has_ability(ABL_MAJORCURSE,0L,itm))
                && user_is_wearing(usrnum,itemno)) {
                    cnt=0;
                    for (i=0 ; i < NINVITEMS ; i++) {
                         if (plr->items[i] == itemno) {
                              cnt++;
                         }
                    }
                    if (cnt < 2) {
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("You may not hide that item!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
               }
#ifndef GCWINNT

#endif
               /* hiding something needs light to see by */
               if (!can_see(usrnum,plr,&light,&lightdesc)) {
                    return(rc);
               }
#ifndef GCWINNT

#endif
               /* hiding the readied light source puts it out first */
               if (invslot == plr->readied) {
                    remove_armour(usrnum,margv[1],0);
               }
#ifndef GCWINNT

#endif
               /* move the item into the room's hidden item list (1) */
               itm=get_item_data(itemno);
               remove_item_from_inventory(usrnum,itemno,&charges,NULL);
               if (add_item_to_room(plr->room,plr->map,itemno,1,charges)
                != -1) {
                    prf("You hid %s.\r",itm->name);
                    tell_user(usrnum);
               }
               else {
                    /* the hidden item list is full: give it back */
                    add_item_to_inventory(usrnum,0L,charges,itm);
                    prf(ANSI_LTREDBLK);
                    prf("There is no room to hide %s here.\r",itm->name);
                    tell_user(usrnum);
               }
          }
          else {
               /* no such item: perhaps "HIDE {amount} {currency}" */
               if (margc >= 3) {
                    amount=atol(margv[1]);
                    if (amount > 0) {
                         currency=match_string(margv[2],currnames,0);
                         if (currency != -1) {
                              /*
                              Move the coins from the purse to the room's
                              hidden coin totals if the player has that
                              many; the room record is marked changed so
                              that they are saved with it.
                              */
                              hidden=0;
                              rm=get_room_data(plr->room,plr->map);
                              switch (currency) {
                              default:
                                   internal_error("hide currency",usrnum);
                                   break;
                              case CUR_COPPER:
                                   if (plr->copper >= amount) {
                                        plr->copper-=amount;
                                        rm->hidcopper+=amount;
                                        hidden=1;
                                        rm->changed=1;
                                        break;
                                   }
                                   break;
                              case CUR_SILVER:
                                   if (plr->silver >= amount) {
                                        plr->silver-=amount;
                                        rm->hidsilver+=amount;
                                        rm->changed=1;
                                        hidden=1;
                                        break;
                                   }
                                   break;
                              case CUR_GOLD:
                                   if (plr->gold >= amount) {
                                        plr->gold-=amount;
                                        rm->hidgold+=amount;
                                        rm->changed=1;
                                        hidden=1;
                                        break;
                                   }
                                   break;
                              case CUR_PLATINUM:
                                   if (plr->platinum >= amount) {
                                        plr->platinum-=amount;
                                        rm->hidplatinum+=amount;
                                        rm->changed=1;
                                        hidden=1;
                                        break;
                                   }
                                   break;
                              case CUR_RUNIC:
                                   if (plr->runic >= amount) {
                                        plr->runic-=amount;
                                        rm->hidrunic+=amount;
                                        rm->changed=1;
                                        hidden=1;
                                        break;
                                   }
                                   break;
                              }
                              if (hidden) {
                                   prf(ANSI_NORMAL);
                                   prf("You hid %s %s.\r",spr("%lu",amount),
                                       proper_currency_name(amount,currency));
                                   tell_user(usrnum);
                              }
                              else {
                                   prf(ANSI_LTREDBLK);
                                   prf("You don't have %s %s to hide!\r",
                                       spr("%lu",amount),
                                       proper_currency_name(amount,currency));
                                   tell_user(usrnum);
                              }
                         }
                         else {
                              /* the second word is not a currency */
                              prf(ANSI_LTREDBLK);
                              prf("Syntax: HIDE %s {Currency}\r",
                                  spr("%lu",amount));
                              tell_user(usrnum);
                         }
                    }
                    else {
                         /* not an amount: not ours to handle */
                         rc=0;
                    }
               }
               else {
                    /* "HIDE {word}" that is no item: not ours either */
                    rc=0;
               }
          }
     }
#ifndef GCWINNT

#endif
     /* hiding changes what the player carries and how well hidden */
     calculate_secondary_stats(usrnum,2);
     return(rc);
}

/*
The LIGHT command.  Called by handle_commands() (LJNCMDS) for CMD_LIGHT.

"LIGHT" on its own tells the player how bright it is where he stands
(get_light_level()); a sysop with SYSOP DEBUG on also sees the number
behind the description.

"LIGHT {item}" lights a carried light source (item type ITEM_LIGHT; the
search only offers light sources).  The player must be allowed to use
the item (user_can_use()) and must not have a light readied already.
The item's own "use" effects then run (use_no_target(), which also adds
the item's light); when something happened, the item's inventory slot
becomes the readied light (player.readied) and the player and the room
are told.  A light source with no uses left must be recharged first.

Returns 1 when the command was handled, and 0 when there is no player
record or the word names no light source the player carries, which lets
the dispatcher treat the input as something else.

Code shape.  "You may not light that item!" ends with its own
return(rc); every other message falls through to the return(rc) at the
bottom.  The two exits behave the same, but only this form gives the
original's jump layout at 23:71C4-71C8 (see the comment there).
*/
int EXPORT
cmd_light(                         /* LIGHT [{item}]                       */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code, passed on to the     */
                                   /*   item's use routine                 */
{
     int rc;                       /* value returned to the dispatcher     */
     int charges;                  /* uses left on the carried copy        */
     int words;                    /* find_item_in_inventory(): words used */
     char invslot;                 /* find_item_in_inventory(): slot found */
     struct item *itm;             /* item named by the player             */
     char used;                    /* use_no_target() did something        */
     int cnt;                      /* number of items that fit the name    */
     long itemno;                  /* number of the item being lit         */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     if (margc == 1) {
          /*
          These two locals belong to this block: the original's frame has
          them below the compiler's temporary for "itm != NULL" (bp-0x14,
          see below), at bp-0x18 and bp-0x1A, which is where BC 4.52 puts
          the locals of an inner block (found by experiment).
          */
          char *desc;              /* words describing the light level     */
          int level;               /* the light level as a number          */

          /* LIGHT on its own: how bright is it here? */
          desc=NULL;
          level=get_light_level(usrnum,NULL,&desc);
          prf("The current light level is %s\r",desc);
          if (uflags[usrnum].debug) {
               prf("Debug Light value: %d\r",level);
          }
          tell_user(usrnum);
     }
     else {
          /* which carried light source does the player mean? */
          rstrin();
          cnt=0;
          itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&invslot,
                                     &cnt,SRCH_INVENTORY|SRCH_LIGHT);

          /*
          Several items fit the name: the "which one did you mean?" list
          has been offered to the player, so stop here.
          */
          if (cnt > 1) {
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);

          /*
          "itm != NULL" is tested here and again in the else-if below; the
          compiler keeps the first result in a temporary (bp-0x14,
          23:7187) and reuses it, as in wildcard_match() (LJNMISC5).
          A charge count of -1 means unlimited uses.
          */
          if (itm != NULL && charges != 0) {
               itemno=itm->number;
               if (!user_can_use(plr,itm)) {
                    /*
                    A class, race, alignment or level restriction forbids
                    the item.  This return(rc) is the original's: the
                    block then leaves by its own jump to the return
                    instead of meeting the other messages at the end of
                    the if/else, and the compiler first makes it the copy
                    that the recharge message (23:7331) shares, then
                    merges it into "You already have something lit!",
                    which leaves the stubs at 23:71C4-71C8.
                    */
                    prf("You may not light that item!\r");
                    tell_user(usrnum);
                    return(rc);
               }
               itm=get_item_data(itemno);
               if (itm->type == ITEM_LIGHT) {
                    if (plr->readied != -1) {
                         /* only one light can be readied at a time */
                         prf("You already have something lit!\r");
                         tell_user(usrnum);
                    }
                    else {
                         /*
                         Run the item's "use" effects.  The item record is
                         fetched again afterwards because the call may
                         have reused the item buffer.
                         */
                         clrprf();
                         used=use_no_target(itm,usrnum,cmd);
                         itm=get_item_data(itemno);
                         if (used) {
                              /* the slot is now the readied light */
                              plr->readied=invslot;
                              prf("You lit the %s.\r",itm->name);
                              tell_user(usrnum);
                              prf("%s lights %s %s.\r",plr->firstname,
                                  get_possessive_pronoun(usrnum),itm->name);
                              tell_room(plr->map,plr->room,usrnum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                         }
                    }
               }
               else {
                    /* not a light source */
                    prf("%sYou cannot light %s!\r",ANSI_LTREDBLK,itm->name);
                    tell_user(usrnum);
               }
          }
          else if (itm != NULL && charges == 0 && itm->type == ITEM_LIGHT) {
               /* a light source that has burnt out */
               prf("You must recharge that before you may light it "
                   "again.\r");
               tell_user(usrnum);
          }
          else {
               /* nothing to light: not ours to handle */
               rc=0;
          }
     }
     return(rc);
}

/*
The EAT command.  Called by handle_commands() (LJNCMDS) for CMD_EAT.

"EAT {item}" eats a carried food item (item type ITEM_FOOD; the search
only offers food).  The player must be allowed to use the item
(user_can_use()) and it must have a use left.  The player is told what
he ate, and unless he is hidden the room sees it too.  Then the item's
own "use" effects run (use_no_target(): healing and the like).  When
they did something, one use is taken from the item (deduct_item_charge(),
which also removes an item whose last use is gone); when they did
nothing, the player's food level (player.hunger) goes up by one and the
item keeps its use.  That is how the original is written.

Returns 1 when the item was eaten, and 0 in every other case (no player
record, no item named, not food, not usable, no uses left).  None of
those cases prints anything here, so the dispatcher can treat the input
as something else.

Code shape.  The nested if/else with "return(0)" in each else-part
reproduces the original's layout: the dead jumps at 23:7534-753C are the
leftovers of those else-parts and of the end of each if.  The last of
these return(0)s is the one the others jump to (23:753E).
*/
int EXPORT
cmd_eat(                           /* EAT {item}                           */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code, passed on to the     */
                                   /*   item's use routine                 */
{
     int charges;                  /* uses left on the carried copy        */
     int words;                    /* find_item_in_inventory(): words used */
     char invslot;                 /* find_item_in_inventory(): slot found */
     int rc;                       /* value returned to the dispatcher     */
     char used;                    /* use_no_target() did something        */
     struct item *itm;             /* item named by the player             */
     int cnt;                      /* number of items that fit the name    */
     long itemno;                  /* number of the item being eaten       */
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
     /* EAT on its own is not ours */
     if (margc == 1) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* which carried food does the player mean? */
     rstrin();
     cnt=0;
     itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&invslot,
                                &cnt,SRCH_INVENTORY|SRCH_FOOD);
#ifndef GCWINNT

#endif
     /* several items fit the name: the player has been asked which */
     if (cnt > 1) {
          terminate_multiple_matches(0);
          return(1);
     }
     terminate_multiple_matches(1);
#ifdef GCWINNT
     if (itm != NULL) {
          itemno=itm->number;
          if (!user_can_use(plr,itm)) {
                         return(0);
          }
          else {
               itm=get_item_data(itemno);
               if (itm->type == ITEM_FOOD) {
                    if (charges != 0) {
                         /* tell the player, then the room unless he is hidden */
                         prf("You eat the %s.\r",itm->name);
                         tell_user(usrnum);
#else
     if (itm == NULL) {
          return(0);
     }

     itemno=itm->number;
     if (user_can_use(plr,itm)) {
          itm=get_item_data(itemno);
          if (itm->type == ITEM_FOOD) {
               if (charges != 0) {
                    /* tell the player, then the room unless he is hidden */
                    prf("You eat the %s.\r",itm->name);
                    tell_user(usrnum);
                    clrprf();
                    if (!plr->hidden) {
                         prf("%s eats %s.\r",plr->firstname,itm->name);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
#endif
                         clrprf();
#ifdef GCWINNT
                         if (!plr->hidden) {
                              prf("%s eats %s.\r",plr->firstname,itm->name);
                              tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                        TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                              clrprf();
                         }
                         /*
                         Run the item's "use" effects, and fetch the item record
                         again because the call may have reused the buffer.
                         */
                         used=use_no_target(itm,usrnum,cmd);
                         itm=get_item_data(itemno);
                         if (!used) {
                              /* nothing happened: one point of food level */
                              plr->hunger++;
                         }
                         else {
                              /* something happened: the item loses a use */
                              deduct_item_charge(usrnum,itm,&charges);
                         }
#else
                    }

                    /*
                    Run the item's "use" effects, and fetch the item record
                    again because the call may have reused the buffer.
                    */
                    used=use_no_target(itm,usrnum,cmd);
                    itm=get_item_data(itemno);
                    if (!used) {
                         /* nothing happened: one point of food level */
                         plr->hunger++;
#endif
                    }
                    else {
#ifdef GCWINNT
                         /* no uses left */
                         return(0);
#else
                         /* something happened: the item loses a use */
                         deduct_item_charge(usrnum,itm,&charges);
#endif
                    }
               }
               else {
#ifdef GCWINNT
                    /* not food */
#else
                    /* no uses left */
#endif
                    return(0);
               }
          }
#ifdef GCWINNT
               }
               else {
                    return(0);
               }
          return(rc);
#else
          else {
               /* not food */
               return(0);
          }
     }
     else {
          /* a class, race, alignment or level restriction forbids it */
          return(0);
     }
     return(rc);
#endif
}

/*
The DRINK command.  Called by handle_commands() (LJNCMDS) for CMD_DRINK.

"DRINK {item}" drinks a carried drink (item type ITEM_DRINK; the search
only offers drinks).  It works like cmd_eat() above: the player and,
unless he is hidden, the room are told; the item's "use" effects run;
when they did something one use is taken from the item, and when they
did nothing the player's drink level (player.thirst) goes up by one.
The one difference is an empty drink: instead of returning 0 silently
as EAT does, DRINK tells the player "There is nothing more that {item}
can do for you." and returns 1.

Returns 1 when the command was handled, and 0 when there is no player
record, no item was named, or the item is not a drink or may not be
used by the player.

Code shape: as in cmd_eat(); the dead jumps at 23:773F and 23:7769-776D
are the leftovers of the nested if/else.
*/
int EXPORT
cmd_drink(                         /* DRINK {item}                         */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code, passed on to the     */
                                   /*   item's use routine                 */
{
     int charges;                  /* uses left on the carried copy        */
     int words;                    /* find_item_in_inventory(): words used */
     char invslot;                 /* find_item_in_inventory(): slot found */
     int rc;                       /* value returned to the dispatcher     */
     char used;                    /* use_no_target() did something        */
     struct item *itm;             /* item named by the player             */
     int cnt;                      /* number of items that fit the name    */
     long itemno;                  /* number of the item being drunk       */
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
     /* DRINK on its own is not ours */
     if (margc == 1) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* which carried drink does the player mean? */
     rstrin();
     cnt=0;
     itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&invslot,
                                &cnt,SRCH_INVENTORY|SRCH_DRINK);
#ifndef GCWINNT

#endif
     /* several items fit the name: the player has been asked which */
     if (cnt > 1) {
          terminate_multiple_matches(0);
          return(1);
     }
     terminate_multiple_matches(1);
#ifdef GCWINNT
     if (itm != NULL) {
          itemno=itm->number;
          if (!user_can_use(plr,itm)) {
                         return(0);
          }
          else {
               itm=get_item_data(itemno);
               if (itm->type == ITEM_DRINK) {
                    if (charges != 0) {
                         /* tell the player, then the room unless he is hidden */
                         prf("You drink the %s.\r",itm->name);
                         tell_user(usrnum);
#else
     if (itm == NULL) {
          return(0);
     }

     itemno=itm->number;
     if (user_can_use(plr,itm)) {
          itm=get_item_data(itemno);
          if (itm->type == ITEM_DRINK) {
               if (charges != 0) {
                    /* tell the player, then the room unless he is hidden */
                    prf("You drink the %s.\r",itm->name);
                    tell_user(usrnum);
                    clrprf();
                    if (!plr->hidden) {
                         prf("%s drinks %s.\r",plr->firstname,itm->name);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
#endif
                         clrprf();
#ifdef GCWINNT
                         if (!plr->hidden) {
                              prf("%s drinks %s.\r",plr->firstname,itm->name);
                              tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                        TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                              clrprf();
                         }
                         /*
                         Run the item's "use" effects, and fetch the item record
                         again because the call may have reused the buffer.
                         */
                         used=use_no_target(itm,usrnum,cmd);
                         itm=get_item_data(itemno);
                         if (!used) {
                              /* nothing happened: one point of drink level */
                              plr->thirst++;
                         }
                         else {
                              /* something happened: the item loses a use */
                              deduct_item_charge(usrnum,itm,&charges);
                         }
#else
                    }

                    /*
                    Run the item's "use" effects, and fetch the item record
                    again because the call may have reused the buffer.
                    */
                    used=use_no_target(itm,usrnum,cmd);
                    itm=get_item_data(itemno);
                    if (!used) {
                         /* nothing happened: one point of drink level */
                         plr->thirst++;
#endif
                    }
                    else {
#ifdef GCWINNT
                         /* no uses left: say so (EAT stays silent here) */
                         prf("There is nothing more that %s can do for you.\r",
                             itm->name);
                         tell_user(usrnum);
#else
                         /* something happened: the item loses a use */
                         deduct_item_charge(usrnum,itm,&charges);
#endif
                    }
               }
               else {
#ifdef GCWINNT
                    /* not a drink */
                    return(0);
#else
                    /* no uses left: say so (EAT stays silent here) */
                    prf("There is nothing more that %s can do for you.\r",
                        itm->name);
                    tell_user(usrnum);
#endif
               }
          }
#ifdef GCWINNT
               }
               else {
                    return(0);
               }
          return(rc);
#else
          else {
               /* not a drink */
               return(0);
          }
     }
     else {
          /* a class, race, alignment or level restriction forbids it */
          return(0);
     }
     return(rc);
#endif
}

/*
The GIVE command: hands coins or a carried item to another player in the
same room.  Called by handle_commands() (LJNCMDS) for CMD_GIVE.

     GIVE {amount} {currency} TO {player}
     GIVE {item} TO {player}

The first word decides the form: a number above zero means coins, any
other word is taken as the start of an item name.

Coins: the player must have that many of the currency.  They all move
into the other player's purse first; then, while the receiver is
carrying more than he can (get_max_weight()), coins go back one at a
time (at most 500 of them), so the receiver ends up with only what he
can carry.  The amount actually given is reported to both players and
the room is told that coins changed hands.  Both records are saved.

Items: items marked no-drop cannot be given away, and neither can a
cursed item the player is wearing unless a second copy is carried.  A
readied item is unreadied first (remove_armour()).  The item then moves
from one inventory to the other; when the receiver has no room for it,
it goes back to the giver.

Players who switched receiving off (SET RECEIVE, PS_NORECEIVE) refuse
every offer.  A hidden receiver can only be given to by a player who
sees hidden things (ST_SEEHIDDEN).

Returns 1 when the command was handled (also when it was refused with a
message), and 0 when it was malformed or named nobody, which lets the
dispatcher treat the input as something else.

Code shape.  Most refusals that have shown their message leave through
the return(rc) at the bottom: in the coin form "Why would you
want to give to that?" and "refuses your offer" end with break (out of
the switch on what the name matched), the usage messages and the
finished coin transfer simply run on to the end, and in the item form
"refuses your offer" breaks out the same way, while the no-drop and
cursed-item refusals return(rc) in place, as cmd_drop() does.  BC 4.52
merges the identical message tails of these exits (prf, prf, tell_user)
into one copy, and which copy is kept depends on how each exit leaves:
this layout reproduces the original byte for byte, including the two
unreachable jumps the merging leaves after the coin form's "refuses
your offer" (23:78FC, 23:78FF).  That it is the original's own spelling
is inferred from that match.
*/
int EXPORT
cmd_give(                          /* GIVE {what} TO {player}              */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_GIVE, unused)    */
{
     int amt;                      /* coins to give, then coins given      */
#ifndef GCWINNT
     int j;                        /* coins handed back for weight         */
#endif
     int charges;                  /* uses left on the item given          */
     int words;                    /* words of the item name typed         */
     char slot;                    /* inventory slot of the item           */
     int rc;                       /* value returned to the dispatcher     */
     int avail;                    /* weight the receiver can still carry  */
     int cur;                      /* currency named (CUR_...)             */
     struct player *tplr;          /* the player receiving                 */
     long tgt;                     /* channel of the receiver              */
     int type;                     /* what the name matched (FTT_...)      */
     struct item *itm;             /* the item being given                 */
#ifdef GCWINNT
     long itemno;
     int j;                  /* its item number                      */
#else
     long itemno;                  /* its item number                      */
#endif
     int extra;                    /* find_action_target() detail, unused  */
     int count;                    /* matches found, then copies carried   */
     int i;                        /* inventory slot counter               */
     unsigned long maxwgt;         /* most the receiver can carry          */
#ifdef GCWINNT
     avail=0;
     avail=0;
     avail=0;
     avail=0;
     avail=0;
     avail=0;
     avail=0;
     avail=0;
     i=0;
     i=0;
     i=0;
     i=0;
     i=0;
#else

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
     /* every form has at least four words: GIVE x [y] TO z */
     if (margc < 4) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* giving something away gives away where you are, too */
     plr->status&=~ST_SNEAKING;
     plr->hidden=0;
#ifndef GCWINNT

#endif
     amt=(int)atol(margv[1]);
     if (amt > 0) {
          /*
          GIVE {amount} {currency} TO {player}
          */
          cur=match_string(margv[2],currnames,0);
          if (cur != -1) {
               if (sameto(margv[3],"to")) {
                    /* find the receiver among the players in the room */
                    rstrin();
                    tgt=find_action_target(plr->room,plr->map,margv[4],&type,
                                           &extra,&count,
                                           SRCH_MONSTERS|SRCH_USERS
                                           |SRCH_NOTSELF);
                    if (type&FTT_MULTIPLE) {
                         /* several fit the name: "which one?" was shown */
                         terminate_multiple_matches(0);
                         return(1);
                    }
                    terminate_multiple_matches(1);
                    switch (type) {
                    default:
                         /* a monster, or nothing at all */
                         prf(ANSI_CLRLINE ANSI_LTREDBLK);
                         prf("Why would you want to give to that?\r");
                         tell_user(usrnum);
                         break;
                    case FTT_USER:
                         tplr=get_player((int)tgt);
                         if (tplr != NULL) {
                              /* hidden: only seen with ST_SEEHIDDEN */
                              if (tplr->hidden != 0
                               && !(plr->status&ST_SEEHIDDEN)) {
                                   prf(ANSI_CLRLINE ANSI_LTREDBLK);
                                   prf("Why would you want to give to "
                                       "that?\r");
                                   tell_user(usrnum);
                                   break;
                              }
#ifndef GCWINNT

#endif
                              /* the receiver does not accept gifts */
                              if (tplr->settings&PS_NORECEIVE) {
                                   prf(ANSI_CLRLINE ANSI_LTREDBLK);
                                   prf("%s refuses your offer.\r",
                                       tplr->firstname);
                                   tell_user(usrnum);
                                   break;
                              }
#ifndef GCWINNT

#endif
                              /*
                              How much more can the receiver carry?  The
                              difference is taken in ints (G8, 23:7921),
                              and every unit of weight is worth three
                              coins.  Never give more than that.
                              */
                              maxwgt=get_max_weight(-1,tplr);
                              avail=(int)maxwgt-((int)get_coin_weight(-1,tplr)
                                                 +tplr->wgt);
                              avail*=3;
                              if (avail < 0) {
                                   amt=0;
                              }
                              else if (avail < amt) {
                                   amt=avail;
                              }
                              switch (cur) {
                              default:
                                   internal_error("give currency",usrnum);
                                   break;
                              case CUR_COPPER:
                                   if (amt <= plr->copper) {
                                        plr->copper-=amt;
                                        tplr->copper+=amt;
                                        j=0;
                                        while (tplr->wgt
                                              +get_coin_weight(-1,tplr)
                                             > maxwgt
                                            && tplr->copper > 0 && j < 500
                                            && amt > 0) {
                                             j++;
                                             tplr->copper--;
                                             plr->copper++;
                                             amt--;
                                        }
                                        prf(ANSI_CLRLINE);
                                        prf("You gave %s %d copper\r",
                                            tplr->firstname,amt);
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE);
                                        prf("%s gave you %d copper\r",
                                            plr->firstname,amt);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s some coins.\r",
                                            plr->firstname,tplr->firstname);
                                        tell_room(plr->map,plr->room,usrnum,
                                                  (int)tgt,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE);
                                        prf("You do not have that much "
                                            "copper!\r");
                                        tell_user(usrnum);
                                   }
                                   break;
                              case CUR_SILVER:
                                   if (amt <= plr->silver) {
                                        plr->silver-=amt;
                                        tplr->silver+=amt;
                                        j=0;
                                        while (tplr->wgt
                                              +get_coin_weight(-1,tplr)
                                             > maxwgt
                                            && tplr->silver > 0 && j < 500
                                            && amt > 0) {
                                             j++;
                                             tplr->silver--;
                                             plr->silver++;
                                             amt--;
                                        }
                                        prf(ANSI_CLRLINE);
                                        prf("You gave %s %d silver\r",
                                            tplr->firstname,amt);
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE);
                                        prf("%s gave you %d silver\r",
                                            plr->firstname,amt);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s some coins.\r",
                                            plr->firstname,tplr->firstname);
                                        tell_room(plr->map,plr->room,usrnum,
                                                  (int)tgt,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE);
                                        prf("You do not have that much "
                                            "silver!\r");
                                        tell_user(usrnum);
                                   }
                                   break;
                              case CUR_GOLD:
                                   if (amt <= plr->gold) {
                                        plr->gold-=amt;
                                        tplr->gold+=amt;
                                        j=0;
                                        while (tplr->wgt
                                              +get_coin_weight(-1,tplr)
                                             > maxwgt
                                            && tplr->gold > 0 && j < 500
                                            && amt > 0) {
                                             j++;
                                             tplr->gold--;
                                             plr->gold++;
                                             amt--;
                                        }
                                        prf(ANSI_CLRLINE);
                                        prf("You gave %s %d gold\r",
                                            tplr->firstname,amt);
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE);
                                        prf("%s gave you %d gold\r",
                                            plr->firstname,amt);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s some coins.\r",
                                            plr->firstname,tplr->firstname);
                                        tell_room(plr->map,plr->room,usrnum,
                                                  (int)tgt,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE);
                                        prf("You do not have that much "
                                            "gold!\r");
                                        tell_user(usrnum);
                                   }
                                   break;
                              case CUR_PLATINUM:
                                   if (amt <= plr->platinum) {
                                        plr->platinum-=amt;
                                        tplr->platinum+=amt;
                                        j=0;
                                        while (tplr->wgt
                                              +get_coin_weight(-1,tplr)
                                             > maxwgt
                                            && tplr->platinum > 0 && j < 500
                                            && amt > 0) {
                                             j++;
                                             tplr->platinum--;
                                             plr->platinum++;
                                             amt--;
                                        }
                                        prf(ANSI_CLRLINE);
                                        prf("You gave %s %d platinum\r",
                                            tplr->firstname,amt);
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE);
                                        prf("%s gave you %d platinum\r",
                                            plr->firstname,amt);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s some coins.\r",
                                            plr->firstname,tplr->firstname);
                                        tell_room(plr->map,plr->room,usrnum,
                                                  (int)tgt,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE);
                                        prf("You do not have that much "
                                            "platinum!\r");
                                        tell_user(usrnum);
                                   }
                                   break;
                              case CUR_RUNIC:
                                   if (amt <= plr->runic) {
                                        plr->runic-=amt;
                                        tplr->runic+=amt;
                                        j=0;
                                        while (tplr->wgt
                                              +get_coin_weight(-1,tplr)
                                             > maxwgt
                                            && tplr->runic > 0 && j < 500
                                            && amt > 0) {
                                             j++;
                                             tplr->runic--;
                                             plr->runic++;
                                             amt--;
                                        }
                                        prf(ANSI_CLRLINE);
                                        prf("You gave %s %d %s\r",
                                            tplr->firstname,amt,usrcurnm);
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE);
                                        prf("%s gave you %d %s\r",
                                            plr->firstname,amt,usrcurnm);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s some coins.\r",
                                            plr->firstname,tplr->firstname);
                                        tell_room(plr->map,plr->room,usrnum,
                                                  (int)tgt,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   else {
                                        prf(ANSI_CLRLINE);
                                        prf("You do not have that many %s!\r",
                                            currnames[CUR_RUNIC]);
                                        tell_user(usrnum);
                                   }
                                   break;
                              }
                              /* save both records; then on to return(rc) */
                              save_player(usrnum);
                              save_player((int)tgt);
                         }
                    }
               }
               else {
                    /* no TO after the currency: show the usage */
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("Syntax: GIVE {amount} {currency} TO {someone}\r");
                    tell_user(usrnum);
               }
          }
          else {
               /* not a currency name: show the usage */
               prf(ANSI_CLRLINE ANSI_LTREDBLK);
               prf("Syntax: GIVE {amount} {currency} TO {someone}\r");
               tell_user(usrnum);
          }
     }
     else {
          /*
          GIVE {item} TO {player}: which carried item is meant?
          */
          rstrin();
          count=0;
          itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&slot,
                                     &count,SRCH_INVENTORY);
          if (count > 1) {
               /* several fit the name: "which one?" was shown */
               terminate_multiple_matches(0);
               return(1);
          }
          terminate_multiple_matches(1);
#ifndef GCWINNT

#endif
          /* the name matched nothing the player carries: not a GIVE */
          if (itm != NULL) {
               itemno=itm->number;
#ifndef GCWINNT

#endif
               /* items marked no-drop always stay with the player */
               if (itm->nodrop) {
                    prf(ANSI_CLRLINE ANSI_LTREDBLK);
                    prf("You may not give that item away!\r");
                    tell_user(usrnum);
                    return(rc);
               }
#ifndef GCWINNT

#endif
               /*
               A cursed item the player is wearing cannot be got rid of, unless
               the player carries a second copy of it.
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
                         prf("You may not give that item away!\r");
                         tell_user(usrnum);
                         return(rc);
                    }
               }
#ifndef GCWINNT

#endif
               /* giving away the readied item unreadies it first */
               parsin();
               if (slot == plr->readied) {
                    remove_armour(usrnum,margv[1],0);
               }
#ifndef GCWINNT

#endif
               /* the name took "words" words: TO and receiver follow */
               if (sameto(margv[words+1],"to")) {
                    rstrin();
                    tgt=find_action_target(plr->room,plr->map,
                                           margv[words+2],&type,&extra,
                                           &count,
                                           SRCH_MONSTERS|SRCH_USERS
                                           |SRCH_NOTSELF);
                    if (type&FTT_MULTIPLE) {
                         /* several fit the name: "which one?" was shown */
                         terminate_multiple_matches(0);
                         return(1);
                    }
                    terminate_multiple_matches(1);
                    switch (type) {
                    default:
                         /* not a player: not a GIVE command after all */
                         return(0);
                    case FTT_USER:
                         tplr=get_player((int)tgt);
                         if (tplr != NULL) {
                              /* a hidden player cannot be found to give to */
                              if (tplr->hidden != 0
                               && !(plr->status&ST_SEEHIDDEN)) {
                                   return(0);
                              }
#ifndef GCWINNT

#endif
                              /* the receiver does not accept gifts */
                              if (tplr->settings&PS_NORECEIVE) {
                                   prf(ANSI_CLRLINE);
                                   prf("%s refuses your offer.\r",
                                       tplr->firstname);
                                   tell_user(usrnum);
                                   break;
                              }
#ifndef GCWINNT

#endif
                              /* move the item between the inventories */
                              itm=get_item_data(itemno);
                              if (itm != NULL) {
                                   remove_item_from_inventory(usrnum,itemno,
                                                              &charges,NULL);
                                   if (add_item_to_inventory((int)tgt,0L,
                                                             charges,itm)) {
                                        save_player(usrnum);
                                        save_player((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        itm=get_item_data(itemno);
                                        prf("You just gave %s to %s.\r",
                                            itm->name,
                                            get_user_name((int)tgt));
                                        tell_user(usrnum);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave you %s.\r",
                                            get_user_name(usrnum),itm->name);
                                        prf_prompt((int)tgt);
                                        tell_user((int)tgt);
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s something.\r",
                                            get_user_name(usrnum),
                                            get_user_name((int)tgt));
                                        tell_room(plr->map,plr->room,usrnum,
                                                  (int)tgt,TRN_ALWAYS,TRB_ALL,
                                                  TELL_PROMPT,TELL_NOCOLOR);
                                   }
                                   else {
                                        /* no room: the item goes back */
                                        tell_user((int)tgt);
                                        prf("%s cannot accept your offer.\r",
                                            get_user_name((int)tgt));
                                        tell_user(usrnum);
                                        add_item_to_inventory(usrnum,0L,
                                                              charges,itm);
                                   }
                              }
                              break;
                         }
                    }
               }
               else {
                    /* no TO after the item name: not a GIVE command */
                    return(0);
               }
          }
          else {
               return(0);
          }
     }
#ifndef GCWINNT

#endif
     /* the common exit: tell the dispatcher the command was handled */
     return(rc);
}

/*
The EQUIP command: readies a weapon or puts on a piece of armour from
the inventory.  Called by handle_commands() (LJNCMDS) for CMD_EQUIP.
EQUIP alone lists what the player could equip (display_inventory_items());
EQUIP {item} looks for an item the player carries but does not use yet,
then hands it to ready_weapon() when it is a weapon and to wear_armour()
for anything else.  Returns 1, or 0 when there is no player record.
*/
int EXPORT
cmd_equip(                         /* EQUIP [{item}]                       */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_EQUIP, unused)   */
{
     int charges;                  /* find_item_in_inventory(): uses left  */
     int words;                    /* find_item_in_inventory(): words used */
     char slot;                    /* find_item_in_inventory(): slot found */
     int rc;                       /* value returned to the dispatcher     */
     struct item *itm;             /* the item named                       */
     int count;                    /* find_item_in_inventory(): matches    */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     if (margc == 1) {
          /* EQUIP alone: list the carried items not in use */
          display_inventory_items(usrnum);
     }
     else {
          /* find an item the player carries but does not use yet */
          rstrin();
          count=0;
          itm=find_item_in_inventory(usrnum,margv[1],&charges,&words,&slot,
                                     &count,SRCH_UNWORN);
          terminate_multiple_matches(1);
          if (itm != NULL) {
               /* equipping takes the player out of sneaking and hiding */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               if (itm->type == ITEM_WEAPON) {
                    ready_weapon(usrnum,margv[1],itm);
               }
               else {
                    wear_armour(usrnum,margv[1],itm);
               }
          }
          else {
               prf("You do not have %s left unequipped.\r",margv[1]);
               tell_user(usrnum);
          }
     }
     return(rc);
}

/*
The DEPOSIT command: puts copper farthings into the player's account at
the bank he is standing in.  Called by handle_commands() (LJNCMDS) for
CMD_DEPOSIT.  The room must be a shop room whose shop is a bank
(SHOP_BANK).  The amount is read from the second word; more than nine
digits counts as zero, so that the long cannot overflow.  deposit_gold()
(LJNUTIL) moves the money and reports to the player, and the room sees
the deposit.  Returns 1, or 0 when there is no player record.
*/
int EXPORT
cmd_deposit(                       /* DEPOSIT {amount in copper}           */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_DEPOSIT, unused) */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the player stands in        */
     struct shop *shp;             /* its shop (must be a bank)            */
     unsigned long amount;         /* copper to deposit                    */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     rm=get_room_data(plr->room,plr->map);
     if (rm != NULL && rm->type == ROOM_SHOP) {
          shp=get_shop_data(rm->shopnum);
          if (shp != NULL && shp->type == SHOP_BANK) {
               if (margc < 2) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: DEPOSIT {Amount to deposit in copper}\r");
                    tell_user(usrnum);
               }
               else {
                    /* doing business ends sneaking and hiding */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;

                    /* ten digits or more could overflow: count as zero */
                    if (strlen(margv[1]) > 9) {
                         amount=0L;
                    }
                    else {
                         amount=atol(margv[1]);
                    }
                    if (amount > 0) {
                         deposit_gold(shp->number,usrnum,amount);
                         prf(ANSI_CLRLINE);
                         prf("You see %s making a deposit.\r",plr->firstname);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
                    else {
                         prf(ANSI_LTREDBLK);
                         prf("Please specify a more reasonable amount.\r");
                         tell_user(usrnum);
                    }
               }
          }
          else {
               prf(ANSI_LTREDBLK);
               prf("You cannot DEPOSIT if you are not in a bank!\r");
               tell_user(usrnum);
          }
     }
     else {
          prf(ANSI_LTREDBLK);
          prf("You cannot DEPOSIT if you are not in a bank!\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
The WITHDRAW command: takes copper farthings out of the player's account
at the bank he is standing in.  Called by handle_commands() (LJNCMDS)
for CMD_WITHDRAW.  The checks are those of cmd_deposit(), and
withdraw_gold() (LJNUTIL) does the work and reports to the player.
Returns 1, or 0 when there is no player record.
*/
int EXPORT
cmd_withdraw(                      /* WITHDRAW {amount in copper}          */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_WITHDRAW, unused) */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the player stands in        */
     struct shop *shp;             /* its shop (must be a bank)            */
     unsigned long amount;         /* copper to withdraw                   */

     rc=1;
     if (plr == NULL) {
          return(0);
     }

     /* doing anything ends resting and meditating */
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;

     rm=get_room_data(plr->room,plr->map);
     if (rm != NULL && rm->type == ROOM_SHOP) {
          shp=get_shop_data(rm->shopnum);
          if (shp != NULL && shp->type == SHOP_BANK) {
               if (margc != 2) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: WITHDRAW {Amount to withdraw in copper}\r");
                    tell_user(usrnum);
               }
               else {
                    /* doing business ends sneaking and hiding */
                    plr->status&=~ST_SNEAKING;
                    plr->hidden=0;

                    /* ten digits or more could overflow: count as zero */
                    if (strlen(margv[1]) > 9) {
                         amount=0L;
                    }
                    else {
                         amount=atol(margv[1]);
                    }
                    if (amount > 0) {
                         withdraw_gold(shp->number,usrnum,amount);
                         prf(ANSI_CLRLINE);
                         prf("You see %s making a withdrawal.\r",
                             plr->firstname);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
                    else {
                         prf(ANSI_LTREDBLK);
                         prf("Please specify a more reasonable amount.\r");
                         tell_user(usrnum);
                    }
               }
          }
          else {
               prf(ANSI_LTREDBLK);
               prf("You cannot WITHDRAW if you are not in a bank!\r");
               tell_user(usrnum);
          }
     }
     else {
          prf(ANSI_LTREDBLK);
          prf("You cannot WITHDRAW if you are not in a bank!\r");
          tell_user(usrnum);
     }
     return(rc);
}

/*
The BORROW command (CMD_BORROW): an empty stub in this version.  It
always returns 0, so the dispatcher treats BORROW as an unknown command.
*/
int EXPORT
cmd_borrow(                        /* BORROW: not implemented              */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_BORROW, unused)  */
{
     int rc;                       /* set but never returned               */

     if (plr == NULL) {
#ifdef GCWINNT
          return(0);
#endif
     }
#ifdef GCWINNT
     rc=0;
#else
     else {
          rc=0;
     }
#endif
     return(0);
}

/*
The REPAY command (CMD_REPAY): an empty stub in this version, like
cmd_borrow().  It always returns 0.
*/
int EXPORT
cmd_repay(                         /* REPAY: not implemented               */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_REPAY, unused)   */
{
     if (plr == NULL) {
#ifdef GCWINNT
          return(0);
#endif
     }
     else {
#ifdef GCWINNT
          return(0);
#endif
     }
#ifndef GCWINNT
     return(0);
#endif
}

/*
The BANKBOOK (or BALANCE) command: shows bank balances.  Called by
handle_commands() (LJNCMDS) for CMD_BANKBOOK.  In a bank, the plain
command shows the player's balance at that bank.  Anywhere else, the
plain command lists all of the player's bankbooks, and BANKBOOK {n}
shows the balance at bank (shop) number n.  Returns 1, or 0 when there
is no player record.
*/
int EXPORT
cmd_bankbook(                      /* BANKBOOK [{bank number}]             */
struct player *plr,                /*   the player giving the command      */
int cmd)                           /*   command code (CMD_BANKBOOK, unused) */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* the room the player stands in        */
     struct shop *shp;             /* its bank, NULL when not in one       */

     rc=1;
     if (plr == NULL) {
          return(0);
     }
     rm=get_room_data(plr->room,plr->map);
     shp=NULL;
     if (rm != NULL && rm->type == ROOM_SHOP) {
          shp=get_shop_data(rm->shopnum);
     }
     if (shp != NULL && shp->type == SHOP_BANK) {
          /* in a bank: the balance here */
          if (margc != 1) {
               prf(ANSI_LTREDBLK);
               prf("Syntax: BANKBOOK\r");
               tell_user(usrnum);
          }
          else {
               display_bank_balance(shp->number,usrnum);
          }
     }
     else {
          /* elsewhere: all bankbooks, or the one at bank n */
          if (margc != 2) {
               display_users_bankbooks(usrnum);
          }
          else {
               display_bank_balance((int)atol(margv[1]),usrnum);
          }
     }
     return(rc);
}

/*
Moving: the direction commands N, S, E, W, NE, NW, SE, SW, U and D.
Called by handle_commands() (LJNCMDS) with the direction as the command
code (CMD_NORTH .. CMD_DOWN, which equal the DIR_ numbers).  The move is
not made here: when the exit can be used, the direction is stored in
plr->movedir and the player gets a delay (add_delay()); the background
cycle carries out the move once the delay has run out.

Moving ends hiding, resting and meditating, and takes the player out of
any party he follows.  It is refused when the player is held, or carries
more than his capacity.  The delay is one tick (two while dragging
someone), one more when he is more than 66% encumbered (two more while
dragging), doubled when slowed, halved when quickened, never below one,
and one more after more than two moves in a row (plr->moves).  A player
who runs into a wall is announced to the room, and stops sneaking.

Returns 2 when the move was queued, 1 otherwise, 0 when there is no
player record.
*/
int EXPORT
cmd_move(                          /* N, S, E, W, NE, NW, SE, SW, U, D     */
struct player *plr,                /*   the player moving                  */
int cmd)                           /*   direction (DIR_...)                */
{
     int rc;                       /* value returned to the dispatcher     */
     int delay;                    /* ticks before the move happens        */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
          return(0);
     }
#ifndef GCWINNT

#endif
     /* moving ends hiding, resting and meditating */
     plr->hidden=0;
     plr->status&=~ST_RESTING;
     plr->status2&=~ST2_MEDITATING;
#ifndef GCWINNT

#endif
     if (plr->status2&ST2_HELD) {
          /* held in place (Hold person) */
          prf("You can't seem to move anywhere!\r");
          tell_user(usrnum);
     }
     else if (exit_is_available(plr,cmd)) {
          /* walking away leaves the party being followed */
          if (plr->leader != -1) {
               remove_from_group(usrnum);
               plr->leader=-1;
          }
          if (plr->status&ST_SNEAKING) {
               prf(ANSI_CLRLINE ANSI_GREY);
               prf("Sneaking...\r");
               tell_user(usrnum);
          }
#ifndef GCWINNT

#endif
          /* nobody moves while carrying more than his capacity */
          get_encumbrance_percent(-1,plr);
          if (plr->encumpct > 100) {
               prf(ANSI_CLRLINE ANSI_WHITE);
               prf("You are too heavy to move anywhere!\r");
               tell_user(usrnum);
               return(rc);
          }
#ifndef GCWINNT

#endif
          /* work out the delay before the move */
          plr->moves++;
          delay=(plr->status&ST_DRAGGING) ? 2 : 1;
          if (plr->encumpct > 66) {
               delay+=(plr->status&ST_DRAGGING) ? 2 : 1;
          }
          if (plr->status2&ST2_SLOWED) {
               delay=delay*2;
          }
          if (plr->status2&ST2_QUICKENED) {
#ifdef GCWINNT
               delay/=2;
#else
               delay=delay/2;
#endif
          }
          if (delay < 1) {
               delay=1;
          }
          if (plr->moves > 2) {
               delay++;
          }
          if (uflags[usrnum].debug) {
               prf("Delay: %d\r",delay);
               tell_user(usrnum);
          }
          add_delay(usrnum,delay);
          plr->movedir=cmd;
          rc=2;
     }
     else {
          /* no exit that way: the player walks into the wall */
          prf(ANSI_CLRLINE);
          prf("There is no exit in that direction!\r");
          tell_user(usrnum);
          prf(ANSI_CLRLINE);
          prf("%s ran into the wall to the %s.\r",plr->firstname,
              dirnames[cmd]);
          tell_room(plr->map,plr->room,usrnum,-1,TRN_MEDIUM,TRB_SIGHT,
                    TELL_PROMPT,TELL_NOCOLOR);
          if (plr->status&ST_SNEAKING) {
               prf(ANSI_CLRLINE);
               prf("You are no longer sneaking.\r");
               tell_user(usrnum);
               plr->status&=~ST_SNEAKING;
          }
     }
     return(rc);
}

/*
The DISARM command, in the form DISARM TRAP {direction}: the player tries
to take the trap off one of the exits of the room.  Called by
handle_commands() (LJNCMDS) for CMD_DISARM when the player typed exactly
three words and the second one is TRAP (any other DISARM is a different
command there).

The direction word is turned into a direction number by parse_command()
(command codes 0 to 9 are the ten directions, DIR_...).  Only two exit
types can be disarmed, Trap (EXIT_TRAP) and Spell Trap (EXIT_SPELLTRAP).
The trap has to be armed.  exitpar2s of the exit says how it stands:
0 and 3 are armed (3 is the one that carries the player in when it
goes off), 1 and 4 are disarmed.

The player's chance is the "disarm" figure of the character (the base for
traps plus the Disarm Traps ability) against a roll from 0 to 100: the
player succeeds when the figure is above the roll.

  * Success: the player is told, the exit is marked disarmed (0 becomes 1,
    3 becomes 4), the room record is flagged as changed so it is saved,
    and add_exit_to_list() queues the exit so that the background cycle
    (background_update_exits(), LJNEXITS) arms it again a little later.
    A Spell Trap also shows its message (WCCMSG record exitpar3s) to the
    player and to the two rooms the exit joins.
  * Failure on a Spell Trap: the player is told, the trap's message
    (exitpar4s) is shown, and then the trap goes off: when the exit is
    of state 3 the player is thrown through it (move_user(), how = 7, the
    same as walking into it on purpose), otherwise the spell in exitpar1s
    is cast on the player.  A player who is knocked down by the spell is
    reported with knock_out_user().
  * Failure on a Trap: a miss of less than 10 only gets the plain "You
    failed" message.  A worse miss sets the trap off, just like a Spell
    Trap, except that the harm is plain damage of exitpar1s/2 to
    exitpar1s+1 hit points.
  * Anything else (no armed trap there, another exit type) gets the plain
    "You failed" message too, apart from a Spell Trap in a state other
    than 0 and 3, which answers nothing at all (an original quirk).

Messages of a trap record: msgs[0] goes to the player, msgs[1] to the room
the player is in and msgs[2] to the room behind the exit; the first two
contain a %s for the player's first name, in green.

Always returns 1: the command counts as handled whatever happened.

Original style kept: three places end with "goto done" straight to the
return at the bottom (after move_user() of a Spell Trap and after either
knock_out_user()).  They do nothing a plain fall-out would not do, but
the compiler only produces the original's code, in which these places
share their tails with the same calls in the Trap branch, when they are
written *(inferred from the generated code)*.
*/
int EXPORT
cmd_disarm(                        /* DISARM TRAP {direction}              */
struct player *plr)                /*   player typing the command          */
{
     int rc;                       /* value returned to the dispatcher     */
     int found;                    /* the direction word was understood    */
     int dir;                      /* direction asked for (DIR_...)        */
     struct room *rm;              /* room the player is in                */
#ifdef GCWINNT
     struct mudmsg *msg;                   /* player had hit points before harm    */
#else
     struct mudmsg *msg;           /* message of the trap going off/safe   */
     char wasup;                   /* player had hit points before harm    */
#endif
     int roll;                     /* the dice roll, 0 to 100              */
#ifndef GCWINNT

#endif
     rc=1;
     if (plr == NULL) {
#ifdef GCWINNT
          return(rc);
#else
          return(1);
#endif
     }
#ifndef GCWINNT

#endif
     /* which exit?  the direction is the third word: DISARM TRAP {dir}   */
     found=parse_command(&dir,margv[2]);
     if (found != 0 && dir < 10) {
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL) {
               switch (rm->exittypes[dir]) {
               case EXIT_SPELLTRAP:
                    switch (rm->exitpar2s[dir]) {
                    case 0:
                    case 3:
                         /* an armed spell trap: roll against the skill */
                         roll=genrdn(0,100);
                         if (plr->disarm > roll) {
                              /* it worked: tell the player */
                              prf("You successfully disarmed the trap "
                                  "to the %s.\r",dirnames[dir]);
                              tell_user(usrnum);
#ifndef GCWINNT

#endif
                              /* mark the exit disarmed (0 to 1, 3 to 4) */
                              rm->changed=1;
                              if (rm->exitpar2s[dir] == 0) {
                                   rm->exitpar2s[dir]=1;
                              }
                              else {
                                   rm->exitpar2s[dir]=4;
                              }
#ifndef GCWINNT

#endif
                              /* the trap's disarm message, if it has one */
                              msg=get_message_data(rm->exitpar3s[dir]);
                              if (msg != NULL) {
                                   /* to the room the player is in */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[1],
                                       spr("%s%s",ANSI_GREEN,plr->firstname));
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                                   /* to the room behind the exit */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[2],
                                       spr("%s%s",ANSI_GREEN,plr->firstname));
                                   prf("\r");
                                   tell_room(plr->map,rm->exits[dir],usrnum,
                                             -1,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                                   /* to the player */
                                   prf(ANSI_CLRLINE ANSI_GREEN);
                                   prf("%s\r",msg->msgs[0]);
                                   tell_user(usrnum);
                              }
#ifndef GCWINNT

#endif
                              /* queue the exit so the trap is armed
                                 again later */
                              add_exit_to_list(rm->roomnum,rm->mapnum,dir,1);
                         }
                         else {
                              /* it failed: tell the player */
                              prf(ANSI_CLRLINE ANSI_LTRED);
                              prf("You failed to disarm any trap "
                                  "to the %s.\r",dirnames[dir]);
                              tell_user(usrnum);
#ifndef GCWINNT

#endif
                              /* the trap's "goes off" message, if any */
                              msg=get_message_data(rm->exitpar4s[dir]);
                              if (msg != NULL) {
                                   /* to the room the player is in */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[1],
                                       spr("%s%s",ANSI_GREEN,plr->firstname));
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                                   /* to the room behind the exit */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[2],
                                       spr("%s%s",ANSI_GREEN,plr->firstname));
                                   prf("\r");
                                   tell_room(plr->map,rm->exits[dir],usrnum,
                                             -1,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                                   /* to the player */
                                   prf(ANSI_CLRLINE ANSI_GREEN);
                                   prf("%s\r",msg->msgs[0]);
                                   tell_user(usrnum);
                              }
#ifndef GCWINNT

#endif
                              /* the trap goes off */
                              if (rm->exitpar2s[dir] == 3) {
                                   /* state 3: carried through the exit */
                                   move_user(usrnum,dir,7);
#ifdef GCWINNT
                                      /* straight to the exit  */
#else
                                   goto done;   /* straight to the exit  */
#endif
                              }
                              else {
                                   /* cast the trap's spell on the player */
#ifdef GCWINNT
                                   char wasup;

#endif
                                   wasup=(plr->hp > 0) ? 1 : 0;
                                   room_cast_on_user(usrnum,
                                                     (int)rm->exitpar1s[dir]);
#ifndef GCWINNT

#endif
                                   /* knocked down by it: report that */
                                   if (wasup && plr->hp <= 0) {
                                        knock_out_user(-1,plr);
#ifdef GCWINNT
                                           /* straight to the exit */
#else
                                        goto done;   /* straight to the exit */
#endif
                                   }
                              }
                         }
                         break;
                    }
                    break;
               case EXIT_TRAP:
                    switch (rm->exitpar2s[dir]) {
                    case 0:
                    case 3:
                         /* an armed trap: roll against the skill */
                         roll=genrdn(0,100);
                         if (plr->disarm > roll) {
                              /* it worked */
                              prf("You successfully disarmed the trap "
                                  "to the %s.\r",dirnames[dir]);
#ifndef GCWINNT

#endif
                              /* mark the exit disarmed (0 to 1, 3 to 4),
                                 queue it to be armed again later */
                              rm->changed=1;
                              if (rm->exitpar2s[dir] == 0) {
                                   rm->exitpar2s[dir]=1;
                              }
                              else {
                                   rm->exitpar2s[dir]=4;
                              }
                              add_exit_to_list(rm->roomnum,rm->mapnum,dir,1);
                         }
                         else {
                              /* a near miss (under 10) is harmless */
#ifdef GCWINNT
                              if (roll-10 < plr->disarm) {
                                   prf(ANSI_CLRLINE ANSI_LTRED);
                                   prf("You failed to disarm any trap to the %s.\r",
                                       dirnames[dir]);
                                   tell_user(usrnum);
                                   break;
#else
                              if (plr->disarm > roll-10) {
                                   goto failed;
#endif
                              }
#ifndef GCWINNT

#endif
                              /* a bad miss: the trap's "goes off" message */
                              msg=get_message_data(rm->exitpar4s[dir]);
                              if (msg != NULL) {
                                   /* to the room the player is in */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[1],
                                       spr("%s%s",ANSI_GREEN,plr->firstname));
                                   prf("\r");
                                   tell_room(plr->map,plr->room,usrnum,-1,
                                             TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                             TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                                   /* to the room behind the exit */
                                   prf(ANSI_CLRLINE ANSI_YELLOW);
                                   prf(msg->msgs[2],
                                       spr("%s%s",ANSI_GREEN,plr->firstname));
                                   prf("\r");
                                   tell_room(plr->map,rm->exits[dir],usrnum,
                                             -1,TRN_ALWAYS,TRB_ALL,
                                             TELL_PROMPT,TELL_NOCOLOR);
#ifndef GCWINNT

#endif
                                   /* to the player */
                                   prf(ANSI_CLRLINE ANSI_GREEN);
                                   prf("%s\r",msg->msgs[0]);
                                   tell_user(usrnum);
                              }
#ifndef GCWINNT

#endif
                              /* the trap goes off */
                              if (rm->exitpar2s[dir] == 3) {
                                   /* state 3: carried through the exit */
                                   move_user(usrnum,dir,7);
                              }
                              else {
                                   /* plain damage: exitpar1s/2 to
                                      exitpar1s+1 hit points */
#ifdef GCWINNT
                                   char wasup;

#endif
                                   wasup=(plr->hp > 0) ? 1 : 0;
                                   plr->hp-=genrdn(rm->exitpar1s[dir]/2,
                                                   rm->exitpar1s[dir]+1);
#ifndef GCWINNT

#endif
                                   /* knocked down by it: report that */
                                   if (wasup && plr->hp <= 0) {
                                        knock_out_user(-1,plr);
#ifdef GCWINNT
                                           /* straight to the exit */
#else
                                        goto done;   /* straight to the exit */
#endif
                                   }
                              }
                         }
                         break;
                    default:
#ifdef GCWINNT
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You failed to disarm any trap to the %s.\r",
                             dirnames[dir]);
                         tell_user(usrnum);
                         break;
#else
                         /* disarmed already, or sprung only on purpose */
                         goto failed;
#endif
                    }
                    break;
               default:
#ifndef GCWINNT
                    /* no disarmable trap on that exit */
failed:
#endif
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("You failed to disarm any trap to the %s.\r",
                        dirnames[dir]);
                    tell_user(usrnum);
                    break;
               }
          }
     }
#ifdef GCWINNT
return(rc);
#else
done:
     return(rc);
#endif
}

/*
The SUICIDE and REROLL commands (CMD_SUICIDE, CMD_REROLL), both handled
here.  Called by handle_commands() (LJNCMDS).

     SUICIDE         the character loses one life (or is deleted, if
                     that was the last life)
     SUICIDE NOW     the character is deleted at once
     REROLL          the character is deleted so a new one can be made

Which of the two happens is decided later in commit_suicide() (LJNMISC5)
by the flag ST_SUICIDE, which this routine sets for SUICIDE NOW and for
every REROLL.

Refused with a message while tournament play is on, and in a Colliseum
room while the sysop's arena switch (arenasafe) is on.  Extra words
("SUICIDE NOW PLEASE", or REROLL with anything after it) make it return 0,
which makes the dispatcher treat the input as no command of ours.

Then the dragging, sneaking and old suicide flags are cleared and the
character stops hiding.  A character with a suicide password (SET
SUICIDE) is asked for it with the characters echoed as stars; the answer
is handled in the state machine (substate SUBST_SUICIDE, LJNGAME).  One
without a password goes straight to commit_suicide(): if the character is
gone the player is sent back to the main menu; if the character only lost
a life the game goes on and the prompt is shown as usual.

Returns 0 for a malformed command, 1 when the command was answered or
the character lives on, and 2 when the player has been moved on (to the
password question or the main menu), so that the caller shows no prompt.
*/
int EXPORT
cmd_suicide(                       /* SUICIDE [NOW] / REROLL               */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   CMD_SUICIDE or CMD_REROLL          */
{
     int rc;                       /* value returned to the dispatcher     */
     struct room *rm;              /* room the player is in                */

     /* no characters die during a tournament */
     if (tournament == TOURN_ON) {
          prf("You may not suicide or reroll during a tournament.\r");
          tell_user(usrnum);
          return(1);
     }

     /* at most "SUICIDE x"; REROLL takes no words at all */
     if (margc > 2 || (cmd == CMD_REROLL && margc != 1)) {
          rc=0;
     }
     else {
          rm=get_room_data(plr->room,plr->map);

          /* the arena switch protects the Colliseum rooms */
          if (rm != NULL && rm->type == ROOM_COLLISEUM && arenasafe != 0) {
               rc=1;
               prf("You may not suicide or reroll in this room!\r");
               tell_user(usrnum);
          }
          else {
               /* stop dragging, sneaking and hiding, forget an old SUICIDE */
               plr->status&=~ST_DRAGGING;
               plr->status&=~ST_SNEAKING;
               plr->status&=~ST_SUICIDE;
               plr->hidden=0;

               /* SUICIDE NOW and REROLL delete the character outright */
               if ((margc == 2 && ljnsame(margv[1],"now"))
                || cmd == CMD_REROLL) {
                    plr->status|=ST_SUICIDE;
               }

               if (plr->suicpw[0] != '\0') {
                    /* ask for the suicide password, shown as stars */
                    prf(ANSI_CLRLINE);
                    prf("Enter your suicide password:");
                    tell_user(usrnum);
                    echsec('*',8);
                    usrptr->substt=SUBST_SUICIDE;
               }
               else {
                    /* no password: do it now */
                    if (commit_suicide(usrnum)) {
                         /* the character is gone: back to the main menu */
                         usrptr->substt=SUBST_MAIN_MENU;
                    }
                    else {
                         /* only a life lost: the game goes on */
                         return(1);
                    }
               }
               rc=2;
          }
     }
     return(rc);
}

/*
The GOSSIP command (CMD_GOSSIP): the game-wide chat channel.

     GOSSIP           turns the channel on or off for this player
     GOSSIP {text}    says the text to every player who has it turned on

Every player has a switch for it (PF_NOGOSSIP in the player flags).  A
player the sysop has barred with the GOSSKEY key (uflags[].hasgoss) cannot
use the channel at all and is told to contact the sysop; a player who has
turned it off cannot speak on it either and is told how to turn it on
again.  The text is run through the profanity checker when the sysop has
switched that on (profchek); if it finds too much, nothing is sent and the
player gets the prompt back (returns 0 then).  Otherwise the line "{name}
gossips: {text}" goes to every player in the game (tell_game(), except
those with PF_NOGOSSIP, and not limited by room).

Returns 1 when the command was handled, 0 when the text was refused for
profanity.
*/
int EXPORT
cmd_gossip(                        /* GOSSIP on/off, or GOSSIP {text}      */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   CMD_GOSSIP                         */
{
     int rc;                       /* value returned to the dispatcher     */

     rc=1;
     if (margc == 1) {
          /* a bare GOSSIP flips the switch */
          if (plr->flags&PF_NOGOSSIP) {
               plr->flags&=~PF_NOGOSSIP;
               prf("You will now receive gossip messages.\r");
          }
          else {
               plr->flags|=PF_NOGOSSIP;
               prf("You will no longer receive gossip messages.\r");
          }
          tell_user(usrnum);
     }
     else if (uflags[usrnum].hasgoss != 0) {
          /* the sysop took gossip away from this player (GOSSKEY) */
          prf("You may not use gossip - please contact your sysop.\r");
          tell_user(usrnum);
     }
     else if (plr->flags&PF_NOGOSSIP) {
          /* cannot talk on a channel one has switched off */
          prf("You may not use gossip while your gossip is turned off.\r");
          prf("Type 'gossip' to turn gossip on again.\r");
          tell_user(usrnum);
     }
     else {
          prf(ANSI_CLRLINE);

          /* put the typed line back together: margv[1] is the text */
          rstrin();

          /* the sysop's profanity filter */
          if (profchek != 0 && profan(margv[1]) != 0) {
               prf(ANSI_CLRLINE);
               prf("You are using too much profanity - "
                   "your message is not sent.\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
               return(0);
          }

          /* "{name} gossips: " first, then the text and the prompt */
          prf("%s gossips: ",plr->firstname);
          tell_game(-1,PF_NOGOSSIP,TELL_NOPROMPT,TELL_NOCOLOR);
          prf("%s\r",margv[1]);
          tell_game(-1,PF_NOGOSSIP,TELL_PROMPT,COL_BROADCAST);
     }
     return(rc);
}

/*
The AUCTION command (CMD_AUCTION): the game-wide channel for selling
things, a twin of cmd_gossip() with its own switch (PF_NOAUCTION), its
own sysop key (AUCTKEY, uflags[].hasauct) and the line "{name} auctions:
{text}".  Unlike GOSSIP, a refusal for profanity does not clear the line
first.

     AUCTION          turns the channel on or off for this player
     AUCTION {text}   says the text to every player who has it turned on

Returns 1 when the command was handled, 0 when the text was refused for
profanity.
*/
int EXPORT
cmd_auction(                       /* AUCTION on/off, or AUCTION {text}    */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   CMD_AUCTION                        */
{
     int rc;                       /* value returned to the dispatcher     */

     rc=1;
     if (margc == 1) {
          /* a bare AUCTION flips the switch */
          if (plr->flags&PF_NOAUCTION) {
               plr->flags&=~PF_NOAUCTION;
               prf("You will now receive auction messages.\r");
          }
          else {
               plr->flags|=PF_NOAUCTION;
               prf("You will no longer receive auction messages.\r");
          }
          tell_user(usrnum);
     }
     else if (uflags[usrnum].hasauct != 0) {
          /* the sysop took auctions away from this player (AUCTKEY) */
          prf("You may not use auction - please contact your sysop.\r");
          tell_user(usrnum);
     }
     else if (plr->flags&PF_NOAUCTION) {
          /* cannot talk on a channel one has switched off */
          prf("You may not use auction while your auction is turned off.\r");
          prf("Type 'auction' to turn auction on again.\r");
          tell_user(usrnum);
     }
     else {
          prf(ANSI_CLRLINE);

          /* put the typed line back together: margv[1] is the text */
          rstrin();

          /* the sysop's profanity filter */
          if (profchek != 0 && profan(margv[1]) != 0) {
               prf("You are using too much profanity - "
                   "your message is not sent.\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
               return(0);
          }

          /* "{name} auctions: " first, then the text and the prompt */
          prf("%s auctions: ",plr->firstname);
          tell_game(-1,PF_NOAUCTION,TELL_NOPROMPT,TELL_NOCOLOR);
          prf("%s\r",margv[1]);
          tell_game(-1,PF_NOAUCTION,TELL_PROMPT,COL_BROADCAST);
     }
     return(rc);
}

/*
The APPRAISE command (CMD_APPRAISE): in a shop, APPRAISE {item} asks what
the shop would pay for an item the player carries.  Called by
handle_commands() (LJNCMDS).  The work is done by sell_item() (LJNSHOPS),
which is called with its last argument 1, "only appraise, do not sell"
*(inferred)*.

Returns 0 when there is no word after the command, when the player is
not in a room with a shop, or when the room cannot be found (the input is
then no command of ours); otherwise 1.
*/
int EXPORT
cmd_appraise(                      /* APPRAISE {item}                      */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   CMD_APPRAISE                       */
{
     struct room *rm;              /* room the player is in                */

     /* needs a player, an item word, and a room with a shop in it */
     if (plr == NULL || margc < 2) {
#ifdef GCWINNT
          return(0);
#else
          goto nope;
#endif
     }
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL || rm->shopnum == 0) {
#ifndef GCWINNT
nope:
#endif
          return(0);
     }

     /* the item name is everything typed after the command word */
     rstrin();
     sell_item(rm->shopnum,margv[1],1);
     return(1);
}

/*
The GLOBAL command (CMD_GLOBAL, typed GLO or GLOBAL): GLOBAL {command} runs
one of the board's global commands (page, who is on, and the like, the
handlers other modules register with globalcmd()) from inside the game.
Called by handle_commands() (LJNCMDS).  MajorMUD switches the kernel's
global command handlers off for its players (NOGLOB, see
ljngame_sttrou() in LJNGAME), which is why a command to the board needs
this detour.

The line is put back together (rstrin()), the second word is copied over
the first one and the line is split again (parsin()), so that the handlers
see the command as if it had been typed alone.  Players in the split
screen mode (PF_SPLITSCREEN) are taken out of it first and put back
afterwards.  The handlers are skipped altogether when the sysop has barred
the word (invalid_global(), options INVGLO1 to INVGLO10).  Otherwise
NOGLOB is cleared and every handler in globs[] is called in turn.  Their
answers are those of the Developer's Guide (page 97):
     0   not this handler's command: try the next one;
     -2  handled, the output is waiting: send it (tell_user());
     -1  handled, nothing more to do;
     any other (1)  handled, and the player should be given the prompt
         again, which injacr() asks the kernel for.
(sic) Unlike ljngame_sttrou(), which stops at the first handler that
takes the line, this goes on asking the rest of them.

Returns 1 when at least one handler took the line, otherwise 0 (also for a
missing word or a barred one).  The command code is not used.
*/
int EXPORT
cmd_global(                        /* run the kernel's global commands     */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   command code, not used             */
{
     int i;                        /* number of the handler being tried    */
     int rc;                       /* 1 once a handler took the command    */

     rc=0;
     if (plr == NULL || margc < 2) {
          return(0);
     }

     /* make the second word the command word */
     rstrin();
     strcpy(margv[0],margv[1]);
     parsin();

     /* leave the split-screen mode while the handlers write (inferred) */
     if (plr->flags&PF_SPLITSCREEN) {
          end_screen_mode(usrnum);
          btuxmt(usrnum,"");
          prf("\r\n");
          tell_user(usrnum);
          ustate[usrnum].flags&=~USF_CHARMODE;
     }

     if (!invalid_global()) {
          /* let the handlers act: this channel may run global commands */
          usrptr->flags&=~NOGLOB;

          /* ask each of the registered handlers in turn */
          for (i=0 ; i < nglobs ; i++) {
               switch ((*globs[i])()) {
               case -2:
                    /* handled, and its output goes out now */
                    tell_user(usrnum);
#ifdef GCWINNT
                                        case -1:
                                                            rc=1;
                                                            break;
                                   case 0:
                                        break;
                                   default:
                                        injacr();
                                        rc=1;
                                        break;
                                   }
#else
                    break;
               case -1:
                    /* handled, nothing more to send */
                    break;
               case 0:
                    /* not this handler's command: next one */
                    continue;
               default:
                    /* handled (1): ask the kernel to show the prompt */
                    injacr();
               }
               rc=1;
               continue;
#endif
          }

          /* back into the split-screen mode, and the switch back on */
          if (plr->flags&PF_SPLITSCREEN) {
               start_screen_mode(usrnum);
               ustate[usrnum].flags|=USF_CHARMODE;
          }
          usrptr->flags|=NOGLOB;
     }
     return(rc);
}

/*
The PURGE command (CMD_PURGE): PURGE {spell} takes a spell out of the
player's spellbook.  Called by handle_commands() (LJNCMDS).  The name is
looked up with find_spell_in_spellbook() on the rest of the line; only a
single clear match is accepted (a count of 2 or more means the name fits
several spells, and nothing is purged).  The player is told which spell
goes and purge_spell_from_spellbook() (LJNSPELL) removes it.

Returns 0 when no spell name was typed, otherwise 1 (also when no spell
matched, in which case nothing at all is printed).
*/
int EXPORT
cmd_purge(                         /* PURGE {spell}                        */
struct player *plr,                /*   player typing the command          */
int cmd)                           /*   CMD_PURGE                          */
{
     int rc;                       /* value returned to the dispatcher     */
     struct spell *spl;            /* spell found in the spellbook         */
     int words;                    /* words of the name that matched       */
     int cnt;                      /* how many spells matched              */

     rc=1;
     cnt=0;
     if (margc < 2 || plr == NULL) {
          return(0);
     }

     /* the spell name is everything typed after the command word */
     rstrin();
     spl=find_spell_in_spellbook(usrnum,margv[1],&words,1,&cnt);

     /* exactly one match: purge it */
     if (spl != NULL && cnt < 2) {
          prf("Purging spell %s from your spellbook.\r",spl->name);
          tell_user(usrnum);
          purge_spell_from_spellbook(plr,spl->number);
     }
     return(rc);
}
