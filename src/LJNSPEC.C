#ifdef GCWINNT
/***************************************************************************
 *                                                                         *
 *   LJNSPEC.C                                                             *
 *                                                                         *
 *   The text block script engine.  Rooms, spells, monsters, deaths and    *
 *   sysop commands can point at a WCCTEXT text block whose lines are      *
 *   little scripts: clauses such as "checkitem 123 45", "takeitem 123",   *
 *   "teleport 100 1" or "text 789", separated by ':'.                     *
 *   perform_matched_action() runs one such line clause by clause (42      *
 *   keywords: conditions on items, abilities, stats, class, level and     *
 *   alignment, and actions such as giving items, coins, abilities and     *
 *   experience, teleporting, summoning and showing texts).                *
 *   perform_special_command() runs the lines whose pattern matches what   *
 *   the player typed (room commands), perform_text_block_as_special_command()  *
 *   runs every line of a block (spells, deaths, monster questions, sysop  *
 *   text blocks), and the "random" clause picks one line by a percentage  *
 *   roll.                                                                 *
 *                                                                         *
 **************************************************************************/
#else
/***************************************************************************
 *                                                                         *
 *   LJNSPEC.C                                                             *
 *                                                                         *
 *   The text block script engine.  Rooms, spells, monsters, deaths and    *
 *   sysop commands can point at a WCCTEXT text block whose lines are      *
 *   little scripts: clauses such as "checkitem 123 45", "takeitem 123",   *
 *   "teleport 100 1" or "text 789", separated by ':'.                     *
 *   perform_matched_action() runs one such line clause by clause (42      *
 *   keywords: conditions on items, abilities, stats, class, level and     *
 *   alignment, and actions such as giving items, coins, abilities and     *
 *   experience, teleporting, summoning and showing texts).                *
 *   perform_special_command() runs the lines whose pattern matches what   *
 *   the player typed (room commands), perform_text_block_as_special_co()  *
 *   runs every line of a block (spells, deaths, monster questions, sysop  *
 *   text blocks), and the "random" clause picks one line by a percentage  *
 *   roll.                                                                 *
 *                                                                         *
 **************************************************************************/
#endif

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/*
The object has no variables of its own: its data segment (seg68, 0x390
bytes) holds only the string literals below, in order of first use, from
offset 0000 on.  The screen string ANSI_CLRLINE (MAJORMUD.H) is the first
of them (seg68:0000).
*/

/*
Result of one clause, and of perform_matched_action() for a whole line:
ACT_OK means "carry on with the next clause", ACT_STOP means a condition
failed (or a clause ended the line on purpose) and the rest of the line is
skipped.  perform_matched_action() returns 0 when there is nothing to do.
*/
#define ACT_OK     1               /* clause done, carry on with the line  */
#define ACT_STOP   2               /* condition failed: stop the line      */

#define MAXTAKEN   100             /* items one line remembers for refunds */

/* the clause handlers called by perform_matched_action() */
STATIC void show_action_message(long msgnum,int usrnum,struct player *plr);
STATIC int do_action_price(int usrnum,struct player *plr,char *clause,
                           char **next);
STATIC int do_action_checkspell(int usrnum,struct player *plr,char *clause,
                                char **next);
STATIC int do_action_skill(int usrnum,struct player *plr,char *clause,
                           char **next,char mode);
STATIC int do_action_teleport(int usrnum,struct player *plr,char *clause,
                              char **next);
STATIC int do_action_flag(int usrnum,struct player *plr,char *clause,
                          char **next);
STATIC int do_action_learnspell(int usrnum,struct player *plr,char *clause,
                                char **next);
STATIC int do_action_needmonster(int usrnum,struct player *plr,char *clause,
                                 char **next);

/* the "random" clause's text block runner */
STATIC char perform_random_text_block(int usrnum,long textid);

/*
Shows one WCCMSG game message on behalf of a text block clause.  A WCCMSG
record holds up to three lines; here line 0 goes to the player who set
the clause off, and line 1 (which may contain a %s for the player's first
name) goes to everyone else in the player's room.  An empty line is not
sent.  Passing plr as NULL suppresses the room line (no caller in this
file does).  Called by most condition clauses to explain why they failed,
and by the "message" clause.
*/
STATIC void
show_action_message(               /* show a WCCMSG message for an action  */
long msgnum,                       /*   WCCMSG message number              */
int usrnum,                        /*   user number of the actor           */
struct player *plr)                /*   the actor, NULL for no room text   */
{
     struct mudmsg *msg;

     msg=get_message_data(msgnum);
     if (msg != NULL) {
          /* line 0: tell the player, on a freshly erased line */
          if (msg->msgs[0][0] != '\0') {
               prf(ANSI_CLRLINE);
               prf("%s\r",msg->msgs[0]);
               tell_user(usrnum);
          }
          /* line 1: tell the rest of the room, with the actor's name */
          if (msg->msgs[1][0] != '\0' && plr != NULL) {
               prf(ANSI_CLRLINE);
               prf(msg->msgs[1],plr->firstname);
               prf("\r");
               /* everyone but the actor, blind players too, with a */
               /* fresh prompt and no colour prefix                 */
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                    TELL_PROMPT,TELL_NOCOLOR);
          }
     }
}

/*
The "price <copper> [message]" clause: the player must pay an amount
given in copper.  check_currency() compares it with the value of all the
coins the player carries (2:D0BA).  When the player can afford it, the
coins are taken silently (deduct_currency()) and the line goes on.
Otherwise the optional WCCMSG message is shown and the line stops.  The
caller, perform_matched_action(), gives back items taken earlier in the
same line when this fails and KID_GLOVES is on.  Returns ACT_OK or
ACT_STOP; *next is set to NULL when the line stops.
*/
STATIC int
do_action_price(                   /* "price <copper> [msg]": pay to pass  */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next)                       /*   in/out: rest of the action line    */
{
     int result;
     char *rest;
     char *arg;
     long price;
     long msgnum;

     result=ACT_OK;
     rest=*next;
     /* skip the keyword; skpwht() never returns NULL, so this is always */
     /* taken (a missing number reads as 0)                              */
     arg=skpwht(skpwrd(clause));
     if (arg != NULL) {
          price=atol(arg);
          /* the price is the last (copper) argument of the coin pair */
          if (check_currency(usrnum,0L,0L,0L,0L,price)) {
               deduct_currency(usrnum,0L,0L,0L,0L,price,0);    /* silently */
          }
          else {
               /* too poor: show the optional message and stop the line */
               arg=skpwht(skpwrd(arg));
               if (arg != NULL) {
                    msgnum=atol(arg);
                    show_action_message(msgnum,usrnum,plr);
               }
               if (rest != NULL) {
                    rest[-1]=':';            /* put the cut separator back */
               }
               rest=NULL;
               result=ACT_STOP;
          }
     }
     *next=rest;
     return(result);
}

#ifdef GCWINNT
/*
The "checkspell <spell> <text block>" clause: the line goes on only while
the given spell is in effect on the player (one of the spells cast on the
character, plr->spells[]).  If it is not, the given text block is run as
a script (perform_text_block_as_special_command()) and the line stops.
Returns ACT_OK or ACT_STOP; *next is set to NULL when the line stops.
*/
#else
/*
The "checkspell <spell> <text block>" clause: the line goes on only while
the given spell is in effect on the player (one of the spells cast on the
character, plr->spells[]).  If it is not, the given text block is run as
a script (perform_text_block_as_special_co()) and the line stops.
Returns ACT_OK or ACT_STOP; *next is set to NULL when the line stops.
*/
#endif
STATIC int
do_action_checkspell(              /* "checkspell": need an active spell   */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next)                       /*   in/out: rest of the action line    */
{
     int result;
     char *rest;
     char *arg;
     long spellnum;
     long textid;
     char found;
     int i;

     result=ACT_OK;
     rest=*next;
     found=FALSE;
     arg=skpwht(skpwrd(clause));            /* always non-NULL (see price) */
     if (arg != NULL) {
          /* is the spell among those currently cast on the player? */
          spellnum=atol(arg);
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] == spellnum) {
                    found=TRUE;
               }
          }
          /* no: run the text block that handles it, then stop the line */
          if (!found) {
               arg=skpwht(skpwrd(arg));
               if (arg != NULL) {
                    textid=atol(arg);
#ifdef GCWINNT
                    perform_text_block_as_special_command(usrnum,textid);
#else
                    perform_text_block_as_special_co(usrnum,textid);
#endif
               }
               if (rest != NULL) {
                    rest[-1]=':';            /* put the cut separator back */
               }
               rest=NULL;
               result=ACT_STOP;
          }
     }
     *next=rest;
     return(result);
}

/*
The two stat clauses, which share the stat names below.

"checkskill <stat> <minimum> <message>" (mode 1): a plain test.  When the
player's stat is below the minimum, the WCCMSG message is shown and the
line stops.

"testskill <stat> <modifier> <text block>" (mode 0): a random test.  A
number from 0 up to the stat's range (maxval: 150 for the six attributes
and magic resistance, 175 for the thief and caster skills, 110 for
perception, 100 for current hit points) is rolled and the modifier added;
when the result is above the player's stat, the text block runs and the
line stops.  So a high stat makes the player more likely to pass, and a
positive modifier makes the test harder.

An unknown stat name tests a value of 0 against a range of 100.  The
code also has a two-argument form, "testskill <stat> <text block>", but
it can never run (see the comment at the test).  Returns ACT_OK or
ACT_STOP; *next is set to NULL when the line stops.
*/
STATIC int
do_action_skill(                   /* check or roll against a stat/skill   */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next,                       /*   in/out: rest of the action line    */
char mode)                         /*   1=checkskill, 0=testskill          */
{
     int result;
     char *rest;
     char *arg;
     int maxval;
     int value;
     long textid;                    /* message (checkskill) or text block */
     long needed;                    /* minimum (check) or modifier (test) */

     result=ACT_OK;
     rest=*next;
     arg=skpwht(skpwrd(clause));            /* always non-NULL (see price) */
     if (arg != NULL) {
          /* look up the named stat: its roll range and the player's value */
          if (sameto("agility",arg)) {
               maxval=150;
               value=plr->agi;
          }
          else if (sameto("strength",arg)) {
               maxval=150;
               value=plr->str;
          }
          else if (sameto("intellect",arg)) {
               maxval=150;
               value=plr->intel;
          }
          else if (sameto("wisdom",arg)) {
               maxval=150;
               value=plr->wil;
          }
          else if (sameto("health",arg)) {
               maxval=150;
               value=plr->hea;
          }
          else if (sameto("charm",arg)) {
               maxval=150;
               value=plr->cha;
          }
          else if (sameto("spellcasting",arg)) {
               maxval=175;
               value=plr->spellcast;
          }
          else if (sameto("perception",arg)) {
               maxval=110;
               value=plr->perception;
          }
          else if (sameto("stealth",arg)) {
               maxval=175;
               value=plr->stealth;
          }
          else if (sameto("thievery",arg)) {
               maxval=175;
               value=plr->thievery;
          }
          else if (sameto("traps",arg)) {
               maxval=175;
               value=plr->traps;
          }
          else if (sameto("picklocks",arg)) {
               maxval=175;
               value=plr->picklocks;
          }
          else if (sameto("tracking",arg)) {
               maxval=175;
               value=plr->tracking;
          }
          else if (sameto("magicresistance",arg)) {
               maxval=150;
               value=plr->mr;
          }
          else if (sameto("current_hp",arg)) {
               maxval=100;
               value=plr->hp;
          }
          else {
               /* unknown stat name: the player counts as having 0 */
               maxval=100;
               value=0;
          }
          /* always true: every branch above sets a positive range */
          if (maxval > 0) {
               /* the number after the stat, then the word after that */
               arg=skpwht(skpwrd(arg));
               needed=atoi(arg);                    /* minimum or modifier */
               arg=skpwht(skpwrd(arg));
               if (mode) {
                    /* checkskill: fail with the message below the minimum */
                    if (arg != NULL) {
                         textid=atoi(arg);               /* message number */
                         if (value < needed) {
                              if (rest != NULL) {
                                   rest[-1]=':';
                              }
                              rest=NULL;
                              result=ACT_STOP;
                              show_action_message(textid,usrnum,plr);
                         }
                    }
               }
               else {
                    /*
                    testskill.  skpwht() never returns NULL, so the third
                    word is always taken as the text block (0 when it is
                    missing) and the else branch, meant for the two-word
                    form "testskill <stat> <text block>", never runs.
                    */
                    if (arg != NULL) {
                         textid=atoi(arg);            /* text block number */
                    }
                    else {
                         textid=needed;           /* shift the words along */
                         needed=0;
                    }
                    /* roll 0..range plus the modifier against the stat */
                    if (genrdn(0,maxval)+needed > value) {
                         if (rest != NULL) {
                              rest[-1]=':';
                         }
                         rest=NULL;
                         result=ACT_STOP;
#ifdef GCWINNT
                         perform_text_block_as_special_command(usrnum,textid);
#else
                         perform_text_block_as_special_co(usrnum,textid);
#endif
                    }
               }
          }
     }
     *next=rest;
     return(result);
}

/*
The teleport clauses.  "teleport <room> [<map>]" moves the player to a
given room.  The named forms ("teleport_silvermere", "teleport_sewers",
...) move the player to a random room of one area: each area is a fixed
list of room number ranges on map 1 or map 7, and the area names are
inferred from the keywords only (the ranges were not checked against the
map files).  Several ranges are picked with genrdn(); its top value falls
to the default case, so the first range of such an area is twice as likely
as the others.

Before the move the player stops dragging anyone and every follower stops
following.  The move goes through set_user_location() with no_history
0, so it is presumably kept in the player's trail (inferred from the
parameter name).  If the player did not end up in that room (for
example because it does not exist), the line stops.  A plain "teleport"
without a room, or with room or map 0, does nothing and passes.  Returns
ACT_OK or ACT_STOP; *next is set to NULL when the line stops.
*/
STATIC int
do_action_teleport(                /* "teleport..." clauses: move player   */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next)                       /*   in/out: rest of the action line    */
{
     int result;
     char *rest;
     char *arg;
     long room;
     long map;

     result=ACT_OK;
     rest=*next;
     room=0L;
     map=0L;
     /* Silvermere (inferred): 17 room ranges on map 1 */
     if (sameto("teleport_silvermere",clause)) {
          switch (genrdn(1,18)) {
          case 1:
          default:                                   /* 18 also lands here */
               room=lngrnd(3L,10L);
               break;
          case 2:
               room=lngrnd(12L,37L);
               break;
          case 3:
               room=lngrnd(45L,62L);
               break;
          case 4:
               room=lngrnd(66L,108L);
               break;
          case 5:
               room=lngrnd(112L,116L);
               break;
          case 6:
               room=lngrnd(117L,129L);
               break;
          case 7:
               room=lngrnd(130L,141L);
               break;
          case 8:
               room=lngrnd(143L,146L);
               break;
          case 9:
               room=lngrnd(184L,191L);
               break;
          case 10:
               room=lngrnd(207L,230L);
               break;
          case 11:
               room=lngrnd(231L,238L);
               break;
          case 12:
               room=lngrnd(240L,256L);
               break;
          case 13:
               room=lngrnd(301L,304L);
               break;
          case 14:
               room=lngrnd(344L,348L);
               break;
          case 15:
               room=lngrnd(394L,397L);
               break;
          case 16:
               room=lngrnd(437L,445L);
               break;
          case 17:
               room=lngrnd(1013L,1016L);
               break;
          }
          map=1L;
     }
     /* the sewers (inferred): two ranges on map 1 */
     else if (sameto("teleport_sewers",clause)) {
          map=1L;
          switch (genrdn(1,3)) {
          case 1:
          default:                                    /* 3 also lands here */
               room=lngrnd(547L,737L);
               break;
          case 2:
               room=lngrnd(751L,815L);
               break;
          }
     }
     /* the slum sewers (inferred), map 1 */
     else if (sameto("teleport_slumsewers",clause)) {
          map=1L;
          room=lngrnd(859L,1010L);
     }
     /* the slums (inferred), map 1 */
     else if (sameto("teleport_slums",clause)) {
          map=1L;
          room=lngrnd(1072L,1231L);
     }
     /* Darkwood (inferred): two ranges on map 1 */
     else if (sameto("teleport_darkwood",clause)) {
          map=1L;
          switch (genrdn(1,3)) {
          case 1:
          default:                                    /* 3 also lands here */
               room=lngrnd(1396L,1417L);
               break;
          case 2:
               room=lngrnd(1647L,1750L);
               break;
          }
     }
     /* the Elder Grove (inferred), map 7 */
     else if (sameto("teleport_eldergrove",clause)) {
          map=7L;
          room=lngrnd(21L,133L);
     }
     /* the labyrinth (inferred), map 1 */
     else if (sameto("teleport_labyrinth",clause)) {
          map=1L;
          room=lngrnd(1828L,2106L);
     }
     /* the black caverns (inferred), map 1 */
     else if (sameto("teleport_blackcaverns",clause)) {
          map=1L;
          room=lngrnd(1450L,1635L);
     }
     /* the hazy fungus area (inferred), map 7 */
     else if (sameto("teleport_fungushazy",clause)) {
          map=7L;
          room=lngrnd(156L,729L);
     }
     /* the cracked lava area (inferred), map 7 */
     else if (sameto("teleport_crackedlava",clause)) {
          map=7L;
          room=lngrnd(732L,1006L);
     }
     /* the black fortress (inferred): two ranges on map 7 */
     else if (sameto("teleport_blackfortress",clause)) {
          map=7L;
          switch (genrdn(1,3)) {
          case 1:
          default:                                    /* 3 also lands here */
               room=lngrnd(1173L,1217L);
               break;
          case 2:
               room=lngrnd(1223L,1284L);
               break;
          }
     }
     /* the obsidian area (inferred), map 7 */
     else if (sameto("teleport_obsidian",clause)) {
          map=7L;
          room=lngrnd(1289L,1358L);
     }
     /* plain "teleport <room> [<map>]" */
     else {
          arg=skpwht(skpwrd(clause));
          if (arg != NULL) {
               room=atol(arg);
               arg=skpwht(skpwrd(arg));
               if (arg != NULL) {
                    map=atol(arg);
               }
          }
     }
     /* move the player alone: no one dragged along, no followers */
     if (room != 0L && map != 0L) {
          plr->dragging=-1;
          stop_following(usrnum,-1);                /* all of my followers */
          set_user_location(usrnum,room,map,0);            /* no_history=0 */
          /* did the move happen?  If not, stop the line */
#ifdef GCWINNT
          if (plr->room != (unsigned)room || plr->map != (unsigned)map) {
#else
          if (plr->room != room || plr->map != map) {
#endif
               if (rest != NULL) {
                    rest[-1]=':';            /* put the cut separator back */
               }
               rest=NULL;
               result=ACT_STOP;
          }
     }
     *next=rest;
     return(result);
}

/*
The "flag <1-64> set|check|test|clear [message]" clause, meant to keep
64 quest flags per character: flags 1-32 in plr->qflags and 33-64 in
plr->qflags2.  "set" and "clear" change a flag, "check" stops the line
(with the message) unless the flag is set, "test" stops it if the flag
is set.

(sic) As written it only checks the range: a flag number outside 1-64
stops the line, any other passes and changes nothing.  The sub-command
and the message number are read from the wrong word (see the comment in
the code), so none of the four sub-commands ever matches.  The code is
kept exactly as the original's.  Returns ACT_OK or ACT_STOP; *next is
set to NULL when the line stops.
*/
STATIC int
do_action_flag(                    /* "flag <1-64> set|check|test|clear"   */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next)                       /*   in/out: rest of the action line    */
{
     int result;
     char *rest;
     char *arg;
     int flagnum;
     unsigned long mask;
     long msgnum;

     result=ACT_OK;
     rest=*next;
     arg=skpwht(skpwrd(clause));            /* always non-NULL (see price) */
     if (arg != NULL) {
          /* a flag number outside 1-64 stops the line */
          flagnum=atoi(arg);
          if (flagnum < 1 || flagnum > 64) {
               if (rest != NULL) {
                    rest[-1]=':';            /* put the cut separator back */
               }
               rest=NULL;
               result=ACT_STOP;
          }
          else {
               /* the flag's bit in qflags (1-32) or qflags2 (33-64) */
               if (flagnum < 33) {
                    mask=1L<<(flagnum-1);
               }
               else if (flagnum < 65) {
                    mask=1L<<(flagnum-33);
               }
               /*
               (sic) The word after the flag number was meant, but this
               is the flag number again, so "set", "check", "test" and
               "clear" never match and the clause does nothing.  The
               message numbers below are read from the same wrong place.
               */
               arg=skpwht(skpwrd(clause));
               /* "set": turn the flag on */
               if (sameto("set",arg)) {
                    if (flagnum < 33) {
                         plr->qflags|=mask;
                    }
                    else if (flagnum < 65) {
                         plr->qflags2|=mask;
                    }
               }
               /*
               "check": stop the line, with the message, unless the flag
               is set.  (sic) The || also tests qflags2 with the low mask
               for flags 1-32, so a flag below 33 also counts as set when
               the same bit of qflags2 is set.
               */
               else if (sameto("check",arg)) {
                    if (!((flagnum < 33 && (plr->qflags&mask) != 0L)
                       || (flagnum < 65 && (plr->qflags2&mask) != 0L))) {
                         arg=skpwht(skpwrd(clause));
                         if (arg != NULL) {
                              msgnum=atol(arg);
                              show_action_message(msgnum,usrnum,plr);
                         }
                         if (rest != NULL) {
                              rest[-1]=':';
                         }
                         rest=NULL;
                         result=ACT_STOP;
                    }
               }
               /* "test": stop the line, with the message, if it is set */
               else if (sameto("test",arg)) {
                    if ((flagnum < 33 && (plr->qflags&mask) != 0L)
                     || (flagnum < 65 && (plr->qflags2&mask) != 0L)) {
                         arg=skpwht(skpwrd(clause));
                         if (arg != NULL) {
                              msgnum=atol(arg);
                              show_action_message(msgnum,usrnum,plr);
                         }
                         if (rest != NULL) {
                              rest[-1]=':';
                         }
                         rest=NULL;
                         result=ACT_STOP;
                    }
               }
               /* "clear": turn the flag off */
               else if (sameto("clear",arg)) {
                    if (flagnum < 33) {
                         plr->qflags&=~mask;
                    }
                    else if (flagnum < 65) {
                         plr->qflags2&=~mask;
                    }
               }
          }
     }
     *next=rest;
     return(result);
}

/*
The "learnspell <spell>" clause: teaches the player a spell.  Spell 0
or a spell that does not exist stops the line without a word.  A spell
the player already knows passes silently.  Otherwise the spell is added
to the spellbook when user_can_use_spell() allows it ("You learn the
spell ..."); when it does not, or the spellbook will not take the spell,
the player is told "You don't know what to do with this!" and the line
stops.  Returns ACT_OK or ACT_STOP; *next is
set to NULL when the line stops.
*/
STATIC int
do_action_learnspell(              /* "learnspell <spell>": teach a spell  */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next)                       /*   in/out: rest of the action line    */
{
     int result;
     char *rest;
     char *arg;
#ifdef GCWINNT
     unsigned spellnum;
#else
     int spellnum;
#endif
     struct spell *spell;
     char known;
     int i;
#ifndef GCWINNT

#endif
     result=ACT_OK;
     rest=*next;
     known=FALSE;
     arg=skpwht(skpwrd(clause));            /* always non-NULL (see price) */
     if (arg != NULL) {
          spellnum=atoi(arg);
          spell=get_spell_data(spellnum);
          /* no such spell: stop the line quietly */
          if (spellnum == 0 || spell == NULL) {
               if (rest != NULL) {
                    rest[-1]=':';            /* put the cut separator back */
               }
               rest=NULL;
               result=ACT_STOP;
          }
          else {
               /* does the spellbook already hold it? */
               for (i=0 ; !known && i < NSPELLBOOK ; i++) {
                    if (plr->spellbook[i] == spellnum) {
                         known=TRUE;
                    }
               }
               /* not yet: try to learn it and tell the player */
               if (!known) {
                    prf(ANSI_CLRLINE);
                    /* this player cannot use the spell */
                    if (!user_can_use_spell(plr,spell)) {
                         prf("You don't know what to do with this!\r");
                         if (rest != NULL) {
                              rest[-1]=':';
                         }
                         rest=NULL;
                         result=ACT_STOP;
                    }
                    else if (add_spell_to_spellbook(usrnum,spellnum)) {
                         prf("You learn the spell %s.\r",spell->name);
                    }
                    /* the spellbook would not take it */
                    else {
                         prf("You don't know what to do with this!\r");
                         if (rest != NULL) {
                              rest[-1]=':';
                         }
                         rest=NULL;
                         result=ACT_STOP;
                    }
                    tell_user(usrnum);
               }
          }
     }
     *next=rest;
     return(result);
}

/*
The "needmonster <monster> [message]" clause: the line goes on only if a
monster of the given kind (known-monster number, WCCKNMSR) is among the
active monsters in the player's room.  If none is, the optional WCCMSG
message is shown and the line stops.  If the room cannot be loaded the
clause passes.  Returns ACT_OK or ACT_STOP; *next is set to NULL when
the line stops.
*/
STATIC int
do_action_needmonster(             /* "needmonster": need a monster here   */
int usrnum,                        /*   user number                        */
struct player *plr,                /*   the player                         */
char *clause,                      /*   this clause of the action line     */
char **next)                       /*   in/out: rest of the action line    */
{
     int result;
     char *rest;
     char *arg;
     long number;                   /* monster number, then message number */
     struct room *room;
     struct actmon *mon;
     char found;
     int i;

     result=ACT_OK;
     rest=*next;
     arg=skpwht(skpwrd(clause));            /* always non-NULL (see price) */
     if (arg != NULL) {
          number=atol(arg);
          room=get_room_data(plr->room,plr->map);
          if (room != NULL) {
               /* look for an active monster of that kind in the room */
               found=FALSE;
               for (i=0 ; i < NROOMMONS ; i++) {
                    if (room->monsters[i] != 0L) {
                         mon=get_monster_data(room->monsters[i]);
                         if (mon != NULL && mon->knownnum == number) {
                              found=TRUE;
                         }
                    }
               }
               /* none here: show the optional message, stop the line */
               if (!found) {
                    arg=skpwht(skpwrd(arg));
                    if (arg != NULL) {
                         number=atol(arg);
                         show_action_message(number,usrnum,plr);
                    }
                    if (rest != NULL) {
                         rest[-1]=':';       /* put the cut separator back */
                    }
                    rest=NULL;
                    result=ACT_STOP;
               }
          }
     }
     *next=rest;
     return(result);
}

/*
Runs one action line of a text block: clauses separated by ':', each a
keyword followed by numbers, for example

     checkitem 123 45:takeitem 123:giveitem 456:text 789

which means "if the player carries item 123 (else show message 45), take
it, give item 456 and show text block 789".  Keywords are matched as
prefixes (sameto()), in the order of the if/else chain below.  Unknown
keywords are skipped.

Each clause is cut out of the line by replacing the ':' after it with a
'\0'.  When the clause is done the ':' is put back (at the bottom of the
loop, or by the clause itself when it stops the line), so the caller's
text is unchanged afterwards.  A clause stops the line by putting the
':' back and setting next to NULL.

Most clauses are conditions (class, race, minlevel, checkitem,
testability, ...): when one fails it shows its optional message (a WCCMSG
number after its arguments), stops the line and sets the result to
ACT_STOP.  Others are actions (giveitem, teleport, addexp, text, ...).
Items taken by "takeitem" are remembered, and when KID_GLOVES is on they
are given back if "price" or a later "takeitem" fails.

Called by the three text block runners at the end of this file.  Returns
the result of the last clause run: ACT_OK, ACT_STOP, or 0 for an empty
line, for a "random" clause whose block ran no line, or when the user
has no player record.
*/
char EXPORT
perform_matched_action(            /* run the clauses of an action line    */
int usrnum,                        /*   user number                        */
char *line)                        /*   the action line                    */
{
     char *next;
     char *clause;
     char *arg;
     long arg1;
     long arg2;
     long arg3;
     long arg4;
     struct player *plr;
     struct room *rm;
     struct spell *spell;
     struct item *item;
     int i;
     int charges;
     int j;
     char found;
     int result;
     int coin;
     long taken[MAXTAKEN];

     next=line;
     plr=get_player(usrnum);
     result=0;
     if (plr == NULL) {
          return(0);
     }
     /* nothing taken by "takeitem" yet */
     for (j=0 ; j < MAXTAKEN ; j++) {
          taken[j]=0L;
     }
     /*
     One pass per clause.  arg1..arg4 are the clause's numbers in order.
     Note that skpwht() never returns NULL, so every "arg != NULL" test
     below is always true and a missing number reads as 0.
     */
     while (next != NULL && *next != '\0') {
          /* cut the next clause out of the line */
          clause=next;
          next=strchr(next,':');
          if (next != NULL) {
               *next='\0';
               next++;
          }
          /*
          "price <copper> [message]": pay or stop.  When the player cannot
          pay and KID_GLOVES is on, the items this line has taken so far
          are given back (with 0 charges).
          */
          if (sameto("price",clause)) {
               result=do_action_price(usrnum,plr,clause,&next);
               if (result == ACT_STOP) {
                    for (j=0 ; j < MAXTAKEN ; j++) {
                         if (taken[j] != 0L && kidgloves) {
                              add_item_to_inventory(usrnum,taken[j],0,NULL);
                         }
                    }
               }
          }
          /* "cast <spell>": cast a spell for the player; stop if it fails */
          else if (sameto("cast",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                        /* spell number */
                    /* a private copy of the spell record, freed below */
                    spell=alloc_get_spell_data(arg1);
                    if (spell != NULL) {
                         /* cast with mode 1 (meaning in cast_no_target) */
                         if (!cast_no_target(spell,usrnum,1)) {
                              if (next != NULL) {
                                   next[-1]=':';
                              }
                              next=NULL;
                              result=ACT_STOP;
                         }
                         free_spell_data(&spell);
                    }
               }
          }
          /*
          "giveability <ability> <value>": give the player an ability (an
          ABL_ number).  If the player already has it, the value is raised
          to <value> when lower.  Otherwise it goes into the first free
          slot.  The line stops when every slot is taken.
          */
          else if (sameto("giveability",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                      /* ability number */
                    arg=skpwht(skpwrd(arg));
                    if (arg != NULL) {
                         arg2=atol(arg);                      /* its value */
                         /* already has it: raise the value if lower */
                         found=FALSE;
                         for (i=0 ; i < NABILITY ; i++) {
                              if (plr->abils[i] == arg1) {
                                   found=TRUE;
                                   /* Give Spell's value is a spell */
                                   /* number, not an amount: keep it */
                                   if (arg1 != ABL_GIVESPELL
                                    && plr->abilvals[i] < arg2) {
                                        plr->abilvals[i]=arg2;
                                   }
                              }
                         }
                         /* new: put it in the first free slot */
                         if (!found) {
                              for (i=0 ; !found && i < NABILITY ; i++) {
                                   if (plr->abils[i] == 0) {
                                        found=TRUE;
                                        plr->abils[i]=arg1;
                                        plr->abilvals[i]=arg2;
                                        /* Give Spell: also learn the */
                                        /* spell whose number is arg2 */
                                        if (arg1 == ABL_GIVESPELL) {
                                             add_spell_to_spellbook(usrnum,
                                                  arg2);
                                        }
                                   }
                              }
                         }
                         /* no free slot: stop the line */
                         if (!found) {
                              if (next != NULL) {
                                   next[-1]=':';
                              }
                              next=NULL;
                              result=ACT_STOP;
                         }
                    }
               }
          }
          /*
          "addability <ability> <amount>": add to an ability through
          add_user_ability(); stop the line when that fails (it refuses
          ABL_GIVESPELL, 25:1249).
          */
          else if (sameto("addability",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                      /* ability number */
                    arg=skpwht(skpwrd(arg));
                    if (arg != NULL) {
                         arg2=atol(arg);                  /* amount to add */
                         found=add_user_ability(plr,arg1,arg2);
                         if (!found) {
                              if (next != NULL) {
                                   next[-1]=':';
                              }
                              next=NULL;
                              result=ACT_STOP;
                         }
                    }
               }
          }
          /* "teleport..." (all forms): see do_action_teleport() */
          else if (sameto("teleport",clause)) {
               result=do_action_teleport(usrnum,plr,clause,&next);
          }
          /*
          "removeability <ability>": take an ability away (every slot
          that holds it).  For Give Spell the spell it gave is also
          removed from the spellbook.  Stop if the player did not have it.
          */
          else if (sameto("removeability",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                      /* ability number */
                    found=FALSE;
                    for (i=0 ; i < NABILITY ; i++) {
                         if (plr->abils[i] == arg1) {
                              found=TRUE;
                              if (arg1 == ABL_GIVESPELL) {
                                   purge_spell_from_spellbook(plr,
                                        plr->abilvals[i]);
                              }
                              plr->abils[i]=0;            /* free the slot */
                              plr->abilvals[i]=0;
                         }
                    }
                    if (!found) {
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /*
          "nomonsters [message]": stop the line, with the message, if any
          monster is in the room.  (sic) The loop also tests next, so when
          this is the last clause of the line (next already NULL) the
          room is never looked at and the clause always passes.  The test
          was evidently meant only to end the loop after the first hit.
          */
          else if (sameto("nomonsters",clause)) {
               result=ACT_OK;
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL) {
                    for (i=0 ; next != NULL && i < NROOMMONS ; i++) {
                         if (rm->monsters[i] != 0L) { /* a monster is here */
                              arg=skpwht(skpwrd(clause));
                              if (arg != NULL) {
                                   arg1=atol(arg);       /* message number */
                                   show_action_message(arg1,usrnum,plr);
                              }
                              if (next != NULL) {
                                   next[-1]=':';
                              }
                              next=NULL;
                              result=ACT_STOP;
                         }
                    }
               }
          }
          /* "monsters [message]": stop, with the message, if none is here */
          else if (sameto("monsters",clause)) {
               result=ACT_OK;
               rm=get_room_data(plr->room,plr->map);
               if (rm != NULL) {
                    found=FALSE;
                    for (i=0 ; i < NROOMMONS ; i++) {
                         if (rm->monsters[i] != 0L) { /* a monster is here */
                              found=TRUE;
                         }
                    }
                    if (!found) {
                         arg=skpwht(skpwrd(clause));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "needmonster <monster> [message]": see do_action_needmonster() */
          else if (sameto("needmonster",clause)) {
               result=do_action_needmonster(usrnum,plr,clause,&next);
          }
          /*
          "summon <monster>": bring a monster (known-monster number) into
          the player's room, with no level limits (0..0x7FFF) and no owner
          (-1); the last two flags (ally, force in the prototype) are both
          set.  Stop the line if no monster was created.
          */
          else if (sameto("summon",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                /* known-monster number */
                    if (generate_monster(plr->room,plr->map,0,arg1,0,0x7FFF,
                         -1,1,1) == 0L) {
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "message <message>": show a WCCMSG message to player and room */
          else if (sameto("message",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                      /* message number */
                    show_action_message(arg1,usrnum,plr);
               }
          }
          /*
          "takeitem <item> [message]": take an item from the player's
          inventory.  If the player does not carry it, the items taken so
          far by this line are given back (KID_GLOVES on), the message is
          shown and the line stops.  Otherwise the item is remembered in
          taken[] for such a refund.
          */
          else if (sameto("takeitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    if (!remove_item_from_inventory(usrnum,arg1,&charges,
                         NULL)) {
                         arg=skpwht(skpwrd(arg));      /* optional message */
                         /* refund what this line took (with 0 charges) */
                         for (j=0 ; j < MAXTAKEN ; j++) {
                              if (taken[j] != 0L && kidgloves) {
                                   add_item_to_inventory(usrnum,taken[j],0,
                                        NULL);
                              }
                         }
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
                    else {
                         /* remember it in the first free slot */
                         for (j=0 ; j < MAXTAKEN && taken[j] != 0L ; j++) {
                         }
                         /* (sic) taken[MAXTAKEN], one past the end of */
                         /* the array, is written when all are used    */
                         taken[j]=arg1;
                    }
               }
          }
          /* "addexp <amount>": give quest experience, without a message */
          else if (sameto("addexp",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                   /* experience points */
                    add_quest_exp(usrnum,arg1,0);
               }
          }
          /*
          "giveitem <item>": give the player an item with its usual
          charges (-2).  If the player cannot take it (too heavy, no free
          slot), the refusal text add_item_to_inventory() has prepared is
          thrown away, the item is put in the room instead, and the line
          stops (the result stays ACT_OK).
          */
          else if (sameto("giveitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    if (!add_item_to_inventory(usrnum,arg1,-2,NULL)) {
                         clrprf();                /* drop the refusal text */
                         item=get_item_data(arg1);
                         if (item != NULL) {
                              add_item_to_room(plr->room,plr->map,arg1,0,
                                   item->charges);              /* visible */
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                    }
               }
          }
          /*
          "hideitem <item>": hide a new copy of an item in the player's
          room, with its usual charges.  The line always stops after this
          clause, with the result left at ACT_OK (purpose unknown; it acts
          as an end of line).
          */
          else if (sameto("hideitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    item=get_item_data(arg1);
                    if (item != NULL) {
                         add_item_to_room(plr->room,plr->map,arg1,1,
                              item->charges);                    /* hidden */
                    }
                    if (next != NULL) {
                         next[-1]=':';
                    }
                    next=NULL;
               }
          }
          /*
          "checkability <ability> [<minimum>]": stop unless the player has
          the ability (from any source) with at least the given value.
          */
          else if (sameto("checkability",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atoi(arg);                      /* ability number */
                    if (!user_has_ability(arg1,usrnum,NULL)) {
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
                    else {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg2=atoi(arg);             /* minimum value */
                              if (get_user_ability_value(arg1,usrnum,NULL,0,
                                   NULL) < arg2) {
                                   if (next != NULL) {
                                        next[-1]=':';
                                   }
                                   next=NULL;
                                   result=ACT_STOP;
                              }
                         }
                    }
               }
          }
          /* "class <class>": stop unless the player is of that class */
          else if (sameto("class",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                        /* class number */
                    if (plr->class != (unsigned)arg1) {
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "race <race>": stop unless the player is of that race */
          else if (sameto("race",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* race number */
                    if (plr->race != (unsigned)arg1) {
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "goodaligned <limit> [message]": stop if evil points > limit */
          else if (sameto("goodaligned",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                    /* evil point limit */
                    if (plr->evil > arg1) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "evilaligned <limit> [message]": stop if evil points < limit */
          else if (sameto("evilaligned",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                    /* evil point limit */
                    if (plr->evil < arg1) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "minlevel <level> [message]": stop below that level */
          else if (sameto("minlevel",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                        /* lowest level */
                    if (plr->level < arg1) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "maxlevel <level> [message]": stop above that level */
          else if (sameto("maxlevel",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                       /* highest level */
                    if (plr->level > arg1) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /*
          "checkitem <item> [message]": stop, with the message, unless the
          player carries the item (inventory or key ring)
          */
          else if (sameto("checkitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    found=FALSE;
                    for (i=0 ; i < NINVITEMS ; i++) {         /* inventory */
                         if (plr->items[i] == arg1) {
                              found=TRUE;
                         }
                    }
                    if (!found) {
                         for (i=0 ; i < NKEYS ; i++) {         /* key ring */
                              if (plr->keys[i] == arg1) {
                                   found=TRUE;
                              }
                         }
                    }
                    if (!found) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /*
          "failitem <item> [message]": the opposite, stop with the message
          if the player carries the item
          */
          else if (sameto("failitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    found=FALSE;
                    for (i=0 ; i < NINVITEMS ; i++) {         /* inventory */
                         if (plr->items[i] == arg1) {
                              found=TRUE;
                         }
                    }
                    if (!found) {
                         for (i=0 ; i < NKEYS ; i++) {         /* key ring */
                              if (plr->keys[i] == arg1) {
                                   found=TRUE;
                              }
                         }
                    }
                    if (found) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "text <text block>": show a WCCTEXT text to the player */
          else if (sameto("text",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                   /* text block number */
#ifdef GCWINNT
                    display_LONG_text(arg1,NULL);
#else
                    display_long_text(arg1,NULL);
#endif
               }
          }
          /* "roomtext <text block>": show a text to the player's room */
          else if (sameto("roomtext",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                   /* text block number */
#ifdef GCWINNT
                    display_LONG_text_to_room(plr->room,plr->map,arg1,NULL);
#else
                    display_long_text_to_room(plr->room,plr->map,arg1,NULL);
#endif
               }
          }
          /*
          "roomitem <item> [message]": stop, with the message, unless the
          item lies in the room, visible or hidden (also when the room
          cannot be loaded)
          */
          else if (sameto("roomitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    found=FALSE;
                    rm=get_room_data(plr->room,plr->map);
                    if (rm != NULL) {
                         for (i=0 ; i < NROOMITEMS ; i++) {     /* visible */
                              if (rm->items[i] == arg1) {
                                   found=TRUE;
                              }
                         }
                         if (!found) {
                              for (i=0 ; i < NHIDITEMS ; i++) {  /* hidden */
                                   if (rm->hiditems[i] == arg1) {
                                        found=TRUE;
                                   }
                              }
                         }
                    }
                    if (!found) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /*
          "failroomitem <item> [message]": the opposite, stop with the
          message if the item lies in the room
          */
          else if (sameto("failroomitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    found=FALSE;
                    rm=get_room_data(plr->room,plr->map);
                    if (rm != NULL) {
                         for (i=0 ; i < NROOMITEMS ; i++) {     /* visible */
                              if (rm->items[i] == arg1) {
                                   found=TRUE;
                              }
                         }
                         if (!found) {
                              for (i=0 ; i < NHIDITEMS ; i++) {  /* hidden */
                                   if (rm->hiditems[i] == arg1) {
                                        found=TRUE;
                                   }
                              }
                         }
                    }
                    if (found) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /*
          "clearitem <item> [message]": remove the item from the room;
          stop, with the message, if it was not there
          */
          else if (sameto("clearitem",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* item number */
                    found=erase_item_from_room(plr->room,plr->map,arg1);
                    if (!found) {
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg1=atol(arg);            /* message number */
                              show_action_message(arg1,usrnum,plr);
                         }
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                         result=ACT_STOP;
                    }
               }
          }
          /* "addevil <points>": add (or, if negative, remove) evil points */
          else if (sameto("addevil",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atoi(arg);             /* points, may be negative */
                    plr->evil+=(int)arg1;
               }
          }
          /*
          "testability <ability> <maximum>": a player who has the ability
          passes only with a value of at most <maximum>.  A player without
          it is stopped when <maximum> is 0 or more, and passes when it is
          negative, so a negative maximum in effect means "must not have
          the ability".
          */
          else if (sameto("testability",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atoi(arg);                      /* ability number */
                    arg=skpwht(skpwrd(arg));
                    if (arg != NULL) {
                         arg2=atoi(arg);                  /* maximum value */
                         if (!user_has_ability(arg1,usrnum,NULL)) {
                              if (arg2 >= 0L) {
                                   if (next != NULL) {
                                        next[-1]=':';
                                   }
                                   next=NULL;
                                   result=ACT_STOP;
                              }
                         }
                         else {
                              if (get_user_ability_value(arg1,usrnum,NULL,0,
                                   NULL) > arg2) {
                                   if (next != NULL) {
                                        next[-1]=':';
                                   }
                                   next=NULL;
                                   result=ACT_STOP;
                              }
                         }
                    }
               }
          }
          /* "failability <ability> <message>": stop if the player has it */
          else if (sameto("failability",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atoi(arg);                      /* ability number */
                    arg=skpwht(skpwrd(arg));
                    if (arg != NULL) {
                         arg2=atoi(arg);                 /* message number */
                         if (user_has_ability(arg1,usrnum,NULL)) {
                              show_action_message(arg2,usrnum,plr);
                              if (next != NULL) {
                                   next[-1]=':';
                              }
                              next=NULL;
                              result=ACT_STOP;
                         }
                    }
               }
          }
          /*
          "remoteaction <room> <message> <action> <exit>": run an exit
          action in another room of the player's map, through the code
          that room exits use (run_room_exit_action(), with the WCCMSG
          message, the action number and the exit number), for example to
          open a door somewhere else (inferred).  The exit number must be
          0 to 10; rooms have exits 0 to 9 (NDIRS), and whether
          run_room_exit_action() guards against 10 was not checked.
          */
          else if (sameto("remoteaction",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                         /* room number */
                    arg=skpwht(skpwrd(arg));
                    if (arg != NULL) {
                         arg2=atol(arg);                 /* message number */
                         arg=skpwht(skpwrd(arg));
                         if (arg != NULL) {
                              arg3=atol(arg);             /* action number */
                              arg=skpwht(skpwrd(arg));
                              if (arg != NULL) {
                                   arg4=atoi(arg);          /* exit number */
                                   if (arg4 >= 0L && arg4 <= 10L) {
                                        rm=get_room_data(arg1,plr->map);
                                        if (rm != NULL) {
                                             run_room_exit_action(rm,arg2,
                                                  arg3,arg4);
                                        }
                                   }
                              }
                         }
                    }
               }
          }
          /*
          "random <text block>": run one line of a text block chosen by a
          percentage roll (perform_random_text_block()); stop this line
          if that line stopped
          */
          else if (sameto("random",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                   /* text block number */
                    result=perform_random_text_block(usrnum,arg1);
                    if (result == ACT_STOP) {
                         if (next != NULL) {
                              next[-1]=':';
                         }
                         next=NULL;
                    }
               }
          }
          /*
          "adddelay <ticks>": add to the player's command delay (the
          field is a byte, so the sum wraps above 255)
          */
          else if (sameto("adddelay",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    plr->delay+=atol(arg);
               }
          }
          /* "testskill" and "checkskill": see do_action_skill() */
          else if (sameto("testskill",clause)) {
               result=do_action_skill(usrnum,plr,clause,&next,0);
          }
          else if (sameto("checkskill",clause)) {
               result=do_action_skill(usrnum,plr,clause,&next,1);
          }
          /*
          "givecoins <amount> [R|P|G|S|C]": give the player coins of one
          kind (runic, platinum, gold, silver, copper; copper when the
          letter is missing or unknown)
          */
          else if (sameto("givecoins",clause)) {
               result=ACT_OK;
               arg=skpwht(skpwrd(clause));
               if (arg != NULL) {
                    arg1=atol(arg);                     /* number of coins */
                    arg=skpwht(skpwrd(arg));
                    /*
                    arg2 = coin kind, in check_currency()'s argument order
                    (0 runic .. 4 copper), the reverse of the CUR_ codes
                    */
                    arg2=4L;
                    if (arg != NULL) {
                         coin=toupper(*arg);                /* coin letter */
                         switch (coin) {
                         case 'R':
                              arg2=0L;
                              break;
                         case 'P':
                              arg2=1L;
                              break;
                         case 'G':
                              arg2=2L;
                              break;
                         case 'S':
                              arg2=3L;
                              break;
                         case 'C':
                         default:
                              arg2=4L;
                              break;
                         }
                    }
                    /* add the coins to the purse */
                    switch (arg2) {
                    case 0L:
                         plr->runic+=arg1;
                         break;
                    case 1L:
                         plr->platinum+=arg1;
                         break;
                    case 2L:
                         plr->gold+=arg1;
                         break;
                    case 3L:
                         plr->silver+=arg1;
                         break;
                    case 4L:
                         plr->copper+=arg1;
                         break;
                    }
               }
          }
          /*
          "test_tournament": stop unless tournament play is on (option
          TOURNAMENT_PLAY; value 2 is LJNLOG.C's TOURN_ON)
          */
          else if (sameto("test_tournament",clause)) {
               result=ACT_STOP;
               if (tournament == 2) {                          /* TOURN_ON */
                    result=ACT_OK;
               }
               if (result == ACT_STOP) {
                    if (next != NULL) {
                         next[-1]=':';
                    }
                    next=NULL;
               }
          }
          /* the last three: see their do_action_...() functions */
          else if (sameto("checkspell",clause)) {
               result=do_action_checkspell(usrnum,plr,clause,&next);
          }
          else if (sameto("flag",clause)) {
               result=do_action_flag(usrnum,plr,clause,&next);
          }
          else if (sameto("learnspell",clause)) {
               result=do_action_learnspell(usrnum,plr,clause,&next);
          }
          /* clause done and the line goes on: put the ':' back */
          if (next != NULL) {
               next[-1]=':';
          }
     }
     return(result);
}

/*
Runs a room's command text block (room.cmdtext, +0x5AB, which every
caller pushes): called when a player types a command, looks, buys or
uses something in a room that has one.  The block's lines have the form

     pattern:clause:clause...

where the pattern is a '|' list of wildcard patterns
(wildcard_match(), LJNMISC5), for example

     pull lever|yank *:checkitem 123 45:text 789

Each line whose pattern matches the player's input has its clauses run
by perform_matched_action(), until one line runs through with ACT_OK.
A text block may continue in further WCCTEXT records (part 1, 2, ...),
up to 50.  With SYSOP DEBUG on, each pattern test is shown to the user.

Called by execute_input() (18:094A, LJNPEND), by cmd_look() (19:15D8)
and cmd_buy() (19:2E26, 19:2EF0) in LJNCMDA, and by cmd_use() (23:048F,
LJNCMDB).  Returns 0 when no pattern matched, otherwise the result of
the last line run (ACT_OK, or ACT_STOP when every matching line
stopped).  The callers test it for non-zero (18:0951), evidently as
"the room handled this command" (inferred).
*/
char EXPORT
perform_special_command(           /* run the line that matches the input  */
int usrnum,                        /*   user number                        */
long textid)                       /*   text block number                  */
{
     char result;
     struct textblk *blk;
     char done;
     int seq;
     int count;
     char *line;
     char matched;
     char finished;
     char *colon;

     result=0;
     blk=allocate_text_block();
     done=0;
     seq=0;
     count=0;
     /* undo parsin()'s word splitting: input is one string again */
     rstrin();
     if (blk != NULL) {
          /*
          one record per pass: get_text_block() reads the first record at
          or after (textid, seq), so a record of another block means the
          end of this one
          */
          while (!done && count < 50 && get_text_block(textid,seq,blk)) {
               count++;
               if (blk->number == textid) {
                    /* first line: split the pattern off and test it */
                    line=blk->text;
                    matched=0;
                    finished=0;
                    colon=strchr(line,':');
                    if (colon != NULL) {
                         *colon='\0';
                         colon++;
                         if (uflags[usrnum].debug) {
                              prf(ANSI_CLRLINE);
                              prf("Checking for %s in %s\r",input,line);
                              tell_user(usrnum);
                         }
                         matched=wildcard_match(line,input);
                    }
                    else {
                         finished=1;
                    }
                    /* line by line through the record */
                    while (!finished) {
                         /* a match: run the clauses up to the line end */
                         if (matched) {
                              line=colon;
                              while (*colon != '\0' && *colon != '\n') {
                                   colon++;
                              }
                              if (*colon != '\0') {
                                   *colon='\0';
                              }
                              result=perform_matched_action(usrnum,line);
                              /* ran through: the command is done */
                              if (result == ACT_OK) {
                                   finished=1;
                                   done=1;
                                   continue;
                              }
                              /*
                              (sic) The line end is put back as '\n' even
                              when it was the record's '\0' (last line),
                              so the scan below can run past the end of
                              the text into whatever the record buffer
                              holds after it.
                              */
                              *colon='\n';
                              colon=line;
                         }
                         /* step to the start of the next line */
                         line=colon;
                         while (*line != '\0' && *line != '\n') {
                              line++;
                         }
                         if (*line != '\0') {
                              line++;
                         }
                         /* split its pattern off and test it */
                         colon=strchr(line,':');
                         if (colon != NULL && *colon != '\0') {
                              *colon='\0';
                              colon++;
                              if (uflags[usrnum].debug) {
                                   prf(ANSI_CLRLINE);
                                   prf("Checking for %s in %s\r",input,line);
                                   tell_user(usrnum);
                              }
                              matched=wildcard_match(line,input);
                         }
                         /* no more lines with a ':' in this record */
                         else {
                              matched=0;
                              finished=1;
                         }
                    }
                    seq++;
               }
               else {
                    done=1;
               }
          }
     }
     free_text_block(blk);
     return(result);
}

/*
Runs one line of a text block chosen at random, for the "random" clause.
The lines have the same form as a command block's, but the pattern is a
percentage:

     30:text 100
     60:text 101
     100:text 102

One number from 0 to 100 is rolled per call, and the first line whose
percentage is above the roll is run.  So the percentages work as
cumulative thresholds: above, a roll of 0-29 runs the first line, 30-59
the second and 60-99 the third, and a roll of 100 runs none, even with
a line of 100.  Records continue as in perform_special_command().  Returns the
chosen line's result from perform_matched_action(), or 0 if no line was
chosen.
*/
STATIC char
perform_random_text_block(         /* run a line chosen by a random roll   */
int usrnum,                        /*   user number                        */
long textid)                       /*   text block number                  */
{
     char result;
     struct textblk *blk;
     char done;
     int seq;
     int count;
     int roll;
     int chance;
     char *line;
     char matched;
     char finished;
     char *colon;

     result=0;
     blk=allocate_text_block();
     done=0;
     seq=0;
     count=0;
     roll=genrdn(0,100);                   /* one roll for the whole block */
     rstrin();
     if (blk != NULL) {
          /* one record per pass, as in perform_special_command() */
          while (!done && count < 50 && get_text_block(textid,seq,blk)) {
               count++;
               if (blk->number == textid) {
                    /* first line: read its percentage */
                    line=blk->text;
                    matched=0;
                    finished=0;
                    colon=strchr(line,':');
                    if (colon != NULL) {
                         *colon='\0';
                         colon++;
                         chance=(int)atol(line);      /* line's percentage */
                         if (roll < chance) {          /* roll is below it */
                              matched=1;
                         }
                    }
                    else {
                         finished=1;
                    }
                    while (!finished) {
                         /* chosen: run its clauses, and that is all */
                         if (matched) {
                              line=colon;
                              while (*colon != '\0' && *colon != '\n') {
                                   colon++;
                              }
                              if (*colon != '\0') {
                                   *colon='\0';
                              }
                              result=perform_matched_action(usrnum,line);
                              finished=1;
                              done=1;
                              continue;
                         }
                         /* step to the next line and read its percentage */
                         line=colon;
                         while (*line != '\0' && *line != '\n') {
                              line++;
                         }
                         if (*line != '\0') {
                              line++;
                         }
                         colon=strchr(line,':');
                         if (colon != NULL && *colon != '\0') {
                              *colon='\0';
                              colon++;
                              chance=(int)atol(line); /* line's percentage */
                              if (roll < chance) {     /* roll is below it */
                                   matched=1;
                              }
                         }
                         /* no more lines with a ':' in this record */
                         else {
                              matched=0;
                              finished=1;
                         }
                    }
                    seq++;
               }
               else {
                    done=1;
               }
          }
     }
     free_text_block(blk);
     return(result);
}

/*
Runs a text block as a script: every line is a list of clauses (no
pattern), run in turn by perform_matched_action() until a line runs
through with ACT_OK.  A record ends at the first line after which no ':'
follows anywhere in the text.  Records continue as in the command
runner above (at most 50).  With SYSOP DEBUG on, each line is shown to
the user with its number.

Used wherever the game runs a text block as an event: spells (13:309D,
13:7C68, 8:4F3E), death and suicide (2:6CF4, 30:0CAC), monster questions
(2:F4F1), room spells (33:02C1), sysop text blocks (25:1D68), and the
checkspell and testskill clauses above.  Returns the result of the last
line run (ACT_OK, ACT_STOP or 0); no caller uses it.
*/
char EXPORT
#ifdef GCWINNT
perform_text_block_as_special_command(  /* run a text block line by line        */
int usrnum,                        /*   user number                        */
long textid)                       /*   text block number                  */
#else
perform_text_block_as_special_co(  /* run a text block line by line        */
int usrnum,                        /*   user number                        */
long textid)                       /*   text block number                  */
#endif
{
     char result;
     struct textblk *blk;
     int seq;
     char finished;
     char done;
     char *line;
     char *next;
     int count;
     int lineno;

     result=0;
     blk=allocate_text_block();
     seq=0;
     done=0;
     count=0;
     lineno=1;
     if (blk != NULL) {
          /* one record per pass, as in perform_special_command() */
          while (!done && count < 50 && get_text_block(textid,seq,blk)) {
               finished=0;
               count++;
               if (blk->number == textid) {
                    next=blk->text;
                    while (!finished) {
                         /* cut out the next line */
                         line=next;
                         while (*next != '\0' && *next != '\n') {
                              next++;
                         }
                         if (*next != '\0') {
                              *next='\0';
                         }
                         /* debug: show the line and its number */
                         if (uflags[usrnum].debug) {
                              prf(ANSI_CLRLINE);
                              prf("Line %d:%s\r",lineno++,line);
                              tell_user(usrnum);
                         }
                         /* run it; a line that runs through ends it all */
                         result=perform_matched_action(usrnum,line);
                         if (result == ACT_OK) {
                              done=1;
                              break;
                         }
                         /*
                         (sic) The line end is put back as '\n' even when
                         it was the record's '\0' (last line), so the
                         scan below can run past the end of the text.
                         */
                         *next='\n';
                         /* step to the start of the next line */
                         line=next;
                         while (*line != '\0' && *line != '\n') {
                              line++;
                         }
                         if (*line != '\0') {
                              line++;
                         }
                         /* only a test: is there a ':' further on? */
                         next=strchr(line,':');
                         if (next != NULL && *next != '\0') {
                              next=line;
                         }
                         else {
                              finished=1;
                         }
                    }
                    seq++;
               }
               else {
                    done=1;
               }
          }
     }
     free_text_block(blk);
     return(result);
}
