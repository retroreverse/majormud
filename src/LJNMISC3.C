/***************************************************************************
 *                                                                         *
 *   LJNMISC3.C                                                            *
 *                                                                         *
 *   MajorMUD character "vacations": the start-up check that decides       *
 *   whether the feature is offered, the vacation menu reached with V      *
 *   from the main MajorMUD menu, and the handler for what the user        *
 *   types there.  The feature was unfinished in 1.11p: it is switched     *
 *   on only on the developers' own systems (devmode) that also have the   *
 *   vacation database WCCVACN.DAT, and of its three actions "List"        *
 *   prints only the column headings while "Put" and "Restore" do          *
 *   nothing.  LJNGAME calls in here: init__wccmmud() at start-up, and     *
 *   ljngame_sttrou() for the menu and its input.                          *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/* vacation menu actions (unfinished in this version) */
STATIC void list_vacation_characters(void);
STATIC void restore_vacation_character(void);
STATIC void put_character_on_vacation(void);

#ifdef GCWINNT
char vacavail=0;                   /* TRUE = vacations are offered         */
#else
char vacavail;                     /* TRUE = vacations are offered         */
#endif

/*
Menu choice L: meant to list the characters that are on vacation.  In
this version it prints the title and the column headings (name, race,
class, experience, level) and sends them, but lists no characters: the
code that would read the vacation database was never written.
*/
STATIC void
list_vacation_characters(void)     /* list vacationing characters (stub)   */
{
     /* title and column headings, then send them to the user              */
     prf("Characters currently on vacation:\r");
     prf("%-30.30s %-10.10s %-10.10s %-10.10s %-10.10s\r",
         "Name","Race","Class","Experience","Level");
     tell_user(usrnum);
}

/*
Menu choice R: meant to bring a character back from vacation.  Empty in
this version; choosing R does nothing and the user stays in the vacation
menu without a new prompt.
*/
STATIC void
restore_vacation_character(void)   /* bring a character back (stub)        */
{
}

/*
Menu choice P: meant to put a character on vacation.  Empty in this
version; choosing P does nothing and the user stays in the vacation menu
without a new prompt.
*/
STATIC void
put_character_on_vacation(void)    /* put a character on vacation (stub)   */
{
}

#ifdef GCWINNT
/*
Decides at start-up whether the vacation feature is offered, and records
the answer in vacavail.  Called once from init__wccmmud() (LJNGAME), after
the databases have been opened.  Vacations need both devmode (set only on
the developers' own systems: a fixed list of registration numbers plus
the file DREAMUDS.WCC; name inferred) and the vacation database
WCCVACN.DAT, which init__wccmmud() opens only when the file exists
(vacnbb is NULL otherwise).  When devmode is set but the database is
missing, the reason is written to the MajorMUD activity log (MMLog()).
*/
#else
/*
Decides at start-up whether the vacation feature is offered, and records
the answer in vacavail.  Called once from init__wccmmud() (LJNGAME), after
the databases have been opened.  Vacations need both devmode (set only on
the developers' own systems: a fixed list of registration numbers plus
the file DREAMUDS.WCC; name inferred) and the vacation database
WCCVACN.DAT, which init__wccmmud() opens only when the file exists
(vacnbb is NULL otherwise).  When devmode is set but the database is
missing, the reason is written to the MajorMUD activity log (mmlog()).
*/
#endif
void
init_vacation_module(void)         /* turn vacations on if they can work   */
{
     if (devmode) {
          /* developer system: offer vacations if the database is open     */
          if (vacnbb != NULL) {
               vacavail=TRUE;
          }
          else {
               vacavail=FALSE;
#ifdef GCWINNT
               MMLog("No vacation database found so vacation module "
                     "inactive\r\n");
#else
               mmlog("No vacation database found so vacation module "
                     "inactive\r\n");
#endif
          }
     }
     else {
          /* ordinary system: never offer vacations                        */
          vacavail=FALSE;
     }
}

/*
Prints the vacation menu (P, L, R and X) into the output buffer; the
caller sends it with tell_user().  Called from ljngame_sttrou() when the
user picks V at the main menu (only while vacavail is set; the caller
then sets substate SUBST_VACATION), and from handle_vacation_input() to
show the menu again.  When vacations are not offered it prints "N/A"
instead, which the main menu path never reaches, because it checks
vacavail first.
*/
void
display_vacation_menu(void)        /* show the vacation menu options       */
{
     if (vacavail) {
          prf("MajorMUD Vacations\r\r");
          prf("P - Put character on vacation\r");
          prf("L - List vacationing characters\r");
          prf("R - Restore a vacationing character\r");
          prf("X - Exit (return to main MajorMUD Menu)\r");
     }
     else {
          prf("N/A\r");
     }
}

/*
Handles a line typed at the vacation menu (substate SUBST_VACATION; the
caller is ljngame_sttrou()).  The first letter of the first word, in
either case, selects the action: P, L and R run the (unfinished) actions
above, X goes back to the main MajorMUD menu.  An empty line or any other
letter shows the vacation menu again.  Side effect of X: the user's
substate becomes SUBST_MAIN_MENU, so the next line goes to the main menu.
*/
void
handle_vacation_input(void)        /* act on a vacation menu selection     */
{
     /*
     The "show the menu again" code is written twice, here and under
     default.  The compiler merges the two identical tails, which is what
     gives the original's jump layout (found by test compiles).
     */
     if (margc == 0) {
          /* empty line: show the menu again                               */
          display_vacation_menu();
          tell_user(usrnum);
     }
     else {
          /* the first letter of what the user typed selects the action    */
          switch (toupper(*margv[0])) {
          case 'P':
               put_character_on_vacation();
               break;
          case 'L':
               list_vacation_characters();
               break;
          case 'R':
               restore_vacation_character();
               break;
          case 'X':
               /* leave: show the main menu, reset the colour to normal    */
               /* white on black, send it all, and route the next line of  */
               /* input to the main menu                                   */
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
               break;
          default:
               /* any other letter: show the menu again                    */
               display_vacation_menu();
               tell_user(usrnum);
               break;
          }
     }
}
