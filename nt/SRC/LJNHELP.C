/***************************************************************************
 *                                                                         *
 *   LJNHELP.C                                                             *
 *                                                                         *
 *   MajorMUD online help (the HELP command, also "?").  The help texts    *
 *   live in the message file WCCMMHLP.MSG as pairs of messages: an even   *
 *   numbered "topic string" holding the words that select the topic and   *
 *   the odd numbered message after it holding the text.  help_text()      *
 *   shows the overview (HELP alone), lists every topic (HELP TOPICS),     *
 *   searches the pairs for the word the player typed, and adds a few      *
 *   topics that are built from live game data instead of fixed text:      *
 *   the experience table for the player's own race and class, and the     *
 *   class, race, currency exchange and social action lists (drawn by      *
 *   LJNDISP.C and LJNACTS.C).  It is called by the game's command parser  *
 *   (LJNCMDS.C) and by the main menu's help screens (LJNGAME.C).          *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"
#include "wccmmhlp.h"

#define HLPLINES      23           /* screen height given to page mode     */
#define HLPXOFF       (-19)        /* btuxnf() xoff: Ctrl-S (19) pauses;   */
                                   /*   the minus sign selects page mode   */
#define HLPMAXTOP     1000         /* most topic pairs searched; the list  */
                                   /*   normally ends far earlier at the   */
                                   /*   "Help ?" marker (HL1T9999)         */
#define HLPENDMARK    "Help ?"     /* words of the last topic, HL1T9999:   */
                                   /*   marks the end of the topic list    */
#define HLPWIDTH      79           /* widest topic list line, in columns   */
#define HLPLEVELS     10           /* levels shown in the experience table */
#define HLPLOWLVL     5            /* up to this level: table from level 1 */
#define HLPBELOW      4            /* above it: levels shown below his own */
#define HLPABOVE      5            /* above it: levels shown above his own */
#define HLPCLSARGS    3            /* words in "HELP EXP n" (n = class)    */

/* values of help_text()'s "found" variable */
#define HLPLOOKING    0            /* nothing shown yet, keep searching    */
#define HLPSHOWN      1            /* a help text or list has been shown   */
#define HLPNONE       2            /* end marker reached, no topic string  */
                                   /*   matched (built-ins still tried)    */

/*
LJNHELP has no variables of its own: its data segment (seg48) holds only
the string literals of help_text(), starting at seg48:0000.
*/

/*
The HELP command: shows the player a help screen.  It runs for "?" and
HEL[P] typed in the realm (handle_commands(), LJNCMDS.C) and from the main
menu's help screens (ljngame_sttrou(), LJNGAME.C: the help entry of the
menu, "H" which asks for the overview, and the class and race list
screens).  They pass what followed HELP, or NULL for the overview.  When
they pass a topic they have called rstrin() first, so topic is the whole
rest of the line, which can be several words ("combat tips"); at the
help sub-menu's prompt it is the whole line typed, since HELP need not be
typed there (the text of HL1B0 says so).

The help texts live in WCCMMHLP.MSG as pairs of messages: an even numbered
topic string (the words that select the topic, e.g. "Commands comands")
followed by the odd numbered help text.  The pairs start at HL1T1 and end
with the fixed topic string "Help ?" (HL1T9999), which the sysop may not
change.  Words are matched with ljnsame(): what the player typed may be an
abbreviation (a case-insensitive beginning) of the text starting at any
one of the words of the topic string.  The first pair that matches is
shown, in message file order.

What the player can ask for:
  * nothing: the overview screen (HL1B0);
  * TOPICS: the first word of every topic, laid out across the screen;
  * any word of a topic string: that topic's help text;
  * EXPERIENCE (also XP, EXP., EXPS): the experience needed for ten levels
    around his own, worked out for his race and class (below);
  * CLASSES, RACES, CONVERSION (EXCHANGE, RATES) and ACTIONS: lists built
    from the game's data files by other parts of the module.
A word found in a topic string and also matching a built-in topic shows
both: first the topic's text, then the live data.  The texts are written
for that (the text of EXPERIENCE ends "The following is a table of
experience for Your character:", and that of ACTIONS tells the player how
to switch actions on and off).  When no topic string matches and none of
the built-in topics either, the player gets "Sorry, no help is available
for that topic!".

HELP EXP n is meant to show the table for class number n (the code uses
class n when the command line has three words).  Because the callers
join the rest of the line into one string first, the topic typed is
"EXP n", which ljnsame() does not accept as a beginning of "exp." or of
"experience" (inferred from ljnsame() and the sameto() rule; not tried in
a running game), so this form probably never works.

Returns nothing.  Side effects: the channel is switched to page mode
(output pauses with "Hit any key to continue..."; execute_input() in
LJNPEND.C switches it back to the default before the next command), and
the help message file is the current message block while the text is
formatted; rstmbk() restores the caller's block at the end.
*/
void EXPORT
help_text(                         /* the HELP command                     */
char *topic)                       /*   topic typed, NULL for the overview */
{
     char found;                   /* HLPLOOKING, HLPSHOWN or HLPNONE      */
     int msgnum;                   /* topic string message being tested    */
     char *tstr;                   /* that topic string (stgopt() copy)    */
     char *cp;                     /* end of its first word                */
     int cnt;                      /* topic pairs looked at so far         */
     int col;                      /* screen column of the topic list      */
     struct player *plr;           /* the player asking                    */
     struct class *cls;            /* class used for the experience table  */
     struct race *rac;             /* his race                             */
     int first;                    /* first level of the experience table  */
     int last;                     /* last level of the experience table   */
     int level;                    /* level being shown                    */
     struct bigexp *needed;        /* experience to reach the next level   */

     found=HLPLOOKING;
     msgnum=HL1T1;                 /* first topic string; its text is +1   */
     /*
     Page mode for the help screens (GSBL btuxnf()): xon 0 lets any key
     resume after a pause, Ctrl-S (19) pauses at once, and the negative
     xoff selects page mode.  The kernel then counts the lines sent, takes
     the screen as HLPLINES lines high, and at each page break shows the
     message below and waits for a key, so a long help text cannot scroll
     off the player's screen.  (The GSBL guide's own example, a 24-line
     screen, breaks the page after 22 lines, so the library stops a couple
     of lines short of the number given.)
     */
     btuxnf(usrnum,0,HLPXOFF,HLPLINES,"Hit any key to continue...");
     /*
     The help texts are in WCCMMHLP.MSG, not in the game's own message
     file, so make that file the current one for prfmsg() and stgopt().
     The matching rstmbk() is at the very end.
     */
     setmbk(helpmb);
     if (topic == NULL) {
          /* HELP alone: the overview screen with the main topics */
          prfmsg(HL1B0);
          /*
          Send it: tell_user() (LJNTELL.C) delivers the text that prfmsg()
          and prf() have built up and empties the output buffer.  Every
          screen below ends the same way.
          */
          tell_user(usrnum);
     }
     else if (ljnsame(topic,"Topics")) {
          /*
          HELP TOPICS: list the first word of every topic string, as many
          as fit on an HLPWIDTH-column line, separated by ", ".  The list
          ends with the end marker "Help ?" itself, followed by a full
          stop.  ("\r" is the MajorBBS line break.)
          */
          prf(ANSI_NORMAL);         /* normal colours first (ANSI only)    */
          prf("The following help topics are currently available: \r");
          tell_user(usrnum);
          col=0;                    /* nothing on the current line yet     */
          /* walk the topic strings: HL1T1, the next pair, and so on */
          for (cnt=0 ; !found && cnt < HLPMAXTOP ; ) {
               cnt++;
               tstr=stgopt(msgnum);
               if (tstr != NULL && sameas(tstr,HLPENDMARK)) {
                    /* the end marker: last entry, with a full stop */
                    col++;          /* room for the full stop              */
                    col+=strlen(tstr);
                    if (col > HLPWIDTH) {
                         prf("\r");
                         col=0;
                    }
                    prf("%s.\r",tstr);
                    tell_user(usrnum);
                    found=HLPSHOWN; /* the list is complete: stop          */
               }
               else if (tstr != NULL) {
                    /* an ordinary topic: show only its first word */
                    col+=2;         /* the ", " that follows the word      */
                    cp=skpwrd(tstr);
                    if (cp != NULL) {
                         *cp='\0';  /* cut the string after the first word */
                    }
                    col+=strlen(tstr);
                    /* start a new line when this word would not fit */
                    if (col > HLPWIDTH) {
                         prf("\r");
                         col=0;
                         col+=2;
                         col+=strlen(tstr);
                    }
                    prf("%s, ",tstr);
                    tell_user(usrnum);
               }
               /* stgopt() gave us a copy of the message: free it */
               if (tstr != NULL) {
                    galfree(tstr);
               }
               msgnum+=2;          /* next pair: topic strings are even    */
          }
     }
     else {
          /*
          Search the topic strings for what the player typed (ljnsame()
          accepts the beginning of any word of the string, in any case).
          On a match show the help text, the message right after the topic
          string; %c in the texts stands for the say and yell characters.
          Reaching the end marker without a match remembers that nothing
          was found (HLPNONE); the built-in topics below still get their
          chance.  If the end marker were missing from the message file the
          walk would stop after HLPMAXTOP pairs with found still at
          HLPLOOKING, and the player would get no answer at all.  Unlike
          the TOPICS loop above this one does not test stgopt()'s result
          for NULL: ljnsame() tolerates it, galfree() and sameas() may
          not (inferred: stgopt() should never return NULL for a message
          that exists).
          */
          for (cnt=0 ; !found && cnt < HLPMAXTOP ; ) {
               cnt++;
               tstr=stgopt(msgnum);
               if (ljnsame(topic,tstr)) {
                    /* the help text is the message after its topic string */
                    prfmsg(msgnum+1,talkchar,yellchar);
                    prf("\r");
                    tell_user(usrnum);
                    found=HLPSHOWN;
               }
               /* the end marker comes last: nothing before it matched */
               if (sameas(tstr,HLPENDMARK) && !found) {
                    found=HLPNONE;
               }
               galfree(tstr);      /* free stgopt()'s copy                 */
               msgnum+=2;          /* next pair                            */
          }
          /*
          The built-in topics, built from the game's data.  They are tried
          whatever the search found: the fixed text of the topic (if it
          has one) has just been shown above them.
          */
          if (ljnsame(topic,"Experience xp exp. exps")) {
               /*
               HELP EXPERIENCE: a table of experience figures from the
               player's race and class experience percentages (the two
               are added).  Up to level HLPLOWLVL it covers levels 1 to
               HLPLEVELS; higher players get HLPBELOW levels below their
               own to HLPABOVE above.  Each row is labelled with the next
               level (level+1) and shows what the experience functions
               return for level.  LJNPRMPT.C uses the same call for its
               "experience needed for next level" prompt code, comparing
               the result with the player's total experience, so a row is
               the total experience needed to reach the labelled level.
               */
               plr=get_player(usrnum);
               if (plr != NULL) {
                    /*
                    HELP EXP <n>: the table for class number n instead.  The
                    number is not checked: atol() returns a long and only its
                    low word reaches get_class_data().  A number with no class
                    record gives no table (see the (sic) note below).
                    */
                    if (margc == HLPCLSARGS) {
                         cls=get_class_data((unsigned)atol(margv[2]));
                    }
                    else {
                         cls=get_class_data(plr->class);
                    }
                    rac=get_race_data(plr->race);
                    /* both records are needed for the percentages */
                    if (cls != NULL && rac != NULL) {
                         found=HLPSHOWN;
                         prf("\rLevel   Experience\r");
                         prf("-----   ----------\r");
                         /* low levels: from the start; others: a window */
                         first=1;
                         last=HLPLEVELS;
                         if (plr->level > HLPLOWLVL) {
                              first=plr->level-HLPBELOW;
                              last=plr->level+HLPABOVE;
                         }
                         for (level=first ; level <= last ; level++) {
                              /*
                              A sysop with a debug level set (SYSOP DEBUG,
                              anything but DBG_OFF) also sees the result of
                              calc_exp_needed(), the older calculation that
                              returns a 32-bit long, to compare it with the
                              line below ("older" is inferred from the names
                              and return types).
                              */
                              if (uflags[usrnum].debug != DBG_OFF) {
                                   prf("  %2d     %s\r",level+1,
                                       spr("%lu",calc_exp_needed(level,
                                           cls->exp+rac->exp)));
                              }
                              /*
                              The experience needed can pass 32 bits, so
                              it comes back split into billions and a
                              nine-digit remainder.  Print the billions
                              in front when there are any, with the
                              remainder padded to nine digits, otherwise
                              the remainder alone.
                              */
                              needed=new_calc_exp_needed(level,
                                                         cls->exp+rac->exp);
                              prf("  %2d     %s\r",level+1,
                                  needed->expbil != 0
                                  ? spr("%lu%09lu",needed->expbil,
                                        needed->exprem)
                                  : spr("%lu",needed->exprem));
                              tell_user(usrnum);
                         }
                    }
               }
               /*
               (sic) Only the last level's result is freed: the others
               leak, one 8-byte block per row.  When the player, his
               class or his race cannot be found, needed has never been
               set and an undefined pointer is passed to galfree().
               That needs a missing record, for example a class number
               with no WCCCLASS record; the original did not guard
               against it.
               */
               galfree(needed);
          }
          else if (ljnsame(topic,"classes")) {
               /*
               The class list (LJNDISP.C).  The argument 1 is its "brief"
               parameter: class names only, one per line, without the
               numbers the character creation menu shows.
               */
               display_class_list(1);
               found=HLPSHOWN;
          }
          else if (ljnsame(topic,"races")) {
               /* the race list, names only (LJNDISP.C) */
               display_race_list(1);
               found=HLPSHOWN;
          }
          else if (ljnsame(topic,"conversion exchange rates")) {
               /* what each coin is worth in the others (LJNDISP.C) */
               display_conversion_rates(usrnum);
               found=HLPSHOWN;
          }
          else if (ljnsame(topic,"actions")) {
               /* every social action the game knows (LJNACTS.C) */
               display_list_of_actions();
               found=HLPSHOWN;
          }
          /* no topic string and no built-in topic matched */
          if (found == HLPNONE) {
               prf("Sorry, no help is available for that topic!\r");
               tell_user(usrnum);
          }
     }
     /* back to the message file that was current when we were called */
     rstmbk();
}
