/***************************************************************************
 *                                                                         *
 *   LJNPRMPT.C                                                            *
 *                                                                         *
 *   Menus, prompts and experience arithmetic.  prf_menu() shows the main  *
 *   menu a player sees outside the realm: the fixed MENUTEXT list plus    *
 *   the lines that depend on the player and the system (race change,      *
 *   add-on entries, sysop entry, tournament notice).  prf_prompt() prints *
 *   the in-game prompt that follows almost every message a player gets:   *
 *   ">", the short "[HP=..]:" line, the full line with mana or kai, or a  *
 *   custom stat line that the player wrote with percent codes, which      *
 *   substitute_string() expands (the social actions of LJNACTS use the    *
 *   same expander).  get_hp_colour() colours the hit points by how hurt   *
 *   the character is.                                                     *
 *                                                                         *
 *   deposit_gangleaders_account() pays a gang shop's takings into the     *
 *   gang leader's bank account.  new_calc_exp_needed() works out the      *
 *   experience a level needs as a pair of numbers (billions and the       *
 *   rest): the 1.11 experience system, which lets totals go past the      *
 *   4,294,967,295 that a single long can hold.  restructure_experience()  *
 *   converts a character's old single-number experience to that pair.     *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"
#include "wcctext.h"

#define SUBSTMAX  196              /* stop expanding after this many chars */
#define BILLION   1000000000L      /* unit of the "billions" half of exp   */
#define NEXPSTEPS 26               /* levels with their own growth factor  */
#define EXPEND15  54               /* steps 26-53 grow by 15% a step       */
#define EXPEND9   57               /* steps 54-56 by 9%, from 57 on by 8%  */
#define EXPFACT15 115              /* growth factor 115/100: +15%          */
#define EXPFACT9  109              /* growth factor 109/100: +9%           */
#define EXPFACT8  108              /* growth factor 108/100: +8%           */
#define EXPFACTDEN 100             /* denominator of the fixed factors     */
#define GANGBANK  8L               /* bank (shop number) of gang deposits  */
#define TOURN_ON  2                /* tournament: TOURNAMENT_PLAY=on, and  */
                                   /*   add-on 15 is active (LJNLOG)       */

/*
The file's own data (data segment seg71) has no file-scope variables.
It holds, in this order:

     0000-00DB  substitute_string()'s static output buffer (220 bytes)
     00DC-010D  substitute_string()'s static piece buffer (50 bytes)
     010E-018D  the initial values of new_calc_exp_needed()'s local
                growth table (an automatic array that SCOPY@ copies
                onto the stack at 29:0C72)
     018E-      the string literals

The two buffers must be function statics, not file-scope variables:
BC 4.52 emits a function's static variables and its automatic-array
initialisers into the data segment as it compiles the function, but
holds file-scope uninitialised variables back until the end of the
file.  Declared at file scope, the buffers land after the growth table
(tested: declared there they land at 0080 and 015C).  No other
object refers to seg71.
*/

/*
Shows the main menu: the screen a player sees when he has signed on to
the game but is not in the realm (and again after he leaves it).  The
fixed part is the MENUTEXT message of WCCTEXT.MSG: the title with the
module version and the standard entries (Enter the Realm, Help, About the
Game, Game Counts, Topten Adventurers, Topten Gangs, Who's in the Realm,
Release Notes, Information, Exit Game).  Below it come the lines that
depend on the player and the system:

     CHANGERACE   the one-time race (or race and class) change, only
                  while can_user_change_race() says it is still open
     add-on lines whatever the registered add-on modules want to show
     SYSOP        the entry for the sysop menu, for sysops only
     tournament   a notice when tournament play is on

The MENUPMPT message ends it with the "[MAJORMUD]:" prompt.

Called from the module's entry and input routines (ljndun and
ljngame_sttrou), when a character is killed for good (check_kill_user)
or commits suicide (commit_suicide), and when the vacation menu is left
(handle_vacation_input).  Side effects: everything is written to the prf
buffer (the caller sends it); the message base is switched to the
WCCTEXT file (setmbk) and switched back at the end (rstmbk).
*/
void EXPORT
prf_menu(                          /* show the main menu                   */
int usrnum)                        /*   channel to show it to              */
{
     int minsleft;                 /* minutes left to undo the change      */

     minsleft=0;

     /* menu texts live in WCCTEXT.MSG; the header shows the version */
     setmbk(textmb);
     prfmsg(MENUTEXT,mudver);

     /*
     Every character may change race once (and class too, when the sysop
     has turned on ENABLE_CLASS_CHANGE in the INI file).  After the
     change it can still be undone for a limited number of game minutes
     (the sysop's RACE_CHANGE_DURATION).  can_user_change_race() says
     whether the offer is open for this character's user-id, and puts the
     minutes that remain into minsleft (the full duration before any
     change has been made).  The menu shows CHANGERACE as the word to type.
     */
     if (can_user_change_race(uacoff(usrnum)->userid,&minsleft)) {
          if (classchg) {
               prf("\x1B[1;30m[\x1B[37mCHANGERACE\x1B[30m] . "
                   "\x1B[0mRace/Class Change");
          }
          else {
               prf("\x1B[1;30m[\x1B[37mCHANGERACE\x1B[30m] . "
                   "\x1B[0mRace Change");
          }
          /* tell the player how long the offer lasts */
          if (minsleft > 0) {
               prf(" [%d game minutes left]",minsleft);
          }
          else {
               prf(" [Last chance]");
          }
          prf("\r\r");
     }

     /* extra menu lines that add-on modules register (see LJNADDON) */
     call_addon_menu_hooks();

     /* only sysops (users with the SYSOPKEY key) see the sysop entry */
     if (uflags[usrnum].sysop) {
          prf("\x1B[1;30m[\x1B[37mSYSOP\x1B[30m] . "
              "\x1B[0mFor Sysop Menu\r\r");
     }
     /* remind everyone when the realm runs in tournament mode */
     if (tournament == TOURN_ON) {
          prf("*** MajorMUD Tournament Play enabled! ***\r");
     }

     /* the "[MAJORMUD]:" prompt, then back to the module's own messages */
     prfmsg(MENUPMPT);
     rstmbk();
}

/*
Picks the colour for a hit point figure from the player's colour scheme
(the player's palette setting selects a column of clrtbl[]).  While more
than half of the maximum is left the figure gets the normal prompt-value
colour; from half down to a quarter it gets the "hurt" colour; at a
quarter or less it gets the "badly hurt" colour.  Returns a pointer to
the escape sequence in clrtbl[]; nothing is copied.  Called by
prf_prompt() and by the %h code of substitute_string().  No side effects.
*/
char * EXPORT
get_hp_colour(                     /* colour for a hit point figure        */
int hp,                            /*   hit points left                    */
int maxhp,                         /*   maximum hit points                 */
int scheme)                        /*   colour scheme, player +0x7B4       */
{
     /* healthy: more than half the hit points left */
     if (hp > maxhp/2) {
          return(clrtbl[COL_PROMPTVAL][scheme]);
     }
     /* hurt: half or less, but still more than a quarter */
     else if (hp > maxhp/4) {
          return(clrtbl[COL_HPHURT][scheme]);
     }
     /* badly hurt: a quarter or less (integer division, as written) */
     return(clrtbl[COL_HPLOW][scheme]);
}

/*
Expands a template with percent codes into the static buffer substbuf
and returns it.  This is how players write their own stat line (the
custom prompt, stored per channel in ustate[].statline), and the social
actions of LJNACTS use it for their texts (handle_ljn_actions calls it
11 times; prf_custom_statline() calls it for the prompt).  The codes are:

     %h  hit points (in the hit point colour after a %d)
     %H  maximum hit points      %m  mana or kai    %M  maximum mana
     %x  experience (the 32-bit running total)
     %X  experience still needed for the next level
     %c  wealth (all coins added up, in copper farthings)
     %i  first name              %t  the title argument, or "nothing"
     %p  his/her/its             %P  him/her/it
     %r  " (Resting) " when resting, " (Meditating) " when meditating,
         nothing otherwise
     %w  "On" or "Off": the warn-before-evil setting
     %n  a new line              %%  two percent signs, "%%"
     %d  switch to the prompt colour and colour %h from now on
     %B bold, %N normal, %U underline, %L blink, %R reverse video
     %f0..%f7  foreground colour 0-7, %b0..%b7  background colour 0-7
               (0 black, 1 red, 2 green, 3 yellow, 4 blue, 5 magenta,
               6 cyan, 7 white: the ANSI colour numbers)

A character that is no code letter at all is copied together with the
part of the code read before it ("%z" stays "%z").  A code letter in the
wrong place (a digit after a plain "%", a letter after "%f" or "%b") is
copied without that part: "%5" gives "5", "%fh" gives "h".  Expansion
stops once SUBSTMAX (196) characters have been written; the code being
expanded at that moment still finishes, so the text can end up longer
than 196.  The 220-byte buffer leaves room for a last piece of up to 24
characters (plus the ending zero).

The result lives in a static buffer, so the next call overwrites it: use
it or copy it before calling again.  (sic) Neither buffer is
bounds-checked: the %t text is written with sprintf() into the 50-byte
piece buffer whatever its length, so the caller must pass a short text,
and a piece longer than 24 characters near the end could run past the
220-byte result.  A rewrite should use bounded formatting and check the
length before each append.
*/
char * EXPORT
substitute_string(                 /* expand a stat line template          */
char *tmpl,                        /*   template with percent codes        */
struct player *plr,                /*   character the codes describe       */
int usrnum,                        /*   that character's channel           */
char *title)                       /*   text for %t; NULL = "nothing"      */
{
     static char substbuf[220];    /* ds71:0000  the expanded text         */
     static char piece[50];        /* ds71:00DC  one expanded code         */
     char *out;
     char *cp;
     struct race *rac;
     struct class *cls;
     long needed;
     long left;
     int len;
     char hpcol;
     int state;
#ifdef GCWINNT
     len=0;
     len=0;
#else

#endif
     /*
     The reading loop below is a small state machine over the template.
     state remembers how much of a code has been read: 0 = plain text,
     1 = after "%", 2 = after "%f", 3 = after "%b".  piece holds the text
     one code expands to, and the "copy" step appends it to the output at
     out.  len counts the characters written so far; hpcol is set by %d
     and makes %h colour the hit points (any colour code clears it again).
     */
     out=substbuf;
     state=0;
     len=0;
     hpcol=0;
     piece[0]='\0';
     for ( ; *tmpl != '\0' && len < SUBSTMAX ; tmpl++) {
          /*
          Every successful code ends with "goto copy" and every character
          that is not part of a code falls out of the switch.  (The goto
          is the original's structure: it makes the compiler share one
          copy loop, and it is kept so that the code stays byte-identical.)
          */
          switch (*tmpl) {
          /*
          The digits only mean something after %f or %b.  They give the
          ANSI escape sequence ESC [ 3n m (foreground colour n) or
          ESC [ 4n m (background colour n).  Choosing a colour by hand
          switches the automatic hit point colouring of %h off again.
          */
          case '0':                /* %f0 black text, %b0 black back       */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[30m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[40m");
                    goto copy;
               }
               break;
          case '1':                /* %f1 red text, %b1 green back (sic)   */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[31m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[42m");   /* (sic) red is 41        */
                    goto copy;
               }
               break;
          case '2':                /* %f2 green text, %b2 green back       */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[32m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[42m");
                    goto copy;
               }
               break;
          case '3':                /* %f3 yellow text, %b3 yellow back     */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[33m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[43m");
                    goto copy;
               }
               break;
          case '4':                /* %f4 blue text, %b4 blue back         */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[34m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[44m");
                    goto copy;
               }
               break;
          case '5':                /* %f5 magenta text, %b5 magenta back   */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[35m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[45m");
                    goto copy;
               }
               break;
          case '6':                /* %f6 cyan text, %b6 cyan back         */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[36m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[46m");
                    goto copy;
               }
               break;
          case '7':                /* %f7 white text, %b7 white back       */
               if (state == 2) {
                    hpcol=0;
                    sprintf(piece,"\x1B[37m");
                    goto copy;
               }
               else if (state == 3) {
                    hpcol=0;
                    sprintf(piece,"\x1B[47m");
                    goto copy;
               }
               break;
          case '%':
               if (state == 0) {   /* start of a code                      */
                    state=1;
                    continue;
               }
               piece[0]='%';       /* "%%" (or "%f%", "%b%") gives "%%"    */
               piece[1]='%';
               piece[2]='\0';
               goto copy;
          case 'h':                /* hit points                           */
               if (state == 1) {
                    /*
                    After %d the figure is drawn in the hit point colour
                    and the colour goes back to the prompt colour after it.
                    */
                    if (hpcol) {
                         sprintf(piece,"%s%d%s",
                                 get_hp_colour(plr->hp,plr->maxhp,
                                               plr->palette),
                                 plr->hp,clrtbl[COL_PROMPT][plr->palette]);
                    }
                    else {
                         sprintf(piece,"%d",plr->hp);
                    }
copy:
                    /* append the expanded piece to the output, back to text */
                    for (cp=piece ; *cp != '\0' ; cp++) {
                         len++;
                         *out++=*cp;
                    }
                    state=0;
                    continue;
               }
               break;
          case 'B':                /* bold                                 */
               if (state == 1) {
                    sprintf(piece,"\x1B[1m");
                    goto copy;
               }
               break;
          case 'N':                /* normal (all attributes off)          */
               if (state == 1) {
                    sprintf(piece,"\x1B[0m");
                    goto copy;
               }
               break;
          case 'U':                /* underline                            */
               if (state == 1) {
                    sprintf(piece,"\x1B[4m");
                    goto copy;
               }
               break;
          case 'L':                /* blink                                */
               if (state == 1) {
                    sprintf(piece,"\x1B[5m");
                    goto copy;
               }
               break;
          case 'R':                /* reverse video                        */
               if (state == 1) {
                    sprintf(piece,"\x1B[7m");
                    goto copy;
               }
               break;
          case 'H':                /* maximum hit points                   */
               if (state == 1) {
                    sprintf(piece,"%d",plr->maxhp);
                    goto copy;
               }
               break;
          case 'f':                /* %f: a foreground digit follows       */
               if (state == 1) {
                    state=2;
                    continue;
               }
               break;
          case 'b':                /* %b: a background digit follows       */
               if (state == 1) {
                    state=3;
                    continue;
               }
               break;
          case 'r':                /* resting or meditating mark           */
               if (state == 1) {
                    if (plr->status&ST_RESTING) {
                         sprintf(piece," (Resting) ");
                    }
                    else if (plr->status2&ST2_MEDITATING) {
                         sprintf(piece," (Meditating) ");
                    }
                    else {
                         state=0;  /* neither: the code shows nothing      */
                         continue;
                    }
                    goto copy;
               }
               break;
          case 'm':                /* mana (or kai)                        */
               if (state == 1) {
                    sprintf(piece,"%d",plr->mana);
                    goto copy;
               }
               break;
          case 'M':                /* maximum mana                         */
               if (state == 1) {
                    sprintf(piece,"%d",plr->maxmana);
                    goto copy;
               }
               break;
          case 'c':                /* wealth in copper farthings           */
               if (state == 1) {
                    sprintf(piece,"%lu",get_user_currency(usrnum));
                    goto copy;
               }
               break;
          case 'p':                /* possessive pronoun                   */
               if (state == 1) {
                    sprintf(piece,"%s",get_possessive_pronoun(usrnum));
                    goto copy;
               }
               break;
          case 'P':                /* object pronoun                       */
               if (state == 1) {
                    sprintf(piece,"%s",get_object_pronoun(usrnum));
                    goto copy;
               }
               break;
          case 'i':                /* first name                           */
               if (state == 1) {
                    sprintf(piece,"%s",plr->firstname);
                    goto copy;
               }
               break;
          case 't':                /* the caller's title text              */
               if (state == 1) {
                    sprintf(piece,"%s",title != NULL ? title : "nothing");
                    goto copy;
               }
               break;
          case 'd':                /* prompt colour; colour %h from now    */
               if (state == 1) {
                    hpcol=1;
                    sprintf(piece,"%s",clrtbl[COL_PROMPT][plr->palette]);
                    goto copy;
               }
               break;
          case 'w':                /* warn-before-evil setting             */
               if (state == 1) {
                    if (plr->settings&PS_EVILWARN) {
                         strcpy(piece,"On");
                    }
                    else {
                         strcpy(piece,"Off");
                    }
                    goto copy;
               }
               break;
          case 'n':                /* new line                             */
               if (state == 1) {
                    sprintf(piece,"\r");
                    goto copy;
               }
               break;
          case 'x':                /* experience, 32-bit running total     */
               if (state == 1) {
                    sprintf(piece,"%lu",plr->exp);
                    goto copy;
               }
               break;
          case 'X':                /* experience needed for next level     */
               if (state != 1) {
                    break;
               }
               rac=get_race_data(plr->race);
               cls=get_class_data(plr->class);
               if (rac != NULL && cls != NULL) {
                    needed=calc_exp_needed(plr->level,rac->exp+cls->exp);
                    left=needed-plr->exp;
                    if (left < 0L) {
                         left=0L;  /* already has enough                   */
                    }
                    sprintf(piece,"%lu",left);
                    goto copy;
               }
               state=0;            /* no race or class record: copy the    */
#ifdef GCWINNT
          /*   "X" as plain text                 */
          /* (no break: the original falls through into default)    */
#else
                                   /*   "X" as plain text                 */
               /* (no break: the original falls through into default)    */
#endif
          default:
               /*
               Not a code: give back the part of a code read so far
               (the character itself is copied below).
               */
               switch (state) {
               case 0:             /* nothing pending (case 0 is written   */
               default:            /*   out: it makes BC build the jump    */
                    break;         /*   table the original has, 29:05F8)   */
               case 1:
                    *out++='%';
                    break;
               case 2:
                    *out++='%';
                    *out++='f';
                    break;
               case 3:
                    *out++='%';
                    *out++='b';
                    break;
               }
          }
#ifndef GCWINNT

#endif
          /* plain text, or a code that does not apply: copy as it is */
          state=0;
          len++;
          *out++=*tmpl;
     }
     /* end the text and hand back the static buffer */
     *out='\0';
     return(substbuf);
}

/*
Prints a player's custom stat line: the template (the text the player
set up for his prompt, with percent codes) is expanded by
substitute_string() (with no %t text) and the result is written into the
prf buffer.  Called by prf_prompt() for players whose stat line setting
is "custom".  Nothing is sent to the player here; the caller does that.
*/
void EXPORT
prf_custom_statline(               /* print a custom stat line             */
char *tmpl,                        /*   the player's template              */
struct player *plr,                /*   the character                      */
int usrnum)                        /*   the character's channel            */
{
     /* expand the percent codes, then print the finished text */
     prf("%s",substitute_string(tmpl,plr,usrnum,NULL));
}

/*
Prints the in-game prompt into the prf buffer.  It is called after
almost every message a player receives (122 call sites: combat, spells,
movement, commands and so on), so that the player always has a fresh
prompt under the text.  Nothing is printed for an unknown character or
for a C/S client channel (ISGCSU), which presumably shows its own
prompt *(inferred: the Worldgroup client is not a text terminal)*.  The
line is cleared first, then the prompt depends on the player's stat line
setting (player +0x5EB, the SL_ values):

     off (0)    ">"
     on/full    "[HP=hp]:" for characters without mana, or
                "[HP=hp/MA=mana]:" (KAI for kai users) for the others,
                followed by " (Resting) " or " (Meditating) "
     other      the player's own template, through substitute_string()

A sysop with debug mode on also sees "{Energy=n Snk JstEnt Hdn}:" after
the hit points (not with the custom or the off setting).  If the class
record of a mana user cannot be read, the hit point part is left out.
Every prompt that is printed ends with a ^A (0x01) byte; what reads it is
not known.  Side effects: only the prf buffer.
*/
void EXPORT
prf_prompt(                        /* print a player's prompt              */
int usrnum)                        /*   channel to prompt                  */
{
     struct player *plr;
     struct class *cls;

     /* no character loaded on this channel: nothing to show */
     plr=get_player(usrnum);
     if (plr == NULL) {
          return;
     }
#ifdef GCWINNT
     if (usroff(usrnum)->flags&ISGCSU) {
#else
     if (user[usrnum].flags&ISGCSU) {
#endif
          return;                  /* C/S clients: no text prompt (inf.)   */
     }

     /*
     Wipe the line the cursor is on (so that the prompt does not pile up
     on a half-typed line), then switch to the player's prompt colour.
     */
     prf(ANSI_CLRLINE);
     prf(clrtbl[COL_PROMPT][plr->palette]);

     /* a value above "full" means the player wrote his own stat line */
     if (plr->statline > SL_FULL) {
          /* the template is kept per channel, in ustate[] */
          prf_custom_statline(ustate[usrnum].statline,plr,usrnum);
     }
     else if (plr->statline != SL_OFF) {
          /* the standard line: "on" and "full" look the same here */
          if (plr->maxmana > 0) {
               /* hit points and mana; kai for the Kai magery classes */
               cls=get_class_data(plr->class);
               if (cls != NULL) {
                    /*
                    Colours: the hit points take the colour for how hurt
                    the character is, then the prompt colour returns for
                    "/MA=" (or "/KAI="); the mana figure uses the prompt
                    value colour.  The last piece is the resting or
                    meditating mark, or nothing.
                    */
                    prf("[HP=%s%d%s/%s=%s%d%s]:%s",
                        get_hp_colour(plr->hp,plr->maxhp,plr->palette),
                        plr->hp,
                        clrtbl[COL_PROMPT][plr->palette],
                        cls->magery == MAGERY_KAI ? "KAI" : "MA",
                        clrtbl[COL_PROMPTVAL][plr->palette],
                        plr->mana,
                        clrtbl[COL_PROMPT][plr->palette],
                        (plr->status&ST_RESTING) ? " (Resting) "
                        : (plr->status2&ST2_MEDITATING) ? " (Meditating) "
                        : "");
               }
          }
          else {
               /* hit points only */
               prf("[HP=%s%d%s%s]:",
                   get_hp_colour(plr->hp,plr->maxhp,plr->palette),
                   plr->hp,
                   clrtbl[COL_PROMPT][plr->palette],
                   (plr->status&ST_RESTING) ? " (Resting) "
                   : (plr->status2&ST2_MEDITATING) ? " (Meditating) "
                   : "");
          }

          /* sysop debug mode: energy left and the stealth flags */
          if (uflags[usrnum].sysop && uflags[usrnum].debug) {
               prf("{");
               prf("Energy=%d ",plr->energy);
               if (plr->status&ST_SNEAKING) {
                    prf("Snk ");
               }
               if (plr->status&ST_JUSTARRIVED) {
                    prf("JstEnt ");
               }
               if (plr->hidden) {
                    prf("Hdn ");
               }
               prf("}:");
          }
     }
     else {
          prf(">");                /* stat line off                        */
     }
     /*
     A ^A byte ends every prompt.  Its purpose is unknown (a prompt-end
     marker for some client program would be a guess, not evidence).
     */
     prf("\x01");
}

/*
Pays the takings of a gang shop sale into the gang leader's bank account.
Called by buy_item() (LJNUTIL) after a player has bought something from a
gang shop (shop type SHOP_GANG); amount is the price the buyer paid.  A
gang shop keeps its leader's name in the place where other shops keep
their restock limits (shop +0x127, read here as the string (char *)maxqty),
so the shop itself says whose account gets the money.  The money goes to
the leader's bankbook at bank 8 (GANGBANK).  Nothing is paid when the
shop has no leader name, when amount is 0, when the leader has no
bankbook at that bank, or when the deposit would overflow the balance.
In the last two cases the money is lost (it is not refunded to the buyer).

usrnum below is the kernel's global "current user", here the buyer.  A
sysop in debug mode is told what happened.  Afterwards the buyer's
record is saved and every cached bankbook is written back to disk, so
the deposit is not lost if the system stops.
*/
void EXPORT
deposit_gangleaders_account(       /* pay gang shop takings to its leader  */
struct shop *shp,                  /*   the gang shop                      */
long amount)                       /*   price paid, in copper farthings    */
{
     int i;                        /* bankbook cache slot being saved      */
     unsigned long bank;           /* the gang bank's shop number          */
     struct bankbook *bkb;         /* the leader's account                 */

     bank=GANGBANK;

     /* nothing to do without a leader's name or without any money */
     if ((char *)shp->maxqty == NULL || amount == 0L) {
          return;
     }

     /*
     Find the leader's bankbook at the gang bank (get_bankbook_data()
     looks in the bankbook cache first and reads WCCBANKS.DAT if needed).
     */
     bkb=get_bankbook_data((char *)shp->maxqty,bank);
     if (bkb != NULL) {
          if (bkb->balance+amount > bkb->balance) {
               /*
               The sum did not wrap around, so it still fits in the
               balance: make the deposit and mark the cached record as
               changed so that it is written to disk.
               */
               bkb->balance+=amount;
               bkb->dirty=1;
               /* sysops in debug mode see every deposit */
               if (uflags[usrnum].debug) {
                    prf(ANSI_NORMAL);
                    prf("GANGSHOP DEPOSIT : %s : %s copper farthings.\r",
                        (char *)shp->maxqty,spr("%lu",amount));
                    tell_user(usrnum);   /* sends and empties the buffer   */
                    clrprf();            /* (so this empties it again)     */
               }
          }
          else if (uflags[usrnum].debug) {
               /*
               The balance is at its limit: the money is lost.  (sic) The
               long balance is printed with "%u", which shows only its low
               16 bits.
               */
               prf(ANSI_LTREDBLK);
               prf("Account balance for %s at or near maximum. BALANCE %s\r",
                   (char *)shp->maxqty,spr("%u",bkb->balance));
               tell_user(usrnum);
          }
     }
     else if (uflags[usrnum].debug) {
          /* the leader has no account at the gang bank: money is lost */
          prf(ANSI_LTREDBLK);
          prf("No bankbook found for %s. Purchase deposit failed!\r",
              (char *)shp->maxqty);
          tell_user(usrnum);
     }

     /*
     Save the buyer, then write every cached bankbook back to disk.  The
     cache has bankbuf+1 slots (bankbuf is the BANKBUF setting).  Without
     a cache the problem is shown on the sysop's status line (shocst).
     */
     save_player(usrnum);
     if (bankcache.tile != NULL) {
          for (i=0 ; i <= bankbuf ; i++) {
               save_bankbook_from_buffer(i);
          }
     }
     else {
          shocst("Saving error","No bankbooks");
     }
}

/*
Works out the experience a character needs to reach a level, on the 1.11
system that counts experience as billions plus the rest, and returns it
in a new 8-byte block (struct bigexp) that the caller must free with
galfree.  level is the level, modifier the percentage the character's race
and class add to the cost (race experience + class experience).

The amount starts at 10 times (100 + modifier) and then grows once for
each level counted, by a factor of numer/denom taken from this table for
the first 26 steps (step numbers count from 0):

     step 0      1/1      no growth
     step 1      40/20    doubles
     steps 2-3   44/24    about 1.83
     steps 4-5   48/28    about 1.71
     steps 6-7   52/32    1.625
     steps 8-9   56/36    about 1.56
     steps 10-11 60/40    1.5
     steps 12-13 65/45    about 1.44
     steps 14-15 70/50    1.4
     step 16     75/55    about 1.36
     steps 17-24 50/40    1.25
     step 25     23/20    1.15

From step 26 on the factor is fixed: 115/100 (15%) up to step 53,
109/100 (9%) for steps 54 to 56, and 108/100 (8%) from step 57.  The
table has six more rows (26-31) that are never read.

A long holds only up to 4,294,967,295, so when a step's multiplication
would overflow 32 bits the amount is divided by 100 until it fits, the
factor is applied, and the amount is multiplied back by 100 the same
number of times (the dropped low digits stay zero).  Every whole billion
that collects is moved into the "billions" half, so the lower half stays
below 1,000,000,000.  The billions already collected grow in a separate
rule (see the comment in the loop).

Called wherever levels are trained or lost and wherever experience is
shown (save_permanent_info, add_experience, train_level,
reduce_level_to_exp, cmd_experience and help_text).  Side effect: it
allocates the result block.
*/
struct bigexp * EXPORT
new_calc_exp_needed(               /* experience needed for a level        */
int level,                         /*   the level                          */
int modifier)                      /*   race + class experience percentage */
{
     struct bigexp *res=(struct bigexp *)alczer(sizeof(struct bigexp));
     unsigned long rem;            /* the part below a billion             */
     unsigned long nbil;           /* whole billions collected so far      */
     long numer;                   /* this step's growth factor, top       */
     long denom;                   /*   and bottom                         */
     unsigned long product;        /* rem times numer, to test overflow    */
     unsigned long total;          /* rem plus the carried part            */
     unsigned long carry;          /* growth of the billions half          */
     int i;                        /* step number, counted from 0          */
     unsigned long billion;        /* 1,000,000,000                        */
     int scales;                   /* times rem was divided by 100         */
     int growth[32][2]={           /* growth per step: numer, denom        */
          {1,1},{40,20},{44,24},{44,24},{48,28},{48,28},{52,32},{52,32},
          {56,36},{56,36},{60,40},{60,40},{65,45},{65,45},{70,50},{70,50},
          {75,55},{50,40},{50,40},{50,40},{50,40},{50,40},{50,40},{50,40},
          {50,40},{23,20},{23,20},{23,20},{23,20},{23,20},{23,20},{23,20}
     };                            /* (rows 26-31 are never used)          */
#ifdef GCWINNT
     billion=0;
     product=0;
#else

#endif
     /* the base cost: 10 points for each percent of (100 + modifier) */
     rem=(modifier+100L)*1000/100;
     nbil=0L;
     billion=BILLION;
     res->expbil=0L;
     res->exprem=0L;
#ifndef GCWINNT

#endif
     /* one growth step per level */
     for (i=0 ; i < level ; i++) {
          /* this step's growth factor: from the table, then fixed */
          if (i < NEXPSTEPS) {
               numer=growth[i][0];
               denom=growth[i][1];
          }
          else {
               if (i < EXPEND15) {
                    numer=EXPFACT15;     /* +15% per step                  */
#ifdef GCWINNT
                    denom=EXPFACTDEN;
#endif
               }
               else if (i < EXPEND9) {
#ifdef GCWINNT
                    numer=EXPFACT9;
                    denom=EXPFACTDEN;
               }
               else if (i < 59) {
                    numer=EXPFACT8;
                    denom=EXPFACTDEN;
               }
               else if (i < 63) {
                    numer=EXPFACT8;
                    denom=EXPFACTDEN;
               }
               else if (i < 65) {
                    numer=EXPFACT8;
                    denom=EXPFACTDEN;
               }
               else if (i < 67) {
                    numer=EXPFACT8;
                    denom=EXPFACTDEN;
               }
               else if (i < 69) {
                    numer=EXPFACT8;
                    denom=EXPFACTDEN;
               }
               else if (i < 70) {
                    numer=EXPFACT8;
                    denom=EXPFACTDEN;
#else
                    numer=EXPFACT9;      /* +9% per step                   */
#endif
               }
               else {
                    numer=EXPFACT8;      /* +8% per step                   */
#ifdef GCWINNT
                    denom=EXPFACTDEN;
#endif
               }
#ifndef GCWINNT
               denom=EXPFACTDEN;
#endif
          }
#ifndef GCWINNT

#endif
          /*
          Grow the part below a billion.  If rem*numer fits in 32 bits
          (dividing the product by numer gives rem back), simply divide
          by denom.
          */
          product=rem*numer;
          if (product >= rem && product/numer == rem) {
               rem=product/denom;
          }
          else {
               /* the product overflowed: scale down by 100s until it fits */
               scales=0;
               while (product < rem || product/numer != rem) {
                    scales++;
#ifdef GCWINNT
                    rem=rem/100;
#else
                    rem/=100;
#endif
                    product=rem*numer;
               }
               /*
               Apply the factor to the scaled amount.  (sic) With two or
               more scale-downs the original also multiplies by 100 here,
               which makes the result 100 times too big.  Since rem stays
               below a billion, one scale-down always suffices and this
               branch is never reached in practice *(inferred)*.
               */
               if (scales <= 1) {
                    rem=product/denom;
#ifdef GCWINNT
               }
               else if (scales <= 2) {
                    rem=rem*numer*100/denom;
#endif
               }
               else {
                    rem=rem*numer*100/denom;
               }
               /* and scale back up (the lost low digits stay zero) */
               if (scales != 0) {
                    while (scales > 0) {
                         rem=rem*100;
                         scales--;
                    }
               }
          }
#ifndef GCWINNT

#endif
          /*
          Grow the billions as well, and carry whole billions over.
          (sic) The billions are multiplied by numer*1000000 (in plain
          units, numer/1000 of themselves) and not by numer/denom like
          the lower part, so a billion grows by a different percentage
          than the rest (11.5% instead of 15% at numer 115).  Whether
          that was meant is not known; it is kept.  The 32-bit product
          also wraps once nbil*numer passes 4,294 (about 37 billion).
          */
          carry=nbil*numer*1000000L;
          while (carry >= billion) {
               carry-=billion;
               nbil++;
          }
          /*
          Add the carried part to the lower half, and move whole billions
          over again so that it stays below a billion.
          */
          total=rem+carry;
          while (total >= billion) {
               total-=billion;
               nbil++;
          }
          rem=total;
     }
#ifndef GCWINNT

#endif
     /* hand the pair back; the caller frees the block */
     res->exprem=rem;
     res->expbil=(int)nbil;        /* (sic) only the low 16 bits are kept, */
#ifdef GCWINNT
     /*   sign-extended (29:0F26 cdq)        */
#else
                                   /*   sign-extended (29:0F26 cdq)        */
#endif
     return(res);
}

/*
Converts a character's experience to the 1.11 system: the old running
total (player +0x3C) is split into whole billions (+0x46B) and the rest
below a billion (+0x46F), and the PF_NEWEXP flag marks the character as
converted.  Called for a character that does not have PF_NEWEXP yet:
when a character is loaded (load_player), and by show_status,
generate_top_list, cmd_experience and cmd_sysop.  Side effects: the three
fields of the character record change; saving it is left to the caller.
The billions are counted up from whatever expbil already holds, which is
0 in a record from before 1.11 *(inferred)*.
*/
void EXPORT
restructure_experience(            /* split exp into billions and rest     */
struct player *plr)                /*   the character                      */
{
     unsigned long billion=BILLION;

     if (plr != NULL) {
          /* start with the whole old total as the "rest" ... */
          plr->exprem=plr->exp;
          /* ... and move every whole billion over to the billions half */
          while (plr->exprem >= billion) {
               plr->expbil++;
               plr->exprem-=billion;
          }
          /* from now on the character uses the two-number experience */
          plr->flags|=PF_NEWEXP;
     }
}
