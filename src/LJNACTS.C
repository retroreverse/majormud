/***************************************************************************
 *                                                                         *
 *   LJNACTS.C                                                             *
 *                                                                         *
 *   MajorMUD social actions ("smile", "wave", "hug Bob", ...).  The       *
 *   actions are records of the WCCACTS Btrieve file (struct action):      *
 *   a verb, up to eleven message texts and a mask of what the verb may    *
 *   be aimed at (nothing, a player, a monster, an item carried or an      *
 *   item on the floor).  At start-up init__wccmmud() calls                *
 *   initialize_ljngame_actions() to read every verb into a small table    *
 *   in memory.  When a player types a line that no regular command,       *
 *   exit, room text or spell has claimed, the input handler               *
 *   (execute_input() in LJNPEND) offers it to handle_ljn_actions().       *
 *   That looks the first word up with find_mud_action(), resolves the     *
 *   target with find_action_target() (LJNFIND), and sends the action's    *
 *   texts to the player, the target and the rest of the room.  The        *
 *   ACTION command (LJNCMDS) and the help system (LJNHELP) list the       *
 *   verbs with display_list_of_actions().                                 *
 *                                                                         *
 ***************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Which of an action's eleven texts (struct action texts[]) is used where.
"Self" texts are shown to the player doing the action, "target" texts to
the player it is aimed at and "room" texts to everyone else in the room.
Every record of the shipped WCCACTS file uses this order; for "hug" they
are, for example, "You hug %s close!" (USERSELF), "%s hugs you close!"
(USERTARGET) and "%s hugs %s close!" (USERROOM).
*/
#define TXT_SOLOSELF    0          /* no target: to the player             */
#define TXT_SOLOROOM    1          /* no target: to the room               */
#define TXT_USERSELF    2          /* at a player: to the player           */
#define TXT_USERTARGET  3          /* at a player: to that player          */
#define TXT_USERROOM    4          /* at a player: to the room             */
#define TXT_MONSELF     5          /* at a monster: to the player          */
#define TXT_MONROOM     6          /* at a monster: to the room            */
#define TXT_INVSELF     7          /* at an item carried: to the player    */
#define TXT_INVROOM     8          /* at an item carried: to the room      */
#define TXT_FLOORSELF   9          /* at an item on the floor: to player   */
#define TXT_FLOORROOM  10          /* at an item on the floor: to the room */

/*
What find_action_target() (LJNFIND) is asked to search.  These are its
own flag bits, a different set of values from the AT_xxx bits of an
action's target mask (MAJORMUD.H); handle_ljn_actions() turns one into
the other.  LJNFIND knows more flags than are listed here (spells, worn
and unworn items, food and so on); this file never asks for those.
*/
#define SRCH_MONSTERS  0x0001      /* monsters in the room                 */
#define SRCH_USERS     0x0002      /* players                              */
#define SRCH_INVENTORY 0x0004      /* the player's inventory               */
#define SRCH_FLOOR     0x0010      /* items on the room floor              */
#define SRCH_BIT20     0xF017      /* wanted by target bit 0x20: all four  */
                                   /*   of the above plus the bits 0xF000, */
                                   /*   which the search never tests (so   */
                                   /*   they change nothing); why the      */
                                   /*   original sets them is unknown      */

/* What find_action_target() found (its *type result).                    */
#define FTT_NONE       0x00        /* nothing matched the name             */
#define FTT_USER       0x01        /* a player (the id is a channel)       */
#define FTT_MONSTER    0x02        /* an active monster                    */
#define FTT_FLOOR      0x04        /* an item on the room floor            */
#define FTT_INVENTORY  0x08        /* an item the player carries           */
#define FTT_SPELL      0x10        /* a spell in the player's spell book   */
#define FTT_MULTIPLE   0x20        /* added when more than one matched     */

/* Other numbers used below.                                              */
#define AT_BIT20       0x20        /* action.targets bit with no name in   */
                                   /*   MAJORMUD.H: meaning unknown (maybe */
                                   /*   the editor's "Board Specific")     */
#define LISTWIDTH      79          /* screen width the verb list wraps at  */
#define NO_CHANNEL     -1          /* "nobody" for a tell_room() exclusion */

/*
The file's own data segment (seg60, 0x2A bytes) holds three variables,
none of them initialised and none used by any other file, followed by
the string literals from seg60:000A on ("%s " is the first).
*/

#ifdef GCWINNT
static struct actindex *actlist=NULL; /* ds60:0000 verbs in memory, nactions  */
#else
static struct actindex *actlist;   /* ds60:0000 verbs in memory, nactions  */
#endif
                                   /*   entries of 32 bytes, from WCCACTS  */
#ifdef GCWINNT
static int nactions=0;             /* ds60:0004 records counted in WCCACTS */
static struct action *actbuf=NULL; /* ds60:0006 record of the action being */
#else
static int nactions;               /* ds60:0004 records counted in WCCACTS */
static struct action *actbuf;      /* ds60:0006 record of the action being */
#endif
                                   /*   performed (one struct action)      */

/*
Reads the social actions into memory at start-up (init__wccmmud() calls
it once, after the WCCACTS file has been opened).  It counts the records
of the file, allocates one 32-byte struct actindex per record, and copies
each action's verb (with any white space taken out, so a verb entered as
"high five" would become "highfive") and its target mask into the table.
The texts are not kept: they are read from the file when an action is
performed.  It also allocates actbuf, the buffer that find_mud_action()
later reads a whole action record into.

Side effects: sets the three variables above and uses the WCCACTS file's
position while it runs.  The table is built once; changes made to the
file afterwards do not reach it until the module is started again
*(inferred: nothing else in this file rebuilds it)*.
*/
void EXPORT
initialize_ljngame_actions(void)   /* load the action verbs from WCCACTS   */
{
     struct action *act;
     int i;
#ifndef GCWINNT

#endif
     /* one record buffer, used each time a player performs an action */
     actbuf=(struct action *)alczer(sizeof(struct action));
     /* make WCCACTS the current Btrieve file for the calls below */
#ifdef GCWINNT
     dfaSetBlk(actbb);
#else
     setbtv(actbb);
#endif
     /* first pass: count the records by stepping through the file */
#ifdef GCWINNT
     if (dfaStepLO(NULL)) {
          nactions++;
          while (dfaStepNX(NULL)) {
#else
     if (slobtv(NULL)) {
          do {
#endif
               nactions++;
#ifdef GCWINNT
          }
#else
          } while (snxbtv(NULL));
#endif
     }
#ifdef GCWINNT
     /*
     (sic) When the file is empty the function returns without the
     dfaRstBlk() that matches the dfaSetBlk() above, so one entry of the
     kernel's Btrieve file stack (ten deep) stays used.  This happens
     once, at start-up, and only with an empty action file.
     */
     if (nactions == 0) {
          return;
     }
     /* the table: a zeroed 32-byte entry for every record */
     actlist=(struct actindex *)alczer(nactions*sizeof(struct actindex));
     /* second pass: copy each verb and target mask into the table */
     for (i=0 ; i < nactions ; i++) {
          /*
          Read the first record, then the next one each time round.
          If the file has fewer records than counted, stop early (the
          entries not reached stay empty).
          (The empty branch is how the original was written: the
          shorter "if (!dfaStepLO(NULL)) break;" compiles to a different
          jump.)
          */
          if (i == 0) {
               if (dfaStepLO(NULL)) {
                    act=(struct action *)actbb->data;
                    strcpy(actlist[i].name,act->name);
                    rmvwht(actlist[i].name);
                    actlist[i].targets=act->targets;
#else
     /*
     (sic) When the file is empty the function returns without the
     rstbtv() that matches the setbtv() above, so one entry of the
     kernel's Btrieve file stack (ten deep) stays used.  This happens
     once, at start-up, and only with an empty action file.
     */
     if (nactions != 0) {
          /* the table: a zeroed 32-byte entry for every record */
          actlist=(struct actindex *)alczer(nactions*sizeof(struct actindex));
          /* second pass: copy each verb and target mask into the table */
          for (i=0 ; i < nactions ; i++) {
               /*
               Read the first record, then the next one each time round.
               If the file has fewer records than counted, stop early (the
               entries not reached stay empty).
               (The empty branch is how the original was written: the
               shorter "if (!slobtv(NULL)) break;" compiles to a different
               jump.)
               */
               if (i == 0) {
                    if (slobtv(NULL)) {
                         /* got the first record */
                    }
                    else {
                         break;
                    }
#endif
               }
               else {
#ifdef GCWINNT
                    dfaRstBlk();
                    return;
#else
                    if (!snxbtv(NULL)) {
                         break;
                    }
#endif
               }
#ifndef GCWINNT
               /* the record just read is in the file's data buffer */
               act=(struct action *)actbb->data;
               /* the verb, with spaces removed so it is one typed word */
               strcpy(actlist[i].name,act->name);
               rmvwht(actlist[i].name);
               /* what the verb may be aimed at (AT_xxx) */
               actlist[i].targets=act->targets;
#endif
          }
#ifdef GCWINNT
          else {
               if (dfaStepNX(NULL)) {
                    act=(struct action *)actbb->data;
                    strcpy(actlist[i].name,act->name);
                    rmvwht(actlist[i].name);
                    actlist[i].targets=act->targets;
               }
               else {
                    dfaRstBlk();
                    return;
               }
          }
#else
          /* give the Btrieve file back (see the (sic) note above) */
          rstbtv();
#endif
     }
#ifdef GCWINNT
     /* give the Btrieve file back (see the (sic) note above) */
     dfaRstBlk();
#endif
}

/*
Lists every social action verb on one word-wrapped line.  The ACTION
command ("ACTION" or "ACTION LIST", in handle_commands() of LJNCMDS) and
the help topic "actions" (LJNHELP) call it.  The kernel's btutsw() is
told to wrap the player's output at 79 columns, so the long list breaks
between words; the verbs are queued with prf(), sent with tell_user(),
and wrapping is turned off again.  No prompt is added here (after the
ACTION command, handle_commands() and execute_input() add it).
*/
void EXPORT
display_list_of_actions(void)      /* show the verbs of all actions        */
{
     int i;

     btutsw(usrnum,LISTWIDTH);     /* word-wrap this output at 79 columns  */
     /* every verb in the table, each followed by a space */
     for (i=0 ; i < nactions ; i++) {
          prf("%s ",actlist[i].name);
     }
     prf("\r");                    /* end the line                         */
     tell_user(usrnum);            /* send it to the player now            */
     btutsw(usrnum,0);             /* back to no wrapping                  */
}

/*
Looks up the word a player typed in the table of action verbs (case is
ignored; the whole verb must be typed, there are no abbreviations).  When
it is a verb, the action's full WCCACTS record is read into act, using
the verb as the key of the file, and the action's target mask (AT_xxx)
is returned.  Returns 0 when the word is not a verb, or when no record
of that name could be read (the search then goes on with the rest of the
table).  A verb whose mask is 0 also returns 0, which callers read as
"not an action".  Called only by handle_ljn_actions().

Note that the record is looked up under the verb as stored in the table,
which has had its white space removed (see initialize_ljngame_actions()).
A record whose name contained a space would therefore never be found;
the shipped file has no such verb *(inferred from the code and the data
file)*.  The Btrieve file is made current only for the duration of the
read and handed back before returning.
*/
int EXPORT
find_mud_action(                   /* is this word a social action verb?   */
char *word,                        /*   the word the player typed          */
struct action *act)                /*   receives the action's record       */
{
     int i;

     for (i=0 ; i < nactions ; i++) {
          /* compare the typed word with this verb, ignoring case */
          if (sameas(word,actlist[i].name)) {
               /* found the verb: fetch the whole record by its name */
#ifdef GCWINNT
               dfaSetBlk(actbb);
#else
               setbtv(actbb);
#endif
               /* (the verb is Btrieve key number 0 of WCCACTS) */
#ifdef GCWINNT
               if (dfaAcqEQ(act,actlist[i].name,0)) {
#else
               if (acqbtv(act,actlist[i].name,0)) {
#endif
                    /* record read: give the file back, return the mask */
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
                    return(actlist[i].targets);
               }
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
          }
     }
     /* no such verb */
     return(0);
}

/*
Performs a social action, if the line the player typed starts with an
action verb.  execute_input() in LJNPEND offers it every line that nothing
else has claimed: the regular commands, the room's exits and own words,
spell names and the muted and profanity checks have all let the line pass,
and only speech comes after.  Returns 1 when the line was handled as an
action (everything the players should see has been sent), 0 when it was
not; the line is then treated as it would have been had this function not
run (it may end up spoken to the room).  Nothing has been shown to anybody
in that case.

By the time this runs execute_input() has called rstrin(), which puts the
spaces back into the line.  margv[0] therefore points at the whole line
and margv[1] at everything after the verb, not at single words.

A verb alone ("smile") shows the action's two untargeted texts.  A verb
followed by a name ("smile bob") looks the name up among the things the
action allows: a player (the player's own name counts too), a monster
in the room, an item carried or an item on the floor.  Each form sends
one text to the player, one to the room and, for a player target, one
to that player.  Doing an action reveals a hidden or sneaking player.
Players who turned actions off with ACTION OFF (PS_NOACTIONS) cannot
perform any.  An action aimed at somebody who is hidden or sneaking, at a
name that matches several things, or at a kind of thing the verb does not
allow, is not performed.

How a text is built: the action's text is a template.  substitute_string()
first fills in the %-codes that need the player (%p his/her, %i first
name, %t the target's name, ...; the shipped file only uses %p), then
spr() fills each plain %s with a name, in the order each text expects:

     USERSELF   target            USERTARGET  the player
     USERROOM   player, target    MONSELF     monster
     MONROOM    player, monster   INVSELF     item
     INVROOM    player, his/her, item
     FLOORSELF  item              FLOORROOM   player, item
     SOLOROOM   player, his/her   SOLOSELF    (no spr(); %s is not filled)

Every spr() call ends with an extra "" so that a %s too many prints
nothing *(inferred)*.  The finished line goes into recbuf (the module's
scratch record buffer).  ANSI_CLRLINE in front of a message erases whatever
the listener was typing, so that the message starts on a clean line.
Every message ends with the listener's prompt (prf_prompt()), and
tell_room() sends the room's line to everyone else in the room (except the
player and, for a player target, that player) in the COL_ACTION colour of
each listener.  Players who cannot see (ST_BLIND) do not get the room line.

(sic) The kernel allows an spr() result of only 120 bytes; nothing here
checks that the text, up to 79 characters, plus the names stays within it.
The texts come from the sysop's WCCACTS file, not from other players.
*/
int EXPORT
handle_ljn_actions(void)           /* perform a social action, if typed    */
{
     long tgtid;                   /* id of the thing the name matched     */
     int tgttype;                  /* what kind of thing it is (FTT_)      */
     int extra;                    /* filled by the search, not used here  */
     int count;                    /* filled by the search, not used here  */
     int allowed;                  /* the action's target mask (AT_)       */
     struct player *plr;           /* the player doing the action          */
     struct player *tplr;          /* the player it is aimed at            */
     struct actmon *mon;           /* the monster it is aimed at           */
     struct item *itm;             /* the item it is aimed at              */
     char *cp;                     /* end of the first word of the input   */
     char savech;                  /* character cut off at cp              */

     plr=get_player(usrnum);
     /* nothing typed, no character, or actions turned off: not ours */
#ifdef GCWINNT
     if (margc == 0 || plr == NULL || (plr->settings&PS_NOACTIONS)) {
#else
     if (margc == 0) {
          return(0);
     }
     if (plr == NULL) {
          return(0);
     }
     if (plr->settings&PS_NOACTIONS) {
#endif
          return(0);
     }
     /*
     Look the first word up as a verb, reading its record into actbuf.
     The line is cut after the first word for the lookup and the cut
     character (the space) is put back afterwards, because margv[0] runs
     on to the end of the line (see above).
     */
     cp=skpwrd(margv[0]);
     if (cp != NULL) {
          savech=*cp;
          *cp='\0';
     }
     allowed=find_mud_action(margv[0],actbuf);
     if (cp != NULL) {
          *cp=savech;
     }
     if (margc >= 2) {
          /*
          A name follows the verb.  Turn the action's target mask into
          the search flags of find_action_target() (the two use
          different bit values) and look the name up in the room.  When
          the first word was not a verb, allowed is 0, the search is
          asked for nothing, finds nothing and the line is refused below.
          */
          tgtid=find_action_target(plr->room,plr->map,margv[1],&tgttype,
               &extra,&count,((allowed&AT_USER) ? SRCH_USERS : 0)
                    |((allowed&AT_MONSTER) ? SRCH_MONSTERS : 0)
                    |((allowed&AT_INVENTORY) ? SRCH_INVENTORY : 0)
                    |((allowed&AT_FLOOR) ? SRCH_FLOOR : 0)
                    |((allowed&AT_BIT20) ? SRCH_BIT20 : 0));
          /*
          Drop the "which one did you mean?" list the search built.
          (1 = discard it; the player is not told, the line simply is
          not an action.)
          */
          terminate_multiple_matches(1);
          /* the name matched several things: no action */
          if (tgttype&FTT_MULTIPLE) {
               return(0);
          }
          /* what did the name match?  each kind has its own texts */
          switch (tgttype) {
          case FTT_NONE:
               /*
               No match: the player may have named himself.  (The player
               search of find_action_target() does not leave the searcher
               out, so this is rarely reached *(inferred)*.)
               */
               if (!(allowed&AT_USER)) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               if (!h_ljnsame(margv[1],plr->firstname)) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               /* the target is the player himself */
               tgtid=usrnum;
               goto atuser;
          case FTT_USER:
#ifndef GCWINNT
               /* the verb must allow a player as its target */
#endif
               if (!(allowed&AT_USER)) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
atuser:
#ifdef GCWINNT

#endif
               /* (also entered from the "named himself" case above) */
               tplr=get_player((int)tgtid);
               if (tplr == NULL) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               /* another player who is hidden or sneaking can't be seen */
               if (usrnum != tgtid) {
                    if (tplr->hidden) {
#ifdef GCWINNT
                         break;
#else
                         return(0);
#endif
                    }
                    if (tplr->status&ST_SNEAKING) {
#ifdef GCWINNT
                         break;
#else
                         return(0);
#endif
                    }
               }
               /* acting gives the player away */
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
               /*
               To the player: "You hug Bob close!"  The line starts with
               the COL_ACTION colour code from the player's own palette
               and ends with \r (the MajorBBS end of line).  tgtid is a
               long because find_action_target() returns a long id; the
               player calls below take it as a channel number, an int.
               */
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_USERSELF],
                    plr,usrnum,tplr->firstname),tplr->firstname,""));
               prf(clrtbl[COL_ACTION][plr->palette]);
               prf("%s\r",recbuf);
               prf_prompt(usrnum);
               tell_user(usrnum);
               /*
               To the target, on a fresh line: "Alice hugs you close!"
               (sic) When a player names himself this line is also sent
               to him, after the one above.
               */
               strcpy(recbuf,spr(substitute_string(
                    actbuf->texts[TXT_USERTARGET],plr,usrnum,tplr->firstname),
                    plr->firstname,""));
               prf(ANSI_CLRLINE);
               prf(clrtbl[COL_ACTION][tplr->palette]);
               prf("%s\r",recbuf);
               prf_prompt((int)tgtid);
               tell_user((int)tgtid);
               /*
               To everyone else in the room: "Alice hugs Bob close!"
               Both the player and the target are left out.
               */
               prf(ANSI_CLRLINE);
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_USERROOM],
                    plr,usrnum,tplr->firstname),
                    plr->firstname,tplr->firstname,""));
               prf("%s\r",recbuf);
               tell_room(plr->map,plr->room,usrnum,(int)tgtid,TRN_ALWAYS,
                    TRB_SIGHT,TELL_PROMPT,COL_ACTION);
               return(1);
          case FTT_MONSTER:
               /* the verb must allow a monster as its target */
               if (!(allowed&AT_MONSTER)) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               mon=get_monster_data((int)tgtid);
               if (mon == NULL) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               /* acting gives the player away */
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
               /* to the player: "You hug %s!" in the hug record */
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_MONSELF],
                    plr,usrnum,mon->name),mon->name,""));
               prf(clrtbl[COL_ACTION][plr->palette]);
               prf("%s\r",recbuf);
               prf_prompt(usrnum);
               tell_user(usrnum);
               /* to the room, on a fresh line: "%s hugs %s close!" (hug) */
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_MONROOM],
                    plr,usrnum,mon->name),plr->firstname,mon->name,""));
               prf(ANSI_CLRLINE);
               prf("%s\r",recbuf);
               tell_room(plr->map,plr->room,usrnum,NO_CHANNEL,TRN_ALWAYS,
                    TRB_SIGHT,TELL_PROMPT,COL_ACTION);
               return(1);
          case FTT_FLOOR:
               /* the verb must allow an item on the floor as its target */
               if (!(allowed&AT_FLOOR)) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               itm=get_item_data(tgtid);
               if (itm == NULL) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               /* acting gives the player away */
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
               /* to the player: "You hug the chair!" (hug) */
               strcpy(recbuf,spr(substitute_string(
                    actbuf->texts[TXT_FLOORSELF],plr,usrnum,itm->name),
                    itm->name,""));
               prf(clrtbl[COL_ACTION][plr->palette]);
               prf("%s\r",recbuf);
               prf_prompt(usrnum);
               tell_user(usrnum);
               /* to the room, on a fresh line: "Alice hugs the chair!" */
               strcpy(recbuf,spr(substitute_string(
                    actbuf->texts[TXT_FLOORROOM],plr,usrnum,itm->name),
                    plr->firstname,itm->name,""));
               prf(ANSI_CLRLINE);
               prf("%s\r",recbuf);
               tell_room(plr->map,plr->room,usrnum,NO_CHANNEL,TRN_ALWAYS,
                    TRB_SIGHT,TELL_PROMPT,COL_ACTION);
               return(1);
          case FTT_INVENTORY:
               /* the verb must allow a carried item as its target */
               if (!(allowed&AT_INVENTORY)) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               itm=get_item_data(tgtid);
               if (itm == NULL) {
#ifdef GCWINNT
                    break;
#else
                    return(0);
#endif
               }
               /* acting gives the player away */
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
               /* to the player: "You hug your sword!" (hug) */
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_INVSELF],
                    plr,usrnum,itm->name),itm->name,""));
               prf(clrtbl[COL_ACTION][plr->palette]);
               prf("%s\r",recbuf);
               prf_prompt(usrnum);
               tell_user(usrnum);
               /* to the room, on a fresh line: "Alice hugs her sword!" */
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_INVROOM],
                    plr,usrnum,itm->name),
                    plr->firstname,get_possessive_pronoun(usrnum),itm->name,
                    ""));
               prf(ANSI_CLRLINE);
               prf("%s\r",recbuf);
               tell_room(plr->map,plr->room,usrnum,NO_CHANNEL,TRN_ALWAYS,
                    TRB_SIGHT,TELL_PROMPT,COL_ACTION);
               return(1);
          case FTT_SPELL:
#ifdef GCWINNT
               break;
#else
               /*
               Spells are never action targets (the search is not asked
               for them, so this should not happen).  The case is listed
               because the original's switch had an entry for it.
               */
               return(0);
#endif
          }
     }
     else {
          /* the verb alone: only for actions that need no target */
#ifdef GCWINNT
          if (allowed&AT_SINGLE) {
               /* acting gives the player away */
               plr->hidden=0;
               plr->status&=~ST_SNEAKING;
               /*
               To the player ("You pucker up looking for a kiss." in the kiss
               record).  This text is not run through spr(), so it should not
               contain %s.
               */
               prf(clrtbl[COL_ACTION][plr->palette]);
               prf("%s\r",substitute_string(actbuf->texts[TXT_SOLOSELF],plr,usrnum,
                    NULL));
               prf_prompt(usrnum);
               tell_user(usrnum);
               /* to the room, on a fresh line ("%s is puckering up, looking...") */
               prf(ANSI_CLRLINE);
               strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_SOLOROOM],plr,
                    usrnum,NULL),plr->firstname,get_possessive_pronoun(usrnum),""));
               prf("%s\r",recbuf);
               tell_room(plr->map,plr->room,usrnum,NO_CHANNEL,TRN_ALWAYS,TRB_SIGHT,
                    TELL_PROMPT,COL_ACTION);
               return(1);
#else
          if (!(allowed&AT_SINGLE)) {
               return(0);
#endif
          }
#ifndef GCWINNT
          /* acting gives the player away */
          plr->hidden=0;
          plr->status&=~ST_SNEAKING;
          /*
          To the player ("You pucker up looking for a kiss." in the kiss
          record).  This text is not run through spr(), so it should not
          contain %s.
          */
          prf(clrtbl[COL_ACTION][plr->palette]);
          prf("%s\r",substitute_string(actbuf->texts[TXT_SOLOSELF],plr,usrnum,
               NULL));
          prf_prompt(usrnum);
          tell_user(usrnum);
          /* to the room, on a fresh line ("%s is puckering up, looking...") */
          prf(ANSI_CLRLINE);
          strcpy(recbuf,spr(substitute_string(actbuf->texts[TXT_SOLOROOM],plr,
               usrnum,NULL),plr->firstname,get_possessive_pronoun(usrnum),""));
          prf("%s\r",recbuf);
          tell_room(plr->map,plr->room,usrnum,NO_CHANNEL,TRN_ALWAYS,TRB_SIGHT,
               TELL_PROMPT,COL_ACTION);
          return(1);
#endif
     }
     /* a result of the search that no case above handles: not an action */
     return(0);
}
