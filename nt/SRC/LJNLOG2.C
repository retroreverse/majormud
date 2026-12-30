/***************************************************************************
 *                                                                         *
 *   LJNLOG2.C                                                             *
 *                                                                         *
 *   MajorMUD's two log files.  The activity log is the text file that     *
 *   the sysop names with LOGFILE= in WCCMMUD.INI (WCCMMUD.LOG when the    *
 *   option is missing; load_mud_ini() in LJNLOG.C fills in mmlogfile).    *
 *   The game calls MMLog() to note events a sysop may want to review      *
 *   later: characters killed, deleted or rerolled, gang house taxes,      *
 *   items added to or taken from players, rooms and monsters, monsters    *
 *   that could not be created, the nightly cleanup and the automatic      *
 *   updates.  init__wccmmud (LJNGAME) opens the log at start-up, SYSOP    *
 *   RELOAD (cmd_sysop, LJNCMDB) closes and reopens it after re-reading    *
 *   the INI file, and ljngame_finrou closes it when the BBS shuts down.   *
 *   The error log, MMErrors.log, works the same way through ErrorLog().   *
 *   No code in the module calls ErrorLog(); it is exported, so that       *
 *   add-ons can use it (inferred).  Each entry starts with the date and   *
 *   time; the caller's format supplies the line end.  Both files are      *
 *   opened again on demand if they are closed when a line is written.     *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

#define ERRLOGNAM "MMErrors.log"   /* error log file, in the BBS folder    */
#define LOGBUFSIZ 500              /* formatting buffer of each log        */
#define STAMPFMT  "%s %s:"         /* line start: date, time and a colon   */

STATIC void open_errorlog(void);
STATIC void close_errorlog(void);

FILE *mmlogfp=NULL;                /* activity log, NULL while closed      */
FILE *errlogfp=NULL;               /* error log, NULL while closed         */
char mmlogbuf[LOGBUFSIZ];          /* MMLog()'s formatted text             */
char errlogbuf[LOGBUFSIZ];         /* ErrorLog()'s formatted text          */

/*
Opens the activity log (the file named by mmlogfile, from LOGFILE= in
WCCMMUD.INI) for appending in text mode, so that earlier entries are
kept.  If the log is already open it is closed first, which also writes
out any lines still waiting in its buffer.  Called at start-up
(init__wccmmud), by SYSOP RELOAD after the INI file has been read again,
by a few routines that open it at their start (the nightly cleanup,
PROMOTE, the automatic updates, calc_exp_needed in LJNUTIL), and by the
logging function MMLog() when the log is closed.  If the file cannot be
opened, mmlogfp stays NULL and MMLog() simply tries again next time.
*/
void
open_mmlog(void)                   /* open the activity log for appending  */
{
     /* start from a closed file, so that the old FILE is not leaked */
     if (mmlogfp != NULL) {
          close_mmlog();
     }
     /* "at": append in text mode; NULL if the file cannot be opened */
     mmlogfp=fopen(mmlogfile,FOPAA);
}

/*
Closes the activity log, if it is open, and marks it closed.  Closing
writes out the lines still held in the file's buffer, because MMLog()
never flushes.  Called when the BBS shuts down (ljngame_finrou), before
SYSOP RELOAD reopens the log, by open_mmlog(), and at the end of the
routines that open it at their start (the nightly cleanup, PROMOTE, the
automatic updates, calc_exp_needed in LJNUTIL).
*/
void
close_mmlog(void)                  /* close the activity log               */
{
     if (mmlogfp != NULL) {
          fclose(mmlogfp);
          /* mark it closed: MMLog() reopens it when it is needed */
          mmlogfp=NULL;
     }
}

/*
Writes one entry to the activity log.  The arguments work as for the
C library's printf().  The entry is the date and time from the kernel
("MM/DD/YY HH:MM:SS:", from ncdate() and nctime()) followed by the
caller's text, for example
"10/11/05 14:03:22:User Gandalf has been killed.\r\n".
The caller ends its format with the line end; nothing is added here.
If the log is closed it is opened first, and if it cannot be opened the
entry is dropped without notice.  The text is formatted into mmlogbuf,
which holds 500 bytes.  vsprintf() does not check that bound: a longer
entry would run on into errlogbuf, so every caller must keep its entry
under 500 characters.  The game's own formats are single short lines
with a few names and numbers.  Called from all over the game (players
killed, items moved, gang houses, cleanup); also exported (ordinal 7).
*/
void EXPORT
MMLog(                             /* write a time-stamped log line        */
char *fmt,                         /*   printf-style format                */
...)                               /*   arguments                          */
{
     va_list ap;

     /* reopen the log if it is closed; give up quietly if that fails */
     if (mmlogfp == NULL) {
          open_mmlog();
          if (mmlogfp == NULL) {
               return;
          }
     }
     /*
     Format the caller's text first.  (The original has no va_end();
     Borland's va_end() generates no code, so nothing is lost.)
     */
     va_start(ap,fmt);
     vsprintf(mmlogbuf,fmt,ap);
     /* the date and time, then the text itself */
     fprintf(mmlogfp,STAMPFMT,ncdate(today()),nctime(now()));
     fprintf(mmlogfp,"%s",mmlogbuf);
}

/*
The error log's counterpart of open_mmlog(): opens MMErrors.log, in the
BBS's folder, for appending in text mode, closing it first if it is
open.  Its only caller is ErrorLog(), and only when the log is closed,
so the close below is never reached in practice.  If the file cannot be
opened, errlogfp stays NULL.
*/
STATIC void
open_errorlog(void)                /* open the error log for appending     */
{
     /* start from a closed file (never true here; see above) */
     if (errlogfp != NULL) {
          close_errorlog();
     }
     /* "at": append in text mode; NULL if the file cannot be opened */
     errlogfp=fopen(ERRLOGNAM,FOPAA);
}

/*
The error log's counterpart of close_mmlog(), with an original slip: it
passes the activity log's FILE to fclose(), so the error log would stay
open (its FILE lost) and the activity log would be closed while
mmlogfp still points at it.  The only call comes from open_errorlog()
when the error log is open, which never happens (see there), so the
slip has no effect in this version.  It is kept as written.
*/
STATIC void
close_errorlog(void)               /* close the error log                  */
{
     if (errlogfp != NULL) {
          fclose(mmlogfp);         /* (sic) closes the activity log        */
          /* mark the error log closed */
          errlogfp=NULL;
     }
}

/*
Writes one entry to the error log, MMErrors.log, the same way MMLog()
writes to the activity log: the arguments work as for printf(), the
log is opened if it is closed (and the entry dropped if that fails),
and the entry starts with the date and time.  But by an original slip
the text written after the time stamp is mmlogbuf, the last entry
formatted for the activity log, not this call's text, which is
formatted into errlogbuf and then left unused.  Each error entry
therefore repeats the most recent activity log text, or has no text
at all if nothing has been written to the activity log since the module
loaded (the buffer is all zero bytes at load).  No code in the module
calls this function; it is exported (ordinal 583), so that add-ons can
use it (inferred).
*/
void EXPORT
ErrorLog(                          /* write a time-stamped error line      */
char *fmt,                         /*   printf-style format                */
...)                               /*   arguments                          */
{
     va_list ap;

     /* reopen the log if it is closed; give up quietly if that fails */
     if (errlogfp == NULL) {
          open_errorlog();
          if (errlogfp == NULL) {
               return;
          }
     }
     /* format the caller's text (no va_end(), as in MMLog()) */
     va_start(ap,fmt);
     vsprintf(errlogbuf,fmt,ap);
     /* the date and time, then the text */
     fprintf(errlogfp,STAMPFMT,ncdate(today()),nctime(now()));
     fprintf(errlogfp,"%s",mmlogbuf); /* (sic) MMLog()'s text              */
}

