/***************************************************************************
 *                                                                         *
 *   LJNCMDS.C                                                             *
 *                                                                         *
 *   MajorMUD game command dispatcher.  Every line a player types in the   *
 *   realm is first offered to handle_commands(), which execute_input()    *
 *   (LJNPEND) calls once the line has been split into words (empty        *
 *   lines, "x" and the lines of a confused player are dealt with before   *
 *   that).  It asks parse_command() (LJNPARSE) which command the first    *
 *   word is (a CMD_ code, see majormud.h), refuses most commands while    *
 *   the character is mortally wounded or paralysed, and then calls the    *
 *   routine that carries the command out: the cmd_...() functions of the  *
 *   command files (LJNCMDA, LJNCMDB and others), the display routines,    *
 *   or a few small commands written out here (REST, MEDITATE, BREAK,      *
 *   PAGE, STATLINE, TALK, ...).  A line that is not a command is passed   *
 *   on by execute_input() to the room exits, spells, social actions and   *
 *   finally speech.                                                       *
 *                                                                         *
 *   end_listing() puts a player back into the game after a long listing   *
 *   and shows the game prompt again.                                      *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
This file has no variables of its own: its data segment (seg37, 0x41D
bytes) holds only the string literals of handle_commands(), starting at
seg37:0000 with the ANSI_LTREDBLK colour string.  (The compiler stores
every string literal of a file in its data segment, in the order the
strings first appear in the source, so moving a message text or adding a
new one in the middle of handle_commands() shifts all the later ones.)
*/

/*
Puts the current player back into the game: the kernel state becomes the
module's own state number (mudstt, which the kernel gave the module at
start-up) and the substate becomes SUBST_PLAYING, the substate in which
every line typed is a game command (see handle_commands()).  It then
shows the game prompt.  By its name it was meant to be called at the end
of a long listing that was paged out, to hand the channel back to the
game (inferred).  The listings that really do page (TOPTEN and the gang
member list, substate SUBST_LISTING) return the player to the game in the
module's input handler instead (3:76F6), so
this function looks like an older or spare way of doing the same
(inferred).  Nothing in WCCMMUD.DLL calls it (no call or pointer to
4:0000 was found); it is exported (ordinal 114), so another module may
use it (inferred).  Takes nothing and returns nothing; it changes the
current user's kernel state and substate and sends the prompt.
*/
void EXPORT
#ifdef GCWINNT
end_listing(SHORT ok)                  /* back to the game after a listing     */
#else
end_listing(void)                  /* back to the game after a listing     */
#endif
{
     usrptr->state=mudstt;         /* input goes to MajorMUD again          */
     usrptr->substt=SUBST_PLAYING; /* ... as game commands                  */
     prf_prompt(usrnum);           /* and show the game prompt              */
}

/*
Carries out one game command typed by the current player (usrnum).  The
input handler, execute_input() in LJNPEND, calls it at stage 6 of its
work, for every line typed in the realm that is not empty, is not "x"
and has not been lost to confusion.  The line has already been split
into words (margc/margv).  Social actions, spells and plain speech are
not handled here: when this function answers 0 ("not a command"),
execute_input() goes on with those.

The first word is looked up with parse_command(), which gives a CMD_
code (majormud.h lists every code and the words that select it).  Most
commands are handed to a cmd_...() routine elsewhere, together with the
player's record and the code (several commands share one routine and
tell themselves apart by the code).  Commands that only show something
(STATUS, HEALTH, INVENTORY, ...) call the display routine directly; a
few small commands (BREAK, REST, MEDITATE, PAGE, STATLINE, TALK, ...)
are written out here.  Many display commands take no arguments: typed
with more words than expected they are answered with 0 as well.  (margc
counts the words of the line including the command word itself, so
"margc == 1" below means the command was typed alone.)

A player who is mortally wounded (no hit points left) or paralysed may
only use the commands that look at things, talk, or change settings;
anything else is refused with a message.

Version 1.11p has seven commands whose routines do nothing at all and
return 0: KILLBLOW, TAME, MESMERIZE, IDENTITY, GUARD, BORROW and REPAY
(CONFIRMED: each routine is only "return 0", at 19:06F0, 19:1A08,
19:1A0F, 19:35A7, 19:3A7E, 23:8972 and 23:8989).  Thirteen more codes
that the parser recognises (SOUND, THROW, FIRE, DONATE, PLAY, SHOOT,
TAKE, TEXT, AUTOCOMBAT, DEFEND, HUNT, DISMISS, RESEARCH) have no routine:
the switch lists them in one group that answers 0.  Typing any of these
therefore counts as "not a command", and
the line goes on to execute_input()'s later stages (room exits, spells,
social actions, and finally speech).

Returns what execute_input() needs to know (it tests for 2, then for
nonzero, at 18:03A4-03E9):
     0 = not a game command (the word is unknown, the command has no
         handler here, or it was typed with the wrong number of words);
         the caller then goes on with its other handling;
     1 = the command was handled (parse_command()'s result, kept when
         the routine called returns nothing); the caller shows the
         prompt;
     2 = the player must wait: the command delay from the last action
         has not run out yet (the caller returns at once, without a
         prompt);
     otherwise the value returned by the cmd_...() routine.
Side effects: whatever the command does.  While it runs, the module's
message file (mudmb) is the current one, so the cmd_...() routines may
use prfmsg(); the caller's message file is restored on every way out.
*/
int EXPORT
handle_commands(void)              /* run one typed game command           */
{
     int rc;                       /* result for execute_input()           */
     int cmd;                      /* command code from parse_command()    */
     struct player *plr;           /* the player typing                    */
     int light;                    /* EXITS: light level, set by can_see() */
     char *lightdesc;              /* EXITS: its wording, set by can_see() */

     /* an empty line is not a command */
     if (margc == 0) {
          return(0);
     }
     setmbk(mudmb);                /* MajorMUD's messages while we work     */
     /*
     Which command is the first word?  parse_command() stores the CMD_
     code in cmd and returns 1 for a real command, or 0 when nothing
     matched (cmd is then CMD_NONE).  The 1 is also the "handled" result
     that this function returns unless a command routine says otherwise.
     */
     rc=parse_command(&cmd,margv[0]);
     if (rc != 0) {
          /* the player's record; no record means not in the game */
          plr=get_player(usrnum);
          if (plr == NULL) {
               rstmbk();
               return(0);          /* not in the game                       */
          }
          /*
          Still busy from the last action: the player has to wait.
          execute_input() queues lines typed during a delay itself
          (its stage 2), so this is a safeguard for a line that gets
          here while the delay is still running (inferred).
          */
          if (plr->delay > 0) {
               rstmbk();
               return(2);
          }
          /*
          Mortally wounded (hit points at 0 or below) or paralysed: only
          the harmless commands below go through.  Anything else gets the
          "mortally wounded" message, even when the reason is paralysis.
          */
          if (plr->hp <= 0 || (plr->status&ST_PARALYSED)) {
               switch (cmd) {
               /*
               Allowed: help, save (a refusal), looking and the status
               displays (LOOK, STATUS, HEALTH, INVENTORY, KEYS, SCAN,
               PROFILE, EXPERIENCE, IDENTITY, TOPTEN), talking
               (WHISPER, BROADCAST, GLOBAL, FEEDBACK), leaving the
               character (SUICIDE, REROLL), display settings (QUIET,
               BRIEF, VERBOSE, STATLINE) and SYSOP.  SOUND has no
               handler, so it is only a no-op.
               */
               case CMD_HELP:
               case CMD_SAVE:
               case CMD_LOOK:
               case CMD_SOUND:
               case CMD_STATUS:
               case CMD_HEALTH:
               case CMD_INVENTORY:
               case CMD_KEYS:
               case CMD_WHISPER:
               case CMD_BROADCAST:
               case CMD_SUICIDE:
               case CMD_REROLL:
               case CMD_IDENTITY:
               case CMD_TOPTEN:
               case CMD_QUIET:
               case CMD_VERBOSE:
               case CMD_SCAN:
               case CMD_BRIEF:
               case CMD_STATLINE:
               case CMD_PROFILE:
               case CMD_SYSOP:
               case CMD_EXPERIENCE:
               case CMD_FEEDBACK:
               case CMD_GLOBAL:
                    break;         /* allowed: carry on below               */
               /*
               JOIN is listed on its own, but only to share the refusal
               with every other command (purpose unknown).
               */
               case CMD_JOIN:
               default:
                    prf(ANSI_LTREDBLK);
                    prf("You may not do that while you are mortally "
                        "wounded!\r");
                    tell_user(usrnum);
                    /*
                    The code is set to "no command" although nothing
                    reads it any more: the function ends here with rc
                    still 1 (handled).  The compiler merges this return
                    with the one at the end (4:013B jumps to 4:1093).
                    */
                    cmd=CMD_NONE;
                    rstmbk();
                    return(rc);
               }
          }
          prf(ANSI_NORMAL);        /* plain colours for what follows        */
          /* run the command: one case (or group of cases) per CMD_ code */
          switch (cmd) {
          /*
          A code with no case below: not a game command.  The original
          has its default first; the compiler then leaves a jump to the
          "rc=0" code near the end at the head of the switch (4:015D).
          */
          default:
               rc=0;
               break;
          /* QUIT (or Q): start leaving the game, after a short delay */
          case CMD_QUIT:
               rc=cmd_quit(plr);
               break;
          /*
          The attack commands.  Each has its own routine that hands over
          to the shared attack code, cmd_any_attack() (in LJNCMDA.C);
          cmd says which attack was typed.
          BASH also answers to FORCE and ALLOUT.  KILLBLOW is one of the
          do-nothing commands (see above).
          */
          case CMD_PUNCH:
               rc=cmd_punch(plr,cmd);
               break;
          case CMD_KICK:
               rc=cmd_kick(plr,cmd);
               break;
          case CMD_JUMPKICK:
               rc=cmd_jumpkick(plr,cmd);
               break;
          case CMD_BASH:
               rc=cmd_bash(plr,cmd);
               break;
          case CMD_SMASH:
               rc=cmd_smash(plr,cmd);
               break;
          case CMD_KILLBLOW:
               rc=cmd_killblow(plr,cmd);
               break;
          case CMD_BACKSTAB:
               rc=cmd_backstab(plr,cmd);
               break;
          case CMD_ATTACK:
               rc=cmd_attack(plr,cmd);
               break;
          /*
          Walking in one of the ten directions (N, S, E, W, NE, NW, SE,
          SW, UP, DOWN).  Moving stops resting and meditating at once;
          cmd_move() does the rest (exit checks, sneaking, the move).
          */
          case CMD_NORTH:
          case CMD_SOUTH:
          case CMD_EAST:
          case CMD_WEST:
          case CMD_NE:
          case CMD_NW:
          case CMD_SE:
          case CMD_SW:
          case CMD_UP:
          case CMD_DOWN:
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               rc=cmd_move(plr,cmd);
               break;
          /* HELP alone shows the index, HELP <topic> that topic */
          case CMD_HELP:
               if (margc == 1) {
                    help_text(NULL);
               }
               else {
                    /* undo the word split, so that margv[1] holds the */
                    /* whole rest of the line: the topic may be several */
                    /* words */
                    rstrin();
                    help_text(margv[1]);
               }
               break;
          /* there is no SAVE: characters are saved automatically */
          case CMD_SAVE:
               if (margc == 1) {
                    prf("You may not save your character.  You must exit "
                        "normally so that \r");
                    prf("your character may be saved properly.  Note that "
                        "the game will \r");
                    prf("automatically save your character on a routine "
                        "basis while playing.\r");
                    tell_user(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /* LOOK: describe the room, or look in a direction or at a thing */
          case CMD_LOOK:
               rc=cmd_look(plr,cmd);
#ifdef GCWINNT
               break;
          case CMD_SOUND:
               rc=0;
#endif
               break;
          /* MAP: show the area map, if the room has one */
          case CMD_MAP:
               rc=cmd_map(plr,cmd);
               break;
          /*
          The display commands below take no arguments; typed with more
          words they are not taken as commands (rc 0).  STATUS shows the
          character sheet, HEALTH the hit points and wounds, INVENTORY
          what the character carries.
          */
          case CMD_STATUS:
               if (margc == 1) {
                    show_status(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          case CMD_HEALTH:
               if (margc == 1) {
                    show_health(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          case CMD_INVENTORY:
               if (margc == 1) {
                    display_inventory_items(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /*
          POWERS and SPELLS: the same list, worded by the code.  A Kai
          character lists POWERS, any other class lists SPELLS;
          display_users_spells() refuses the wrong word with a message.
          The two cases are written alike but test margc the other way
          round from their neighbours: only that form keeps the two
          calls apart in the compiled code, as in the original (4:0304,
          4:0329).
          */
          case CMD_POWERS:
               if (margc != 1) {
                    rc=0;
               }
               else {
                    display_users_spells(usrnum,cmd);
               }
               break;
          case CMD_SPELLS:
               if (margc != 1) {
                    rc=0;
               }
               else {
                    display_users_spells(usrnum,cmd);
               }
               break;
          /* LIGHT: light a torch or lamp, or show the room's light level */
          case CMD_LIGHT:
               rc=cmd_light(plr,cmd);
               break;
          /* USE and READ: use an item (potion, scroll, ...) */
          case CMD_USE:
          case CMD_READ:
               rc=cmd_use(plr,cmd);
               break;
          /* KEYS: list the keys the character carries */
          case CMD_KEYS:
               if (margc == 1) {
                    display_users_keys(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /* eating, drinking, picking things up and dropping them */
          case CMD_EAT:
               rc=cmd_eat(plr,cmd);
               break;
          case CMD_DRINK:
               rc=cmd_drink(plr,cmd);
               break;
          case CMD_GET:
               rc=cmd_get(plr,cmd);
               break;
          /*
          STASH <item or coins> hides something in the room.  It needs
          a name, then goes to cmd_hide() like HIDE (which hides the
          player when typed alone); cmd_hide() tells them apart by the
          code.
          */
          case CMD_STASH:
               if (margc == 1) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: STASH {Item Name}\r");
                    tell_user(usrnum);
                    break;
               }
               /* fall through */
          case CMD_HIDE:
               rc=cmd_hide(plr,cmd);
               break;
          case CMD_DROP:
               rc=cmd_drop(plr,cmd);
               break;
          /* TRACK <monster>: a tracking-skill attempt */
          case CMD_TRACK:
               rc=cmd_track(plr,cmd);
               break;
          /* TAME and MESMERIZE: recognised, but they do nothing (above) */
          case CMD_TAME:
               rc=cmd_tame(plr,cmd);
               break;
          case CMD_MESMERIZE:
               rc=cmd_mesmerize(plr,cmd);
               break;
          /*
          CAST <spell> [target] is for spell casters and INVOKE <power>
          [target] for Kai characters; cmd_cast() tells them apart by
          the code and refuses the wrong one.  The last argument, 1, is
          the position in margv of the first word of the spell name.
          */
          case CMD_CAST:
          case CMD_INVOKE:
               rc=cmd_cast(plr,cmd,1);
               break;
          /* GIVE items or coins to someone, ROB (steal from) someone */
          case CMD_GIVE:
               rc=cmd_give(plr,cmd);
               break;
          case CMD_ROB:
               rc=cmd_rob(plr,cmd);
               break;
          /*
          Shops.  LIST, BUY and SELL are for customers.  STOCK, UNSTOCK
          and MARKUP work only in a shop belonging to the player's gang
          (their messages say so): STOCK {item} {price} {currency} puts
          goods on the shelves, UNSTOCK {item} takes them off again, and
          MARKUP {percentage} sets the percentage added to the prices.
          */
          case CMD_LIST:
               rc=cmd_list(plr,cmd);
               break;
          case CMD_STOCK:
               rc=cmd_stock(plr,cmd);
               break;
          case CMD_UNSTOCK:
               rc=cmd_unstock(plr,cmd);
               break;
          case CMD_MARKUP:
               rc=cmd_markup(plr,cmd);
               break;
          case CMD_BUY:
               rc=cmd_buy(plr,cmd);
               break;
          case CMD_SELL:
               rc=cmd_sell(plr,cmd);
               break;
          /*
          Parties, gangs and talking.  LEAVE and JOIN work on both a
          party (a numbered group channel) and a gang.  BROADCAST (also
          ' and -) sends a line to the other players on the player's
          broadcast channel (inferred from its messages and from the
          "Broadcast Channel" line of PROFILE).
          */
          case CMD_LEAVE:
               rc=cmd_leave(plr,cmd);
               break;
          case CMD_JOIN:
               rc=cmd_join(plr,cmd);
               break;
          case CMD_BROADCAST:
               rc=cmd_broadcast(plr,cmd);
               break;
          /*
          SUICIDE deletes the character, REROLL starts it again; one
          routine does both (inferred from the command names; the
          routine asks for the suicide password first).
          */
          case CMD_SUICIDE:
          case CMD_REROLL:
               rc=cmd_suicide(plr,cmd);
               break;
          /*
          ARM, WIELD, WEAR and READY need an item name and then all go to
          cmd_equip() (as EQUIP does), which tells them apart by the code.
          Each case checks the argument count and shows its own syntax
          line, then falls into the next one.  EQUIP alone lists the
          inventory.
          */
          case CMD_ARM:
               if (margc == 1) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: ARM {weapon name}\r");
                    tell_user(usrnum);
                    break;
               }
               /* fall through */
          case CMD_WIELD:
               if (margc == 1) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: WIELD {weapon name}\r");
                    tell_user(usrnum);
                    break;
               }
               /* fall through */
          case CMD_WEAR:
               if (margc == 1) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: WEAR {item name}\r");
                    tell_user(usrnum);
                    break;
               }
               /* fall through */
          case CMD_READY:
               if (margc == 1) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: READY {weapon name}\r");
                    tell_user(usrnum);
                    break;
               }
               /* fall through */
          case CMD_EQUIP:
               rc=cmd_equip(plr,cmd);
               break;
          /*
          REMOVE <item>: taking something off ends sneaking, hiding,
          resting and meditating.
          */
          case CMD_REMOVE:
               if (margc == 1) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: REMOVE {item name}\r");
                    tell_user(usrnum);
                    break;
               }
               rstrin();           /* the item name may be several words    */
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               /* last argument 0 = not forced: a cursed item stays on */
               remove_armour(usrnum,margv[1],0);
               break;
          /*
          DISARM TRAP <direction> disarms a trap; DISARM typed any other
          way puts the player's weapon away, like UNREADY.
          */
          case CMD_DISARM:
               if (margc == 3 && sameas(margv[1],"trap")) {
                    rc=cmd_disarm(plr);
                    break;
               }
               /* fall through */
          case CMD_UNREADY:
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               plr->status&=~ST_SNEAKING;
               plr->hidden=0;
               ready_weapon(usrnum,NULL,NULL); /* no weapon: unready it     */
               break;
          /* FOLLOW <user>: walk after another player (monsters: not yet) */
          case CMD_FOLLOW:
               rc=cmd_follow(plr,cmd);
               break;
          /* IDENTITY does nothing (above); TOPTEN shows the top-ten lists */
          case CMD_IDENTITY:
               rc=cmd_identity(plr,cmd);
               break;
          case CMD_TOPTEN:
               rc=cmd_topten(plr,cmd);
               break;
          /* QUIET and BRIEF: short room descriptions from now on */
          case CMD_QUIET:
          case CMD_BRIEF:
               if (margc == 1) {
                    set_user_display_mode(0,usrnum); /* 0 = not verbose     */
                    prf("Quiet mode set\r");
                    tell_user(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /* VERBOSE: full room descriptions */
          case CMD_VERBOSE:
               if (margc == 1) {
                    set_user_display_mode(1,usrnum); /* 1 = verbose         */
                    prf("Verbose mode set\r");
                    tell_user(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /* VERSION: the module's version string */
          case CMD_VERSION:
               if (margc == 1) {
                    prf(ANSI_GREY);
                    prf("MajorMUD v %s\r",mudver);
                    tell_user(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /* TALK FAST / TALK SLOW: switch the talking mode */
          case CMD_TALK:
               if (margc != 2) {
                    prf(ANSI_LTREDBLK);
                    prf("Talk syntax is TALK {Fast/Slow}\r");
                    tell_user(usrnum);
               }
               else if (sameas(margv[1],"Fast")) {
                    set_user_talk_fast(usrnum,1); /* 1 = fast               */
               }
               else if (sameas(margv[1],"Slow")) {
                    set_user_talk_fast(usrnum,0); /* 0 = slow               */
               }
               else {
                    rc=0;
               }
               break;
          /*
          SCAN (and WHO): list the players now in the game.  The mode
          0 asks for the list only; a nonzero mode (used by the sysop
          menu) adds a "There are n users in the game." line after it.
          */
          case CMD_SCAN:
               if (margc == 1) {
                    display_scan_of_users(0);
               }
               else {
                    rc=0;
               }
               break;
          /* GUARD does nothing (above); SNEAK, PICKLOCK, SEARCH: skills */
          case CMD_GUARD:
               rc=cmd_guard(plr,cmd);
               break;
          case CMD_SNEAK:
               rc=cmd_sneak(plr,cmd);
               break;
          case CMD_PICKLOCK:
               rc=cmd_picklock(plr,cmd);
               break;
          case CMD_SEARCH:
               rc=cmd_search(plr,cmd);
               break;
          /*
          EXITS: list the exits, if there is light enough to see them.
          can_see() fills in the room's light level and a description
          of it, and when the player cannot see (too dark, too bright,
          or blind) it has already told the player so.
          */
          case CMD_EXITS:
               if (margc == 1) {
                    if (can_see(usrnum,plr,&light,&lightdesc)) {
                         /* NULL = the player's own room, 1 = send it now */
                         display_visible_exits(usrnum,NULL,1);
                    }
               }
               else {
                    rc=0;
               }
               break;
          /*
          STATLINE ON / OFF / FULL: how much status line the player sees
          with the prompt.  FULL also makes an empty line (just Enter)
          redraw the room (execute_input()).  The syntax message is
          written twice, once for the wrong number of words and once for
          an unknown option; the compiler merged the copies (the je/jmp
          pair at 4:0897 is what is left of the first).
          */
          case CMD_STATLINE:
               if (margc != 2) {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: STATLINE {ON/OFF/FULL}\r");
                    tell_user(usrnum);
               }
               else if (sameas(margv[1],"on")) {
                    set_user_statline(usrnum,SL_ON);
               }
               else if (sameas(margv[1],"off")) {
                    set_user_statline(usrnum,SL_OFF);
               }
               else if (sameas(margv[1],"full")) {
                    set_user_statline(usrnum,SL_FULL);
               }
               else {
                    prf(ANSI_LTREDBLK);
                    prf("Syntax: STATLINE {ON/OFF/FULL}\r");
                    tell_user(usrnum);
               }
               break;
          /* PROFILE: show the character's settings (display mode, ...) */
          case CMD_PROFILE:
               if (margc == 1) {
                    display_profile(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /*
          The bank: DEPOSIT and WITHDRAW move copper between the
          character and the bank book, BANKBOOK shows the book.  BORROW
          and REPAY are recognised but do nothing (above).
          */
          case CMD_DEPOSIT:
               rc=cmd_deposit(plr,cmd);
               break;
          case CMD_WITHDRAW:
               rc=cmd_withdraw(plr,cmd);
               break;
          case CMD_BORROW:
               rc=cmd_borrow(plr,cmd);
               break;
          case CMD_REPAY:
               rc=cmd_repay(plr,cmd);
               break;
          case CMD_BANKBOOK:
               rc=cmd_bankbook(plr,cmd);
               break;
          /* doors: OPEN and CLOSE (LOCK is further down) */
          case CMD_OPEN:
               rc=cmd_open(plr,cmd);
               break;
          case CMD_CLOSE:
               rc=cmd_close(plr,cmd);
               break;
          /*
          BREAK: stop whatever the player is doing: resting, meditating,
          autocombat, dragging someone and sneaking.
          */
          case CMD_BREAK:
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               /* autocombat: tell the player and the room it is over */
               if (is_inside_autocombat(usrnum)) {
                    display_autocombat_broken(usrnum,1); /* 1 = tell room   */
               }
               /* 1 = also cap the energy left over */
               kill_autocombat(usrnum,1);
               /* dragging another player: let go of him */
               if (plr->status&ST_DRAGGING) {
                    prf(ANSI_CLRLINE);
                    prf("You are no longer dragging %s\r",
                        get_user_name(plr->dragging));
                    tell_user(usrnum);
                    plr->status&=~ST_DRAGGING;
               }
               /* sneaking: stop */
               if (plr->status&ST_SNEAKING) {
                    prf(ANSI_CLRLINE);
                    prf("You are no longer sneaking.\r");
                    tell_user(usrnum);
                    plr->status&=~ST_SNEAKING;
               }
               break;
          /* AID <player>: tend a wounded player, whose wounds then heal */
          case CMD_AID:
               rc=cmd_aid(plr,cmd);
               break;
          /*
          DRAG <player> [direction]: drag a badly wounded player along
          (a healthy one is refused: "too healthy to be dragged").  DRAG
          typed alone stops dragging the player being dragged.
          */
          case CMD_DRAG:
               rc=cmd_drag(plr,cmd);
               break;
#ifdef GCWINNT
          case CMD_AUTOCOMBAT:
               rc=0;
               break;
#endif
          /*
          SYSOP: the sysop's commands inside the game (cmd_sysop(),
          LJNCMDB).  By its strings it also shows the registration number
          and the demo-mode state.
          */
          case CMD_SYSOP:
               rc=cmd_sysop(plr,cmd);
               break;
          /* gang invitations: INVITE MEMBER <player>, and taking it back */
          case CMD_INVITE:
               rc=cmd_invite(plr,cmd);
               break;
          case CMD_UNINVITE:
               rc=cmd_uninvite(plr,cmd);
               break;
          /*
          BACKRANK, FRONTRANK and MIDRANK: the player's place in the
          party's battle line (2 = back, 1 = front, 0 = middle, as passed
          to change_user_rank()).  Changing rank ends resting and
          meditating.  The rank is only for players who are in a party;
          change_user_rank() says so when they are not.
          */
          case CMD_BACKRANK:
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               if (margc == 1) {
                    change_user_rank(usrnum,2); /* 2 = back rank            */
               }
               else {
                    rc=0;
               }
               break;
          case CMD_FRONTRANK:
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               if (margc == 1) {
                    change_user_rank(usrnum,1); /* 1 = front rank           */
               }
               else {
                    rc=0;
               }
               break;
          case CMD_MIDRANK:
               plr->status&=~ST_RESTING;
               plr->status2&=~ST2_MEDITATING;
               if (margc == 1) {
                    change_user_rank(usrnum,0); /* 0 = middle rank          */
               }
               else {
                    rc=0;
               }
               break;
          /*
          TRAIN: only in a training room (a shop of the training type).
          TRAIN alone trains the character up to the next level when it
          has the experience and the money; TRAIN STATS lets the player
          re-assign the character's stat points (the word "stats" is what
          cmd_train() compares the argument with, 19:674C; what the
          editor does with the points is inferred).  cmd_train() returns
          2 when it has started the stat editor, so the caller then gets
          a 2 back (and, as with a delay, shows no prompt).
          */
          case CMD_TRAIN:
               rc=cmd_train(plr,cmd);
               break;
          /* PARTY: show who is in the player's party */
          case CMD_PARTY:
               if (margc == 1) {
                    display_party(usrnum);
               }
               else {
                    rc=0;
               }
               break;
          /*
          PAGE: a toggle for the "paging" setting.  The module's inject
          routine (ljngame_injrou, 3:7C64) reads it to decide whether
          text that another user's action pushes onto this player's
          screen may be delivered (CONFIRMED that it reads the field; the
          wording of the effect is inferred).  The message shows the new
          state.
          */
          case CMD_PAGE:
               if (margc == 1) {
                    plr->paging=!plr->paging;
                    prf("Paging is now set to %s\r",
                        plr->paging ? "Ok" : "Off");
                    tell_user(usrnum);
                    save_player(usrnum); /* keep the setting                */
               }
               else {
                    rc=0;
               }
               break;
          /*
          SET: the character's options (the suicide password, the message
          style, talking mode, and others; cmd_set() is a long routine).
          */
          case CMD_SET:
               rc=cmd_set(plr,cmd);
               break;
          /* EXPERIENCE: show experience and what the next level needs */
          case CMD_EXPERIENCE:
               rc=cmd_experience(plr,cmd);
               break;
          /* WHISPER: a private message (telepathy) to one player */
          case CMD_WHISPER:
               rc=cmd_whisper(plr,cmd);
               break;
          /* LOCK <direction>: lock a door */
          case CMD_LOCK:
               rc=cmd_lock(plr,cmd);
               break;
          /* BROADGANG: a message to the whole gang; DISBAND {Party/Gang} */
          case CMD_BROADGANG:
               rc=cmd_broadgang(plr,cmd);
               break;
          case CMD_DISBAND:
               rc=cmd_disband(plr,cmd);
               break;
          /* talking to monsters: ASK <monster> [question], GREET <monster> */
          case CMD_ASK:
               rc=cmd_ask(plr,cmd);
               break;
          case CMD_GREET:
               rc=cmd_greet(plr,cmd);
               break;
          /* FEEDBACK <comments>: mail the comments to the sysop */
          case CMD_FEEDBACK:
               if (margc == 1) {
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("Syntax: FEEDBACK {comments}\r");
                    tell_user(usrnum);
               }
               else {
                    rstrin();      /* the whole rest of the line            */
                    send_feedback_mail(usrnum);
                    prf(ANSI_CLRLINE);
                    prf("Thank you for your input... email sent.\r");
                    tell_user(usrnum);
               }
               break;
          /*
          CREATE <name> founds a gang (the character must have enough
          experience and not be in a gang already).  FORGIVE: its messages
          say "the gods have forgiven you / %s for your action"; what
          exactly is forgiven is not shown here (see cmd_forgive()).
          */
          case CMD_CREATE:
               rc=cmd_create(plr,cmd);
               break;
#ifdef GCWINNT
          case CMD_DISMISS:
               rc=0;
               break;
#endif
          case CMD_FORGIVE:
               rc=cmd_forgive(plr,cmd);
#ifdef GCWINNT
               break;
          case CMD_RESEARCH:
               rc=0;
#endif
               break;
          /* SHARE <amount> <currency> [WITH ROOM/PARTY]: give out money, */
          /* by default to the party */
          case CMD_SHARE:
               rc=cmd_share(plr,cmd);
               break;
          /* WEALTH: show how much money the character has */
          case CMD_WEALTH:
               rc=display_user_money(usrnum,plr);
#ifdef GCWINNT
               break;
          case CMD_HUNT:
               rc=0;
               break;
          case CMD_DEFEND:
               rc=0;
               break;
          case CMD_THROW:
               rc=0;
               break;
          case CMD_FIRE:
               rc=0;
               break;
          case CMD_SHOOT:
               rc=0;
#endif
               break;
          /*
          REST: sit down to recover hit points faster.  It breaks off
          autocombat; a poisoned player cannot rest.  The room is told
          only when the player was not resting already.
          */
          case CMD_REST:
               /* resting ends combat; 0 = tell only the player */
               if (is_inside_autocombat(usrnum)) {
                    display_autocombat_broken(usrnum,0);
               }
               kill_autocombat(usrnum,1);
               /* a poisoned player is too sick to rest */
               if (plr->poison > 0) {
                    prf("You are too sick to rest!\r");
                    tell_user(usrnum);
                    break;
               }
               /*
               Tell the room only when the player was not resting
               already.  Everyone in the room except the player gets the
               line (-1 = no second exception), at any noise level, even
               blinded players, followed by their prompt and with no
               colour prefix.
               */
               if (!(plr->status&ST_RESTING)) {
                    prf(ANSI_CLRLINE);
                    prf("%s stops to rest.\r",plr->firstname);
                    tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               }
               /* resting ends hiding, sneaking and meditating */
               plr->status|=ST_RESTING;
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
               plr->status2&=~ST2_MEDITATING;
               plr->resttick=0;    /* start counting the rest again         */
               prf("You are now resting.\r");
               tell_user(usrnum);
               break;
          /*
          MEDITATE: like REST, but recovers mana (kai), for players with
          the Meditate ability only.  Without the ability the command
          quietly does nothing.  It breaks off autocombat; a poisoned
          player cannot meditate, and there is nothing to gain with full
          mana.
          */
          case CMD_MEDITATE:
               /* NULL = look the ability up by user number */
               if (user_has_ability(ABL_MEDITATE,usrnum,NULL)) {
                    /* meditating ends combat; 0 = tell only the player */
                    if (is_inside_autocombat(usrnum)) {
                         display_autocombat_broken(usrnum,0);
                    }
                    kill_autocombat(usrnum,1);
                    /* a poisoned player cannot meditate */
                    if (plr->poison > 0) {
                         prf("You are too sick to meditate!\r");
                         tell_user(usrnum);
                         break;
                    }
                    /* full mana: nothing to gain; clamp it to the maximum */
                    if (plr->mana >= plr->maxmana) {
                         plr->mana=plr->maxmana; /* never above maximum     */
                         prf("Meditation will not help at this time.\r");
                         tell_user(usrnum);
                         break;
                    }
                    /* tell the room, unless the player was already at it */
                    if (!(plr->status2&ST2_MEDITATING)) {
                         prf(ANSI_CLRLINE);
                         prf("%s kneels to meditate.\r",plr->firstname);
                         tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    }
                    /* meditating ends hiding, sneaking and resting */
                    plr->status2|=ST2_MEDITATING;
                    plr->hidden=0;
                    plr->status&=~ST_SNEAKING;
                    plr->status&=~ST_RESTING;
                    plr->medtick=0; /* start counting again                 */
                    prf("You are now meditating.\r");
                    tell_user(usrnum);
               }
               break;
          /*
          ACTION or ACTION LIST: list the social actions; ACTION ON and
          ACTION OFF: see other players' social actions or not.
          */
          case CMD_ACTION:
               if (margc == 1 || ljnsame(margv[1],"list")) {
                    display_list_of_actions();
               }
               else if (ljnsame(margv[1],"on")) {
                    plr->settings&=~PS_NOACTIONS;
               }
               else if (ljnsame(margv[1],"off")) {
                    plr->settings|=PS_NOACTIONS;
               }
               else {
                    rc=0;
               }
               break;
          /* channels: telepath (>name), gossip, auction */
          case CMD_DIRECTMSG:
               rc=cmd_direct_message(plr,cmd);
               break;
          case CMD_GOSSIP:
               rc=cmd_gossip(plr,cmd);
               break;
          case CMD_AUCTION:
               rc=cmd_auction(plr,cmd);
               break;
          /*
          APPRAISE <item>: in a shop, ask what the shop would pay for an
          item (it calls sell_item() with its last argument 1; inferred).
          PURGE: take a spell out of the character's spellbook.
          */
          case CMD_APPRAISE:
               rc=cmd_appraise(plr,cmd);
               break;
          case CMD_PURGE:
               rc=cmd_purge(plr,cmd);
               break;
          /*
          GLOBAL <command>: hands the rest of the line to the Major BBS's
          global commands (cmd_global() tries the kernel's list of global
          command handlers one by one; inferred from that loop).
          */
          case CMD_GLOBAL:
               rc=cmd_global(plr,cmd);
               break;
#ifdef GCWINNT
          case CMD_TEXT:
               rc=0;
               break;
#else
          /*
          The codes parse_command() knows but nothing here handles, and
          "no match".  The bytes only show that some case group with
          "rc=0" stood here (seg4:1055); which codes it listed cannot be
          seen, because all of them and the default end up at the same
          place.  This list is the natural reading (inferred).
          */
          case CMD_NONE:
          case CMD_SOUND:
          case CMD_THROW:
          case CMD_FIRE:
#endif
          case CMD_DONATE:
#ifdef GCWINNT
               rc=0;
               break;
#endif
          case CMD_PLAY:
#ifdef GCWINNT
               rc=0;
               break;
#else
          case CMD_SHOOT:
#endif
          case CMD_TAKE:
#ifndef GCWINNT
          case CMD_TEXT:
          case CMD_AUTOCOMBAT:
          case CMD_DEFEND:
          case CMD_HUNT:
          case CMD_DISMISS:
          case CMD_RESEARCH:
#endif
               rc=0;
               break;
          /*
          FORGET [name]: the list of players whose invitations and
          whispers this player does not want (LJNFORGT).  It takes the
          user number, not the player record.
          */
          case CMD_FORGET:
               rc=cmd_forget(usrnum);
               break;
          /* gang ranks: PROMOTE a member to lieutenant, DEMOTE him again */
          case CMD_PROMOTE:
               rc=cmd_promote(plr,cmd);
               break;
          case CMD_DEMOTE:
               rc=cmd_demote(plr,cmd);
               break;
          }
     }
     rstmbk();                     /* back to the caller's message file     */
     return(rc);
}
