/***************************************************************************
 *                                                                         *
 *   LJNLOG.C                                                              *
 *                                                                         *
 *   MajorMUD's optional settings file, WCCMMUD.INI.  The sysop writes     *
 *   lines of the form OPTION=VALUE into it (a line that starts with # is  *
 *   a comment).  The file is not shipped with the game; without it every  *
 *   option keeps its default.  load_mud_ini() runs at start-up            *
 *   (init__wccmmud in LJNGAME) and again for SYSOP RELOAD (cmd_sysop in   *
 *   LJNCMDB): it puts every setting back to its default, reads the file   *
 *   line by line and stores each known option in the variables below,     *
 *   which the rest of the game reads directly.  get_ini_value() lets      *
 *   add-ons read their own options from the same file (through            *
 *   get_mud_ini_value in LJNADDON), and edit_mud_ini() opens the file in  *
 *   the BBS's full-screen editor from the MajorMUD sysop menu ("E - Edit  *
 *   the wccmmud.ini file").  The options are described in section 3.1 of  *
 *   WCCMMUD.RLN.                                                          *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"

#define INIFILE  "wccmmud.ini"     /* the settings file, in the BBS folder */
#define DEFLOG   "wccmmud.log"     /* default activity log (LOGFILE=)      */
#define INILEN   100               /* fgets() size: 99 characters + NUL    */
#define KEYLEN   16                /* SYS_..._KEY values: 15 chars + NUL   */
#define TOPICLEN 40                /* editor title size, with its NUL      */

/* limits of the RACE_CHANGE_DURATION option, in minutes of play */
#define RACECHG_MIN     1          /* shortest allowed duration            */
#define RACECHG_MAX     720        /* longest allowed duration (12 hours)  */
#define RACECHG_DEFAULT 300        /* default duration (5 hours)           */

/*
The values of the tournament variable (TOURNAMENT_PLAY).  Tournament play
is a special mode the sysop can switch on for a contest.  Going by the
comments in the files that test it, the game then charges no evil points
(LJNEVIL), sets the largest level difference between fighting players to
100 and refuses the Lawful alignment (LJNGLOBL), and the main menu shows
a "Tournament Play enabled!" line (LJNPRMPT).  The option is not described
in WCCMMUD.RLN, and it only works together with the "A Call to Arms"
add-on (see load_mud_ini).  LJNCMDA also reads it (fights in protected
rooms, no training).  Other files either repeat TOURN_ON as a #define
of their own or compare tournament with the bare number 2.
*/
#define TOURN_UNSET 0              /* tournament: TOURNAMENT_PLAY not read */
#define TOURN_OFF   1              /*   tournament play is off             */
#define TOURN_ON    2              /*   tournament play is on              */

#define ADDON_CALLTOARMS 15L       /* "A Call to Arms" add-on (see the     */
                                   /*   names in get_addon_name, LJNUTIL)  */

/*
Declared here, before #include "majormud.h", because of the data layout.
Borland C places uninitialised variables in the order in which their
names are first declared, and majormud.h declares the public option
variables extern (for the other objects) in address order.  The file's
line buffer and INI file pointer (seg76:0016-007F) lie between kidgloves
(0014) and mmlogfile (0080).  So the uninitialised public variables from
classchg to kidgloves must be named first, then these two, and only then
majormud.h, whose declaration of mmlogfile comes next.  The seven extern
lines repeat majormud.h's declarations for that reason only; those
variables are defined further down (tested 2026-10-11: with inibuf and
inifp declared after the header, inibuf lands at seg76:01CA).  Do not
move these lines, and do not move the #include below them: the code
would still compile, but every variable would end up at the wrong place
in the data segment and the module would no longer match the original.

inibuf is get_ini_value()'s line buffer; the value it returns points into
it, so it must outlive the call.  fgets() is given INILEN (100) bytes,
but the buffer is followed by two unused bytes before inifp (seg76:007A,
007B), exactly as load_mud_ini()'s local line buffer is followed by two
unused bytes in its stack frame.  So the original most likely declared
both buffers one byte longer than the fgets() size (inferred: 101 or 102
bytes give the same layout and code).
*/
extern char classchg;
extern char tournament;
extern long maxbankbal;
extern char blanklast;
extern int logdeaths;
extern int codectwinks;
extern int kidgloves;
#ifdef GCWINNT
static char inibuf[INILEN+1];      /* get_ini_value()'s line buffer        */
#else
STATIC char inibuf[INILEN+1];      /* get_ini_value()'s line buffer        */
STATIC FILE *inifp;                /* the INI file while it is edited      */
#endif

#include "majormud.h"

STATIC void parse_ini_line(char *line);
#ifdef GCWINNT
STATIC SHORT edit_ini_done(SHORT quitex);
#else
STATIC int edit_ini_done(int quitex);
#endif

/*
The file's variables, in the order they lie in its data segment (seg76).
The first five are initialised (0000-0007); everything from classchg on is
uninitialised (0008-025C); the string literals start at seg76:025D
("TRACK_LIMITED").  Where the initialised part really ends cannot be seen,
because the uninitialised variables are zero too: these five are the
fewest that must be initialised (logsyscmds=1 and racechgdur=300 are not
zero), and the three zeros before them must then be initialised as well.
The compiler puts every variable that is not a char on an even offset, so
seg76:0005 and 000F are unused padding bytes.

Each option variable holds the option's default (the value WCCMMUD.RLN
documents) until WCCMMUD.INI says otherwise.  All of them are reset by
load_mud_ini() before the file is read, except tournament, codectwinks,
kidgloves and sysspeakkey (see load_mud_ini).  For the yes/no options, 0
means off and 1 means on.
*/
int tracklim=0;                    /* TRACK_LIMITED: log limited items     */
char exptopgang=0;                 /* EXP_IN_TOPGANG: show gang experience */
char updspeed=0;                   /* UPDATE_SPEED: 0 fastest .. 5 at boot */
char logsyscmds=1;                 /* LOG_SYSOP_COMMANDS: log SYS commands */
int racechgdur=RACECHG_DEFAULT;    /* RACE_CHANGE_DURATION, minutes 1-720  */

#ifdef GCWINNT
char classchg=0;                   /* ENABLE_CLASS_CHANGE: 1 allows it     */
char tournament=0;                 /* TOURNAMENT_PLAY: a TOURN_ value      */
long maxbankbal=0;                 /* MAXIMUM_BANK_BALANCE, copper; 0=none */
char blanklast=0;                  /* BLANK_LASTNAME_ALLOWED: 1 allows it  */
int logdeaths=0;                   /* SYS_LOG_DEATHS: log deaths, suicides */
int codectwinks=0;                 /* CODEC_OF_TWINKS (undocumented; used  */
#else
char classchg;                     /* ENABLE_CLASS_CHANGE: 1 allows it     */
char tournament;                   /* TOURNAMENT_PLAY: a TOURN_ value      */
long maxbankbal;                   /* MAXIMUM_BANK_BALANCE, copper; 0=none */
char blanklast;                    /* BLANK_LASTNAME_ALLOWED: 1 allows it  */
int logdeaths;                     /* SYS_LOG_DEATHS: log deaths, suicides */
int codectwinks;                   /* CODEC_OF_TWINKS (undocumented; used  */
#endif
                                   /*   by cmd_sysop in LJNCMDB)           */
#ifdef GCWINNT
int kidgloves=0;                   /* KID_GLOVES: refund wrong payments    */
#else
int kidgloves;                     /* KID_GLOVES: refund wrong payments    */
#endif

#ifdef GCWINNT
static FILE *inifp=NULL;           /* the INI file while it is edited      */
#else
/* inibuf (0016) and inifp (007C) lie here; see above majormud.h */
#endif

char mmlogfile[100];               /* LOGFILE: activity log (LJNLOG2.C)    */

/*
Key names from the SYS_..._KEY options.  When one is set, a sysop or
game-op also needs this BBS key (as well as the sysop key or the game-op
key) to use the matching SYSOP command (checked by cmd_sysop in LJNCMDB).
An empty string, the default, means no extra key is needed.  WCCMMUD.RLN
asks for names of 3 to 15 characters; only the upper limit is enforced.
*/
char sysrstrooms[KEYLEN];          /* SYS_RESET_ROOMS: SYS RESET           */
char sysmapkey[KEYLEN];            /* SYS_MAP_KEY: SYS MAP                 */
char sysrptkey[KEYLEN];            /* SYS_REPORT_KEY: SYS REPORT           */
char sysgotokey[KEYLEN];           /* SYS_GOTO_KEY: SYS GOTO               */
char syslightkey[KEYLEN];          /* SYS_LIGHTNING_KEY: SYS LIGHTNING     */
char sysstatkey[KEYLEN];           /* SYS_STATUS_KEY: SYS STATUS           */
char sysaddlifekey[KEYLEN];        /* SYS_ADDLIFE_KEY: GOD user ADD LIFE   */
char sysretrainkey[KEYLEN];        /* SYS_RETRAIN_KEY: GOD user RETRAIN    */
char sysalignkey[KEYLEN];          /* SYS_ALIGNMENT_KEY: GOD user GOOD ... */
char syseditevilkey[KEYLEN];       /* SYS_EDITEVIL_KEY: GOD user ADD EVIL  */
char sysjailkey[KEYLEN];           /* SYS_JAIL_KEY: GOD user JAIL          */
char sysspeakkey[KEYLEN];          /* SYS_SPEAK_KEY: GOD user SPEAK        */
char syslistuserkey[KEYLEN];       /* SYS_LISTUSER_KEY: LIST USERS/EVIL    */
char syslistlimkey[KEYLEN];        /* SYS_LISTLIMIT_KEY: LIST LIMITED      */
char sysuserinfokey[KEYLEN];       /* SYS_USERINFO_KEY: GOD user INFO ...  */
char syschangekey[KEYLEN];         /* SYS_CHANGE_KEY: GOD user CHANGE      */
char sysbufferskey[KEYLEN];        /* SYS_BUFFERS_KEY: SYS BUFFERS         */
char systoptenkey[KEYLEN];         /* SYS_TOPTEN_KEY: GOD user TOPTEN      */
char sysdisbandkey[KEYLEN];        /* SYS_DISBAND_KEY: SYS DISBAND gang    */
char sysclrsuicidekey[KEYLEN];     /* SYS_CLEARSUICIDE_KEY: CLEAR SUICIDE  */
char sysdisgangs[KEYLEN];          /* SYS_DISABLE_GANGS: SYS DISABLE gang  */

#ifdef GCWINNT
static char edtopic[TOPICLEN+1];   /* title line of the INI editor         */
#else
STATIC char edtopic[TOPICLEN+1];   /* title line of the INI editor         */
#endif

/*
Handles one line of WCCMMUD.INI.  load_mud_ini() calls it once for every
line it reads.  A line has the form OPTION=VALUE; a line that starts with
'#' is a comment and a line without an '=' is ignored.  The value is the
text after the '='; it is cut off at the first carriage return or line
feed (fgets() leaves the line end in the buffer).  Then the option name is
matched against the known options in turn, and the first match wins.
sameto() tests only whether the line begins with the option name, ignoring
case, so "logfile=x" matches LOGFILE, and a line such as "LOGFILEX=x"
would match it as well (original behaviour).  The name must start in the
first column, and no blanks are removed around the '=': a key name or the
word "on" has to follow the '=' directly (atol() does skip leading blanks).

What is done with the value depends on the option:
 * switches and numbers are read with atol() and stored in the option's
   variable; text that is not a number reads as 0.  The value is kept in
   the variable's own size, so a one-byte option keeps only the low eight
   bits (UPDATE_SPEED=256 would read as 0);
 * key names (the SYS_..._KEY options) are cut to 15 characters and
   copied into their variable;
 * TOURNAMENT_PLAY and RACE_CHANGE_DURATION have rules of their own, see
   below.
Unknown options are ignored without a message.  Nothing is returned; the
effect is on the option variables at the top of this file.
*/
STATIC void
parse_ini_line(                    /* store one OPTION=VALUE setting       */
char *line)                        /*   line as read from the INI file     */
{
     char *val,*cp;

     /* comment lines start with '#' */
     if (*line == '#') {
          return;
     }
     /* find the value: everything after the '=' */
     val=strchr(line,'=');
     if (val == NULL) {
          return;
     }
     val++;
     /* end the value at the line end (CR or LF) that fgets() kept */
     for (cp=val ; *cp != '\0' ; cp++) {
          if (*cp == '\r' || *cp == '\n') {
               *cp='\0';
          }
     }
     /* log every move of a limited item to the activity log */
     if (sameto("TRACK_LIMITED",line)) {
          tracklim=atol(val);
     }
     /*
     Name of the activity log file.  strcpy() has no bound here, but a
     line holds at most 99 characters, so the value always fits.
     */
     else if (sameto("LOGFILE",line)) {
          strcpy(mmlogfile,val);
     }
     /* show each gang's experience in the top gangs list */
     else if (sameto("EXP_IN_TOPGANG",line)) {
          exptopgang=atol(val);
     }
     /* log the SYSOP commands used inside the game */
     else if (sameto("LOG_SYSOP_COMMANDS",line)) {
          logsyscmds=atol(val);
     }
     /*
     Tournament play: "on" turns it on, any other value turns it off.  It
     is only taken the first time the file is read (while tournament is
     still TOURN_UNSET), so a SYSOP RELOAD cannot switch it: changing
     this option needs a restart of the BBS.
     */
     else if (sameto("TOURNAMENT_PLAY",line)) {
          if (tournament == TOURN_UNSET) {
               if (sameas(val,"on")) {
                    tournament=TOURN_ON;
               }
               else {
                    tournament=TOURN_OFF;
               }
          }
     }
     /* how fast the automatic database updates are applied (0-5) */
     else if (sameto("UPDATE_SPEED",line)) {
          updspeed=atol(val);
     }
     /*
     The extra BBS keys that SYSOP commands need (see the key variables at
     the top of the file).  Each value is cut to KEYLEN-1 (15) characters
     before it is copied, so it always fits its 16-byte variable.  The
     command names in the comments below come from WCCMMUD.RLN; the short
     explanations in brackets are inferred from the command names.

     (sic) The cut writes a zero byte at val[15] even when the value is
     shorter.  Normally that byte is still inside the line buffer, but
     the '=' found by strchr() may come late in a long line, and then
     val[15] lies past the end of load_mud_ini()'s 101-byte buffer, in
     its stack frame (its file pointer, saved BP or return address).
     Only the sysop can write WCCMMUD.INI (directly or with the sysop
     menu's editor), so the risk is a crash from a malformed line, not
     an attack from players.  A fixed version would cut only when
     strlen(val) >= KEYLEN.
     */
     /* key for the sysop MAP command (show a map) */
     else if (sameto("SYS_MAP_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysmapkey,val);
     }
     /* key for the sysop REPORT command */
     else if (sameto("SYS_REPORT_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysrptkey,val);
     }
     /* key for the sysop GOTO command (move to a room) */
     else if (sameto("SYS_GOTO_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysgotokey,val);
     }
     /* key for the sysop LIGHTNING command */
     else if (sameto("SYS_LIGHTNING_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(syslightkey,val);
     }
     /* key for the sysop STATUS command */
     else if (sameto("SYS_STATUS_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysstatkey,val);
     }
     /* key for the sysop RESET command (reset the rooms) */
     else if (sameto("SYS_RESET_ROOMS",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysrstrooms,val);
     }
     /* key for GOD <user> ADD LIFE (give a player an extra life) */
     else if (sameto("SYS_ADDLIFE_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysaddlifekey,val);
     }
     /* key for GOD <user> RETRAIN */
     else if (sameto("SYS_RETRAIN_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysretrainkey,val);
     }
     /* key for GOD <user> GOOD/SAINT/NEUTRAL/LAWFUL/UNLAWFUL */
     else if (sameto("SYS_ALIGNMENT_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysalignkey,val);
     }
     /* key for GOD <user> ADD EVIL (change a player's evil points) */
     else if (sameto("SYS_EDITEVIL_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(syseditevilkey,val);
     }
     /* key for GOD <user> JAIL */
     else if (sameto("SYS_JAIL_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysjailkey,val);
     }
     /* key for GOD <user> SPEAK (not reset by load_mud_ini, see there) */
     else if (sameto("SYS_SPEAK_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysspeakkey,val);
     }
     /* key for the LIST USERS, LIST EVIL and LIST GANG commands */
     else if (sameto("SYS_LISTUSER_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(syslistuserkey,val);
     }
     /* key for the LIST LIMITED_ITEMS command */
     else if (sameto("SYS_LISTLIMIT_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(syslistlimkey,val);
     }
     /* key for the GOD <user> commands that show a player's details */
     else if (sameto("SYS_USERINFO_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysuserinfokey,val);
     }
     /* key for GOD <user> CHANGE (change a player's name or sex) */
     else if (sameto("SYS_CHANGE_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(syschangekey,val);
     }
     /* key for GOD <user> ENABLE/DISABLE TOPTEN */
     else if (sameto("SYS_TOPTEN_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(systoptenkey,val);
     }
     /* key for the sysop DISBAND <gang> command (normally sysop only) */
     else if (sameto("SYS_DISBAND_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysdisbandkey,val);
     }
     /* key for the sysop BUFFERS command */
     else if (sameto("SYS_BUFFERS_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysbufferskey,val);
     }
     /* key for GOD <user> CLEAR SUICIDE */
     else if (sameto("SYS_CLEARSUICIDE_KEY",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysclrsuicidekey,val);
     }
     /*
     Largest bank balance allowed, in copper (0 means no limit).  Any
     excess is taken from the account without a warning (WCCMMUD.RLN).
     */
     else if (sameto("MAXIMUM_BANK_BALANCE",line)) {
          maxbankbal=atol(val);
     }
     /* let characters from before 1.1u change their class too */
     else if (sameto("ENABLE_CLASS_CHANGE",line)) {
          classchg=atol(val);
     }
     /* allow characters with no last name */
     else if (sameto("BLANK_LASTNAME_ALLOWED",line)) {
          blanklast=atol(val);
     }
     /*
     Minutes of play in which a race change is allowed, kept to the range
     RACECHG_MIN to RACECHG_MAX (1-720); a value outside it is replaced by
     the nearest limit.
     */
     else if (sameto("RACE_CHANGE_DURATION",line)) {
          racechgdur=atol(val);
          if (racechgdur < RACECHG_MIN) {
               racechgdur=RACECHG_MIN;
          }
          else if (racechgdur > RACECHG_MAX) {
               racechgdur=RACECHG_MAX;
          }
     }
     /* undocumented; read by cmd_sysop (LJNCMDB) */
     else if (sameto("CODEC_OF_TWINKS",line)) {
          codectwinks=atol(val);
     }
     /* log player deaths, rerolls and suicides */
     else if (sameto("SYS_LOG_DEATHS",line)) {
          logdeaths=atol(val);
     }
     /*
     Hand back items or coins when a purchase from an NPC is paid
     wrongly (added in version 1.11p, WCCMMSYS.REL).  Read by the action
     code in LJNSPEC.
     */
     else if (sameto("KID_GLOVES",line)) {
          kidgloves=atol(val);
     }
     /* BBS key for SYS DISABLE and SYS ENABLE of a gang */
     else if (sameto("SYS_DISABLE_GANGS",line)) {
          val[KEYLEN-1]='\0';
          strcpy(sysdisgangs,val);
     }
}

/*
Loads (or reloads) the MajorMUD settings from WCCMMUD.INI.  Called once by
init__wccmmud (LJNGAME) at start-up and by the SYSOP RELOAD command
(cmd_sysop, LJNCMDB).

First the settings are put back to their defaults, so that an option the
sysop has removed from the file stops applying (four settings are left
out of this; see the comments below).  Then each line of the file is
handed to parse_ini_line().  The file is optional: without it every
option keeps its default.  It is read in text mode, so DOS line ends
arrive as a single line feed, and in pieces of at most 99 characters:
fgets() returns a longer line in several pieces, and each piece is parsed
as a line of its own (standard C library behaviour).

Afterwards the add-ons get the chance to read their own options
(call_addon_ini_hooks, LJNADDON), and tournament play is settled: it
stays on only when the sysop has activated the "A Call to Arms" add-on.
Nothing is returned; the result is the option variables at the top of
this file.
*/
void
load_mud_ini(void)                 /* read the settings from WCCMMUD.INI   */
{
     FILE *fp;
     char buf[INILEN+1];
#ifndef GCWINNT

#endif
     /* open the file first; a missing file just means "all defaults" */
     fp=fopen(INIFILE,FOPRA);
     /* gang disabling and room resets need no extra key by default */
     sysdisgangs[0]='\0';
     sysrstrooms[0]='\0';
     /* the activity log goes to WCCMMUD.LOG unless LOGFILE= says else */
     strcpy(mmlogfile,DEFLOG);
     /*
     No extra BBS key for the other SYSOP commands either.  (sic) The
     list leaves out sysspeakkey: once SYS_SPEAK_KEY has been read it
     stays in force until the BBS is restarted, even if a RELOAD finds
     the option gone.
     */
     sysmapkey[0]='\0';
     sysrptkey[0]='\0';
     sysgotokey[0]='\0';
     syslightkey[0]='\0';
     sysstatkey[0]='\0';
     sysaddlifekey[0]='\0';
     sysalignkey[0]='\0';
     syseditevilkey[0]='\0';
     sysjailkey[0]='\0';
     sysretrainkey[0]='\0';
     syslistuserkey[0]='\0';
     syslistlimkey[0]='\0';
     sysuserinfokey[0]='\0';
     syschangekey[0]='\0';
     sysbufferskey[0]='\0';
     systoptenkey[0]='\0';
     sysdisbandkey[0]='\0';
     sysclrsuicidekey[0]='\0';
     /*
     The other defaults, as WCCMMUD.RLN documents them.  codectwinks,
     kidgloves and tournament are not reset here, so after a SYSOP
     RELOAD they keep their old values when the option has been taken
     out of the file (original behaviour; tournament is meant to be
     settled once, see below).
     */
     logsyscmds=1;                 /* SYSOP commands are logged            */
     racechgdur=RACECHG_DEFAULT;   /* 5 hours of play for race changes     */
     classchg=0;                   /* no class changes                     */
     tracklim=0;                   /* limited items are not tracked        */
     exptopgang=0;                 /* top gangs list without experience    */
     updspeed=0;                   /* database updates at full speed       */
     maxbankbal=0L;                /* no limit on bank balances            */
     blanklast=0;                  /* a last name is required              */
     logdeaths=0;                  /* deaths are not logged                */
     /*
     Read and apply the file line by line.  fgets() returns NULL at the
     end of the file (or on a read error), which just skips the line.
     */
     if (fp != NULL) {
          while (!feof(fp)) {
               if (fgets(buf,INILEN,fp) != NULL) {
                    /* fgets() already ends the text; this is a safeguard */
                    buf[INILEN-1]='\0';
                    parse_ini_line(buf);
               }
          }
          fclose(fp);
     }
     /* let each registered add-on read its own options */
     call_addon_ini_hooks();
     /*
     Tournament play needs the "A Call to Arms" add-on.  Without the
     option, or without an activation code for that add-on (checked
     against the BBS registration number by is_addon_activated), it is
     off.  This also fixes tournament at TOURN_OFF or TOURN_ON for good,
     which is why parse_ini_line() accepts the option only once.
     */
#ifdef GCWINNT
     if (tournament == TOURN_UNSET) {
          tournament=TOURN_OFF;
     }
     else if (tournament == TOURN_ON && !is_addon_activated(ADDON_CALLTOARMS)) {
#else
     if (tournament == TOURN_UNSET
      || (tournament == TOURN_ON && !is_addon_activated(ADDON_CALLTOARMS))) {
#endif
          tournament=TOURN_OFF;
     }
}

/*
Looks up one option in WCCMMUD.INI for an add-on (called through
get_mud_ini_value, export 8, in LJNADDON).  The file is read again from
the start, so the add-on sees the file as it is now, not as it was when
load_mud_ini() last ran.  The first line that begins with the option name
(sameto(), so case does not matter and a longer name also matches) gives
the result: a pointer to the text after the '=' with the line end removed.
Returns NULL when the file, the option or its '=' is missing.  The text
lies in a static buffer (inibuf), so it is only valid until the next
call.  Lines are read in pieces of at most 99 characters.
*/
char *
get_ini_value(                     /* read one option's value from the INI */
char *key)                         /*   option name, e.g. "KID_GLOVES"     */
{
     FILE *fp;
     char *val,*cp;

     /* the file is optional; if it is missing there is no value */
     fp=fopen(INIFILE,FOPRA);
     if (fp != NULL) {
          /* look at the file line by line until the option is found */
          while (!feof(fp)) {
               if (fgets(inibuf,INILEN,fp) != NULL) {
                    inibuf[INILEN-1]='\0';
                    if (sameto(key,inibuf)) {
                         /* found: the value is everything after '=' */
                         val=strchr(inibuf,'=');
                         if (val != NULL) {
                              val++;
                              /* cut off the line end fgets() kept */
                              for (cp=val ; *cp != '\0' ; cp++) {
                                   if (*cp == '\r' || *cp == '\n') {
                                        *cp='\0';
                                   }
                              }
                         }
                         /* val is NULL here when the line has no '=' */
                         fclose(fp);
                         return(val);
                    }
               }
          }
          fclose(fp);
     }
     /* no file, or no line starts with the option name */
     return(NULL);
}

/*
The "whndun" routine of the full-screen editor that edit_mud_ini() starts
on WCCMMUD.INI: the BBS calls it when the sysop leaves the editor.  quitex
is 0 when the sysop saved the text and ED_QUITEX (256, MAJORBBS.H) when
the edit was abandoned.

The user is given back to MajorMUD's own input state.  On a save, the
edited text (it lives in the user's volatile data area, vdaptr) replaces
the contents of WCCMMUD.INI: the editor's carriage returns are turned
into line feeds first, and the file is written in text mode, so DOS
stores each line feed as CR LF.  Either way the sysop then sees the sysop
menu prompt again.  The new settings take effect at the next SYSOP
RELOAD, as WCCMMSYS.NOT explains.

Always returns 1, which tells the editor "done; I have restored my state
and prompted the user" (Developer's Guide, bgnedt()).
*/
#ifdef GCWINNT
STATIC SHORT
edit_ini_done(                     /* save the edited INI, back to the menu*/
SHORT quitex)                      /*   0 = save, ED_QUITEX = abandoned    */
#else
STATIC int
edit_ini_done(                     /* save the edited INI, back to the menu*/
int quitex)                        /*   0 = save, ED_QUITEX = abandoned    */
#endif
{
     char *cp;

     /*
     Tell a client program that the editor has ended (the code 0x90 is
     sent only when the module runs under the TCP/IP sub-BBS client; its
     meaning is inferred, see LJNSUPP.C), and give the user back to
     MajorMUD's input state (mudstt is the state number register_module()
     gave the module).

     (sic) Only the state is restored here; the substate is left as the
     editor set it, although the Developer's Guide asks a whndun routine
     to restore both (32:08DB-08F0 writes only usrptr->state).  What the
     leftover substate does is unknown.
     */
     send_screen_end_code(usrnum);
     usrptr->state=mudstt;
     /* a save (quitex == 0): rewrite the file from the edited text */
     if (quitex == 0) {
          inifp=fopen(INIFILE,FOPWA);
          if (inifp != NULL) {
               /* the editor ends lines with CR; text files want LF */
               for (cp=vdaptr ; *cp != '\0' ; cp++) {
                    if (*cp == '\r') {
                         *cp='\n';
                    }
               }
               /*
               Write the text.  cp now points at the text's NUL, so cp[-1]
               is its last character: an extra line end is added only when
               the text does not already end with one.
               (sic) The format's own "\n" is written in both cases, so
               the file always gets one more line end than the text had,
               which is a blank last line when the text ended in a line
               end (inferred: the editor normally ends its text that way).
               For an empty text cp[-1] is the byte just before the
               volatile data area; the read is harmless.
               */
               fprintf(inifp,"%s%s\n",vdaptr,cp[-1] == '\n' ? "" : "\n");
               fclose(inifp);
          }
     }
     /*
     Show the sysop menu prompt again ("[MAJORMUD Sysop]: ", then the
     colours back to normal) and send it to the sysop's screen.  An
     abandoned edit leaves the file untouched.
     */
     prf("\r" PROMPT_SYSOP);
     prf(ANSI_NORMAL);
     tell_user(usrnum);            /* send the prompt to the sysop         */
     return(1);
}

/*
The sysop menu's "E - Edit the wccmmud.ini file" (called from
ljngame_sttrou, LJNGAME).  Loads WCCMMUD.INI into the user's volatile data
area and starts the BBS's full-screen editor on it; edit_ini_done() saves
the result when the sysop leaves the editor.  Without the file the editor
starts with an empty text.

The text must fit in the volatile data area (vdasiz bytes; MajorMUD
itself asks for at least 1961 bytes with dclvda(), see LJNBULL.C).  That
is why WCCMMSYS.NOT warns that only a small file can be edited here: a
longer file is cut off when it is loaded, and saving then replaces the
file with only the part that fitted, so the rest is lost.  The editor
title is the file name.  Returns nothing; the editor takes over the
channel until the sysop leaves it.
*/
void
edit_mud_ini(void)                 /* edit WCCMMUD.INI in the BBS editor   */
{
     int nread;

     /* tell a sub-BBS client that a full-screen editor starts (code 0x91) */
     send_screen_start_code(usrnum);
     inifp=fopen(INIFILE,FOPRA);
     if (inifp != NULL) {
          /* read as much of the file as fits, always NUL-terminated */
          setmem(vdaptr,vdasiz,0);
          nread=fread(vdaptr,1,vdasiz,inifp);
          /*
          (sic) When the file fills the whole area, nread is vdasiz and
          this writes one zero byte just past the user's volatile data
          area (the line after it then ends the text one byte earlier).
          */
          vdaptr[nread]='\0';
          vdaptr[vdasiz-1]='\0';
          fclose(inifp);
     }
     else {
          /* no file yet: start with an empty text */
          vdaptr[0]='\0';
     }
     /*
     Start the editor: text buffer and its size, the title (the file
     name) and its size, the routine to call when the sysop leaves, and
     no special editor flags (0).  The BBS takes over the channel from
     here.
     */
     strcpy(edtopic,INIFILE);
     (*bgnedt)(vdasiz,vdaptr,TOPICLEN,edtopic,edit_ini_done,0);
}
