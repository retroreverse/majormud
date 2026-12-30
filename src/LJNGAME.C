/***************************************************************************
 *                                                                         *
 *   LJNGAME.C                                                             *
 *                                                                         *
 *   The heart of MajorMUD: the module's entry points and the kernel       *
 *   callbacks of the game.  init__wccmmud() is called once when the BBS   *
 *   starts: it reads the configuration (reload__wccmmud(), which the      *
 *   sysop can also run again later), opens the message files and the 16   *
 *   Btrieve data files, allocates the shared buffers and per-channel      *
 *   tables that the rest of the module uses, checks the activation code   *
 *   and the registration number, registers the module with the kernel     *
 *   and hooks the kernel's system cycle (majormud_syscyc()).              *
 *   ljngame_finrou() closes everything at shutdown.                       *
 *                                                                         *
 *   The kernel callbacks of struct module follow: ljngame_lonrou() at     *
 *   logon, ljngame_sttrou() for every line a player types (the entry      *
 *   menu, character creation, the sysop menu with its activation and      *
 *   add-on codes, and play itself), ljngame_stsrou() for status events    *
 *   such as character-mode input, ljngame_injrou() for messages injected  *
 *   from other channels, ljngame_lofrou() and ljngame_huprou() at logoff  *
 *   and hang-up, ljngame_mcurou() for the midnight cleanup and            *
 *   ljngame_dlarou() when the BBS deletes an account.                     *
 *                                                                         *
 *   Character creation and editing use the kernel's full-screen data      *
 *   entry (ljnvfy(), ljndun(), edit_character_stats()).  The polling      *
 *   routines pace the background work while players are in the game.  At  *
 *   the end of the file are the helpers for mail to the sysop, internal   *
 *   error reports, the sysop console status line, the demo checks and     *
 *   the registration-number list (is_bturno_listed()).                    *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "fsdbbs.h"
#include "gme.h"
#include "filexfer.h"
#include "oprlow.h"
#define LJNGAME_C                  /* majormud.h: this file defines topten */
                                   /*   (see topten below)                 */
#include "majormud.h"
#include "wccmmud.h"
#include "wcctext.h"

#ifdef GCWINNT
#define MUDVERSION "1.11p-WG3NT"   /* version shown at logon and in mail   */
#else
/*
Compiler options.  The file is built with the SDK's MAKDLL.CFG options.
The original's code shows two of those optimisations off for the second
half of the file:

  * from ljngame_sttrou() (3:49A2) on: no dead-code elimination (-Ob);
    the code keeps the unreachable jumps the jump optimiser leaves behind;
  * from the function after it on: also no global register allocation
    (-Oe); functions save only the registers they use.

Nothing in the source asked for that.  ljngame_sttrou() is too large for
BC 4.52's global register allocation (its working tables would pass
64 KB), so the compiler quietly gives up and switches both optimisations
off for the rest of the file.  A copy of the compiler with that check
disabled compiles ljngame_sttrou() and every later function differently.
LJNCMDB.C and LJNSPELL.C show the same after their largest functions.
The two lines below change no byte.  They are kept so that the file
states the options its last part is built with, and so that the later
functions keep the original's code even if ljngame_sttrou() is changed
and becomes small enough.  They change only code, never data.
*/

#define MUDVERSION "1.11p-WG"      /* version shown at logon and in mail   */
#endif

/*
Field numbers of the character editor's full-screen data entry template
(statflds[] below), as passed to fsdnan(), fsdord() and the field verify
routine ljnvfy(), and used to index fsdscb->flddat[].
*/
#define SF_FIRSTNAME   0           /* LOCALNAME: the given (first) name    */
#define SF_LASTNAME    1           /* LASTNAME: the family (last) name     */
#define SF_RACE        2           /* RACE (shown, not editable)           */
#define SF_CLASS       3           /* CLASS (shown, not editable)          */
#define SF_BASE_STR    4           /* strength: race minimum               */
#define SF_MAX_STR     5           /*   race maximum                       */
#define SF_TOT_STR     6           /*   the value chosen                   */
#define SF_BASE_INT    7           /* intellect: race minimum              */
#define SF_MAX_INT     8           /*   race maximum                       */
#define SF_TOT_INT     9           /*   the value chosen                   */
#define SF_BASE_WIL    10          /* willpower ("WISDOM"): race minimum   */
#define SF_MAX_WIL     11          /*   race maximum                       */
#define SF_TOT_WIL     12          /*   the value chosen                   */
#define SF_BASE_AGI    13          /* agility: race minimum                */
#define SF_MAX_AGI     14          /*   race maximum                       */
#define SF_TOT_AGI     15          /*   the value chosen                   */
#define SF_BASE_HEA    16          /* health: race minimum                 */
#define SF_MAX_HEA     17          /*   race maximum                       */
#define SF_TOT_HEA     18          /*   the value chosen                   */
#define SF_BASE_CHA    19          /* charm: race minimum                  */
#define SF_MAX_CHA     20          /*   race maximum                       */
#define SF_TOT_CHA     21          /*   the value chosen                   */
#define SF_HAIRLEN     22          /* hair length (hairlengths[])          */
#define SF_HAIRCOL     23          /* hair colour (haircolors[])           */
#define SF_EYECOL      24          /* eye colour (eyecolors[])             */
#define SF_SAVE        25          /* SAVE / EDIT / QUIT                   */

/*
Record of the demo check (check_demo_days_left()): the BBS general file
(genbb) key "name" + "module name" and the date the demo was started.
*/
struct demorec {                   /* genbb record of the demo start date  */
     char name[30];                /* +0x00  record name                   */
     char modnam[30];              /* +0x1E  module name                   */
#ifdef GCWINNT
     USHORT date;                  /* +0x3C  date the demo started         */
#else
     unsigned date;                /* +0x3C  date the demo started         */
#endif
};

/*
Book-keeping of ljngame_mcurou() for the ten gang houses (GH_RED to
GH_WHITE).  The midnight cleanup finds each house's deed holder among the
players, collects the house tax from his bank account, and records here
whether the house stays open or is cleared.  Slot 0 is not used.
*/
struct ghouse {                    /* one gang house, 62 bytes             */
     int flags;                    /*   bit 0: evicted (tax not paid);     */
                                   /*   bit 1: tax paid                    */
     char leader[30];              /*   user-id of the deed holder         */
     char gang[20];                /*   the holder's gang name             */
     unsigned long tax;            /*   tax due, in copper (inferred)      */
     int nitems;                   /*   visible items swept from the house */
     int nhidden;                  /*   hidden items swept from the house  */
     int occupied;                 /*   1 = a deed holder was found (and   */
                                   /*   has not failed to pay), 0 = the    */
                                   /*   house has no holder                */
};

/* key 0 of WCCBANKS (bankbooks), as the bankbook functions build it   */
struct bankkey {                   /* 34 bytes (setmem() size 0x22)        */
     char userid[30];              /*   owner's user-id                    */
     long bank;                    /*   bank's shop number                 */
};

/*
Test used by ljngame_mcurou() on an entry g of its gang house table: true
when the house is to be treated as closed.  That is the case when the
holder was evicted (bit 0 of flags), or the tax-paid test passes, or the
house has no holder (occupied is 0: nobody holds its deed, or the holder
could not pay).
(sic) The middle test is written !flags&2 in the original, which C reads
as (!flags)&2.  That is 0 for every value, so the tax-paid bit is never
examined and only the other two tests count.  Kept as it is.
*/
#define HOUSE_CLOSED(g) ((g).flags&1 || !(g).flags&2 || (g).occupied == 0)

/*
Empty slot i of the visible items, or of the hidden items, of room rm and
mark the cached room record changed so that it is written back.  Both
macros are statements: they are used inside braces.  The room fields are
the item number, its charges (-1 = none) and the number of extra copies.
*/
#define EMPTY_ROOM_ITEM(rm,i) \
     (rm)->changed=1; \
     (rm)->items[i]=0L; \
     (rm)->itemuses[i]=-1; \
     (rm)->itemcounts[i]=0
#define EMPTY_ROOM_HIDDEN(rm,i) \
     (rm)->changed=1; \
     (rm)->hiditems[i]=0L; \
     (rm)->hiduses[i]=-1; \
     (rm)->hidcounts[i]=0

/*
Move the item of visible slot i of room rm into the free hidden slot k:
the item number, its charges and its extra copies go over, the visible
slot is emptied and the room record is marked changed.  A statement list,
used inside braces.
*/
#define HIDE_ITEM(rm,i,k) \
     (rm)->changed=1; \
     (rm)->hiditems[k]=(rm)->items[i]; \
     (rm)->hiduses[k]=(rm)->itemuses[i]; \
     (rm)->hidcounts[k]=(rm)->itemcounts[i]; \
     (rm)->items[i]=0L; \
     (rm)->itemuses[i]=-1; \
     (rm)->itemcounts[i]=0

/*--- prototypes of the file's own (STATIC) functions, in code order ------*/

/* module start-up */
STATIC char *format_mudcharinfo(void);
STATIC void read_subbbs_option(void);

/* character creation */
STATIC void display_cp_to_distribute(struct player *plr,int used);

/* per-channel input buffers and the sysop menu */
STATIC char *get_pool_buffer(void);
STATIC void release_pool_buffer(char *buf);
STATIC void prompt_addon_code(void);
STATIC char check_key_disabled(struct usracc *uap);

/* end of file: compiled without -Oe */
STATIC char check_wccknows_file(void);
STATIC char is_bturno_listed_lead0(void);

/*--- the file's variables, in the order of its data segment (seg36) ------*/

/*
The order of the declarations below is fixed by the original data segment
and must not change.  Variables without "static" are shared with the rest
of the module through the extern declarations in MAJORMUD.H; the static
ones are used by this file only.  Initialised variables come first
(seg36:0000-0567).  Every initial value is the byte the original data
segment holds; most are zero or NULL because init__wccmmud() fills in the
real value when the BBS starts.
*/

/* version strings */
#ifdef GCWINNT
char *mudver=MUDVERSION " (Dec 30 2005 14:20:26)"; /* full version         */
#else
char *mudver=MUDVERSION " (Dec 30 2005 14:20:05)"; /* full version         */
#endif
                                   /*   (the original probably built it    */
                                   /*   with __DATE__ and __TIME__)        */
static char *shortver=MUDVERSION;  /* version for the USRLOGIN greeting    */

/* global switches and shared scratch buffers */
int maxnamelen=0;                  /* longest first+last name: set by      */
                                   /*   LJNSUPP, a column width in LJNDISP */
char devmode=0;                    /* 1 = the developers' own BBS: shows   */
                                   /*   debug output (set from bturno)     */
char recovflag=0;                  /* 1 = WCCRECOV.FLG exists: recover     */
                                   /*   the buffers on start-up            */
char subbbs=0;                     /* 1 = TCP/IP SUBBBS option is not NO   */
char *recbuf=NULL;                 /* scratch buffer for any record        */
struct player *userbuf=NULL;       /* scratch WCCUSERS record buffer       */
static int recbufsiz=0;            /* size of recbuf (largest record)      */
static int userbufsiz=0;           /* size of userbuf (a player record)    */
char arenasafe=1;                  /* 1 = arena rooms in normal mode       */
                                   /*   (death does not count), 0 =        */
                                   /*   combat mode; a CMD_SYSOP switch    */
#ifdef GCWINNT
USHORT dbcorrupt=0;                /* nonzero: repair the database (never  */
#else
int dbcorrupt=0;                   /* nonzero: repair the database (never  */
#endif
                                   /*   set by any code in 1.11p)          */
int nmonqref=0;                    /* entries used in monqref[]            */
struct monqref *monqref=NULL;      /* known-monster quick list (2000)      */
static char *pendinput=NULL;       /* points at the kernel's input[]       */
                                   /*   while a typed line waits to be     */
                                   /*   copied into ustate.lastinput       */
#ifdef GCWINNT
static struct message *mailmsg=NULL; /* mail being built (send_mail)        */
#else
static struct oldmsg *mailmsg=NULL; /* mail being built (send_mail)        */
#endif
static int gamestatus=0;           /* last code given to                   */
                                   /*   update_sysop_status()              */
struct usrflags *uflags=NULL;      /* per-channel flags, uflags[usrnum]    */
struct usrstate *ustate=NULL;      /* per-channel state, ustate[usrnum]    */

#ifdef GCWINNT
/* message files (opnmsg) and Btrieve data files (dfaOpen) */
#else
/* message files (opnmsg) and Btrieve data files (opnbtv) */
#endif
FILE *mudmb=NULL;                  /* WCCMMUD.MCV, the main messages       */
FILE *textmb=NULL;                 /* WCCTEXT.MCV, menus and texts         */
FILE *helpmb=NULL;                 /* WCCMMHLP.MCV, the HELP topics        */
#ifdef GCWINNT
DFAFILE *racebb=NULL;              /* WCCRACE.DAT, races                   */
DFAFILE *classbb=NULL;             /* WCCCLASS.DAT, classes                */
DFAFILE *userbb=NULL;              /* WCCUSERS.DAT, characters             */
DFAFILE *roombb=NULL;              /* WCCMP001.DAT, rooms                  */
DFAFILE *shopbb=NULL;              /* WCCSHOPS.DAT, shops                  */
DFAFILE *itembb=NULL;              /* WCCITEMS.DAT, items                  */
DFAFILE *itownbb=NULL;             /* WCCITOWN.DAT, limited-item owners    */
DFAFILE *spellbb=NULL;             /* WCCSPELS.DAT, spells                 */
DFAFILE *knmonbb=NULL;             /* WCCKNMSR.DAT, known monsters         */
DFAFILE *acmonbb=NULL;             /* WCCACMSR.DAT, active monsters        */
DFAFILE *bankbb=NULL;              /* WCCBANKS.DAT, bankbooks              */
DFAFILE *msgbb=NULL;               /* WCCMSG.DAT, game message texts       */
DFAFILE *gangbb=NULL;              /* WCCGANGS.DAT, gangs                  */
DFAFILE *textbb=NULL;              /* WCCTEXT.DAT, text blocks             */
DFAFILE *actbb=NULL;               /* WCCACTS.DAT, social actions          */
DFAFILE *vacnbb=NULL;              /* WCCVACN.DAT, or NULL if the file     */
#else
BTVFILE *racebb=NULL;              /* WCCRACE.DAT, races                   */
BTVFILE *classbb=NULL;             /* WCCCLASS.DAT, classes                */
BTVFILE *userbb=NULL;              /* WCCUSERS.DAT, characters             */
BTVFILE *roombb=NULL;              /* WCCMP001.DAT, rooms                  */
BTVFILE *shopbb=NULL;              /* WCCSHOPS.DAT, shops                  */
BTVFILE *itembb=NULL;              /* WCCITEMS.DAT, items                  */
BTVFILE *itownbb=NULL;             /* WCCITOWN.DAT, limited-item owners    */
BTVFILE *spellbb=NULL;             /* WCCSPELS.DAT, spells                 */
BTVFILE *knmonbb=NULL;             /* WCCKNMSR.DAT, known monsters         */
BTVFILE *acmonbb=NULL;             /* WCCACMSR.DAT, active monsters        */
BTVFILE *bankbb=NULL;              /* WCCBANKS.DAT, bankbooks              */
BTVFILE *msgbb=NULL;               /* WCCMSG.DAT, game message texts       */
BTVFILE *gangbb=NULL;              /* WCCGANGS.DAT, gangs                  */
BTVFILE *textbb=NULL;              /* WCCTEXT.DAT, text blocks             */
BTVFILE *actbb=NULL;               /* WCCACTS.DAT, social actions          */
BTVFILE *vacnbb=NULL;              /* WCCVACN.DAT, or NULL if the file     */
#endif
                                   /*   does not exist                     */

int devlevel=1;                    /* sysop command level (meaning inf):   */
                                   /*   CMD_SYSOP tests for 1 and 2        */
#ifdef GCWINNT
static long sparestate=0L;         /* never referenced; 4 zero bytes of    */
#else
static long unused_0084=0L;        /* never referenced; 4 zero bytes of    */
#endif
                                   /*   unknown type                       */

/*
The module's interface block.  init__wccmmud() copies the module name
from WCCMMUD.MDF into descrp and hands the block to register_module(); the
kernel then calls these routines for the game's channels.
*/
struct module mudmodule={          /* module interface block               */
     "",                           /*   name, from WCCMMUD.MDF at init     */
     ljngame_lonrou,               /*   user logon supplemental routine    */
     ljngame_sttrou,               /*   input routine if selected          */
     ljngame_stsrou,               /*   status-input routine if selected   */
     ljngame_injrou,               /*   "injoth" routine for this module   */
     ljngame_lofrou,               /*   user logoff supplemental routine   */
     ljngame_huprou,               /*   hangup (lost carrier) routine      */
     ljngame_mcurou,               /*   midnight cleanup routine           */
     ljngame_dlarou,               /*   delete-account routine             */
     ljngame_finrou                /*   finish-up (sys shutdown) routine   */
};

/*
Full-screen data entry (FSD) template of the character editor: one field
per stat (base, maximum and total for each of the six), the hair and eye
choices, and SAVE / EDIT / QUIT.  init__wccmmud() and
edit_character_stats() pass it to fsdroom().  The spelling "Chesnut" is
the original's.
*/
static char statflds[]=
     "LOCALNAME() "
     "LASTNAME() "
     "RACE "
     "CLASS "
     "BASE_STR "
     "MAX_STR "
     "TOT_STR(MIN=10, MAX=250) "
     "BASE_INT "
     "MAX_INT "
     "TOT_INT(MIN=10, MAX=250) "
     "BASE_WISDOM "
     "MAX_WISDOM "
     "TOT_WISDOM(MIN=10, MAX=250) "
     "BASE_AGIL "
     "MAX_AGIL "
     "TOT_AGIL(MIN=10, MAX=250) "
     "BASE_HEALTH "
     "MAX_HEALTH "
     "TOT_HEALTH(MIN=10, MAX=250) "
     "BASE_CHAR "
     "MAX_CHAR "
     "TOT_CHAR(MIN=10, MAX=250) "
     "HAIR_LEN(ALT=None ALT=Short ALT=Shoulder-Length ALT=Long "
     "ALT=Waist-length ALT=Ankle-Length MULTICHOICE) "
     "HAIR_COL(ALT=Black ALT=White ALT=Silver ALT=Red ALT=Brown "
     "ALT=Dark-Brown ALT=Blonde ALT=Green ALT=Blue ALT=Grey MULTICHOICE) "
     "EYE_COL(ALT=Black ALT=Crimson ALT=Yellow ALT=Pale-Blue ALT=Sea-Blue "
     "ALT=Dark-Blue ALT=Grey-Blue ALT=Slate-Grey ALT=Bright-Green "
     "ALT=Forest-Green ALT=Pale-Green ALT=Chesnut-Brown ALT=Dark-Brown "
     "ALT=Hazel ALT=Violet ALT=Lavender ALT=Golden MULTICHOICE) "
     "SAVE(ALT=SAVE ALT=EDIT ALT=QUIT MULTICHOICE)";

/*
sprintf() format of the editor's initial answers, in the field order of
statflds[]; each %c is the separator character between two answers
(edit_character_stats()).
*/
static char statanss[]=
     "LOCALNAME=%s%c"
     "LASTNAME=%s%c"
     "RACE=%s%c"
     "CLASS=%s%c"
     "BASE_STR=%d%c"
     "MAX_STR=%d%c"
     "TOT_STR=%d%c"
     "BASE_INT=%d%c"
     "MAX_INT=%d%c"
     "TOT_INT=%d%c"
     "BASE_WISDOM=%d%c"
     "MAX_WISDOM=%d%c"
     "TOT_WISDOM=%d%c"
     "BASE_AGIL=%d%c"
     "MAX_AGIL=%d%c"
     "TOT_AGIL=%d%c"
     "BASE_HEALTH=%d%c"
     "MAX_HEALTH=%d%c"
     "TOT_HEALTH=%d%c"
     "BASE_CHAR=%d%c"
     "MAX_CHAR=%d%c"
     "TOT_CHAR=%d%c"
     "HAIR_LEN=%s%c"
     "HAIR_COL=%s%c"
     "EYE_COL=%s%c"
     "SAVE=%s%c";

/* activation and demo state, set at start-up */
static char *activation=NULL;      /* the ACTIVATE option text, checked    */
                                   /*   by check_activation_code()         */
char demomode=0;                   /* 1 = demo: play and sysop commands    */
                                   /*   limited                            */
char demodated=0;                  /* 1 = demo with an expiry date         */
#ifdef GCWINNT
USHORT bootmin=0;                  /* minute of the day the BBS started    */
#else
unsigned bootmin=0;                /* minute of the day the BBS started    */
#endif

/* game entry */
static char fullogged=0;           /* 1 = "Too many users" already sent    */
                                   /*   to internal_error(), so it is      */
                                   /*   reported only once                 */
static int nplaying=1;             /* players already in the game when     */
                                   /*   the last one entered; scales the   */
                                   /*   polling work (inf)                 */

#ifdef GCWINNT
/*
Uninitialised variables, in declaration order.
*/
#else
/*
The rest of the data segment (seg36:0568-37F9) is all zero.  The variables
up to seg36:0E09 sit in the order of the functions that use them, which is
where Borland C places a function's static variables, so in the original
most of them were probably statics inside those functions (inferred; the
bytes are the same either way).  They are declared here at file scope,
each with an explicit zero: the initialiser is what keeps a file-scope
variable in this part of the segment, ahead of the uninitialised ones.
*/

static void (*oldsyscyc)(void)=NULL; /* kernel's syscyc before ours        */
unsigned long cycflags=0L;         /* bit 0: set by majormud_syscyc()      */
                                   /*   each system cycle; tested and      */
                                   /*   cleared by LJNBUFF and LJNBKGND    */
static char charinfo[256]={'\0'};  /* MUDCHARINFO text variable; static    */
                                   /*   of format_mudcharinfo() (inf)      */
static long pacecnt=0L;            /* calls since the last update step;    */
                                   /*   static of pace_automatic_          */
                                   /*   update() (inf)                     */
static long pollcnt=0L;            /* polls since the last buffer save;    */
                                   /*   static of ljngame_user_polling_    */
                                   /*   routine() (inf)                    */
static char *poolbufs[4]={NULL};   /* up to four free 256-byte input       */
                                   /*   buffers kept for reuse by          */
                                   /*   get_pool_buffer() and              */
                                   /*   release_pool_buffer()              */
static char errtext[1921]={'\0'};  /* internal_error() report: a mail      */
                                   /*   text (0x780 bytes) + NUL; static   */
                                   /*   of internal_error() (inf)          */
static char spinner=0;             /* console activity spinner, 0..3;      */
                                   /*   static of update_sysop_status()    */
                                   /*   (inf)                              */

/*
Uninitialised variables (seg36:0E0A-37F9), in declaration order.
*/
#endif

int mudstt;                        /* module state from register_module()  */
int bbsvernum;                     /* atol(version): kernel version        */
                                   /*   number (stored, never read)        */
unsigned char mappings[256];       /* shuffled channel order (LJNBKGND)    */
char datapath[62];                 /* spr() format of data file names      */
static int mailtxtlen;             /* text room of mailmsg (0x780)         */
struct topentry topten[NTOPLIST];  /* the top-player list; majormud.h's    */
                                   /*   extern for it is left out here     */
                                   /*   (LJNGAME_C), because the original  */
                                   /*   addresses it through DS (3:0EF0)   */
static int editcp[256];            /* per channel: unspent CP when the     */
                                   /*   character editor started, or       */
                                   /*   100 (written, never read)          */
#ifdef GCWINNT

static void (*oldsyscyc)(void)=NULL; /* kernel's syscyc before ours        */
unsigned long cycflags=0L;         /* bit 0: set by majormud_syscyc()      */
                                   /*   each system cycle; tested and      */
                                   /*   cleared by LJNBUFF and LJNBKGND    */
#endif

/*
The module's system-cycle hook.  The kernel calls the routine stored in
its syscyc vector once per pass of its main loop; init__wccmmud() saves
the old vector in oldsyscyc and puts this function in its place
(3:1DFB-1E1C).  All it does is raise bit 0 of cycflags, which tells the
game's background code (LJNBUFF, LJNBKGND) that another system cycle has
gone by, and then passes control on to whatever routine was hooked
before, so other modules that hook syscyc keep working.
*/
void EXPORT
majormud_syscyc(void)              /* kernel system-cycle hook             */
{
     /* bit 0: "a system cycle has passed", cleared by the background code */
     cycflags|=1;
     /* chain to the routine that had the vector before us, if any */
     if (oldsyscyc != NULL) {
          (*oldsyscyc)();
     }
}

/*
Supplies the text of the MUDCHARINFO text variable, which
init__wccmmud() registers with register_textvar() (3:1E2C-1E36) so that
the sysop can show it in menus and messages outside the game.  It gives
the experience of the current user's MajorMUD character as a number, or
"N/A" when there is nothing to show: while the user is in the game (the
saved record is probably out of date then; inferred) or when the user
has no character.
The character is looked up in WCCUSERS by the BBS user-ID (key 0) and
read into the shared scratch buffer userbuf.  Returns the static buffer
charinfo, which the next call overwrites.  The two identical "N/A"
copies are as the original wrote them: the compiler merges them into
one call, and the first one is why "N/A" precedes "%ld" among the
file's strings (seg36:3823, 3827).
*/
STATIC char *                      /*   returns the text, in charinfo      */
format_mudcharinfo(void)           /* MUDCHARINFO: character's experience  */
{
#ifdef GCWINNT
     static char charinfo[256];    /* text handed back to the kernel       */
#endif
     struct player *plr;
     int found;

     if (user_is_in_game(usrnum)) {
          /* in the game: the record on disk may be out of date */
          strcpy(charinfo,"N/A");
     }
     else {
          /* look the character up by the user's BBS user-ID (key 0) */
          plr=userbuf;
#ifdef GCWINNT
          dfaSetBlk(userbb);
          found=dfaAcqEQ(plr,usaptr->userid,0);
          dfaRstBlk();
#else
          setbtv(userbb);
          found=acqbtv(plr,usaptr->userid,0);
          rstbtv();
#endif
          if (found) {
               /* the character's total experience points */
               sprintf(charinfo,"%ld",plr->exp);
          }
          else {
               /* this user has no MajorMUD character */
               strcpy(charinfo,"N/A");
          }
     }
     return(charinfo);
}

/*
Reads the game's options from WCCMMUD.MSG (the settings the sysop makes
in the BBS configuration program) into the global settings of LJNGLOBL.
init__wccmmud() calls it at start-up.  It is also exported: the release
notes of version 1.0z say it was added so that an online configuration
utility of another company could make the game re-read its options while
the BBS runs.  Inside the DLL only init__wccmmud() calls it (3:1741).

Text options are kept as stgopt() copies: the previous copy is freed
before the new one is taken, so a reload does not leak memory.  At the
end some values are converted into the units the background code uses,
and the top-ten lists are rebuilt (update_edit()), presumably because
MAXTOP or EXPINTEN may have changed (inferred).
*/
void EXPORT
reload__wccmmud(void)              /* (re)read the WCCMMUD.MSG options     */
{
     /* every option below is read from the main message file */
     setmbk(mudmb);

     /* yes/no and single-character switches */
     profchek=ynopt(PROFCHEK);     /* check for profanity                  */
     deluser=ynopt(DELUSER);       /* delete the character with the BBS    */
                                   /*   account                            */
     talkchar=chropt(TALKCHAR);    /* shorthand character for talking      */
                                   /*   (default ".")                      */
     yellchar=chropt(YELLCHAR);    /* shorthand character for yelling      */
                                   /*   (default a double quote)           */
     expinten=ynopt(EXPINTEN);     /* show experience in TOPTEN            */
     lightevy=ynopt(LIGHTEVY);     /* SYSOP LIGHTNING may hit anyone       */
     enablawf=ynopt(ENABLAWF);     /* players may choose Lawful            */
     lvldiff=numopt(LVLDIFF,-1,100); /* largest level gap for PvP fights   */
     gangexp=numopt(GANGEXP,0,32767); /* experience (x1000) for a gang     */
                                   /*   house                              */
     /*
     Tournament play (tournament == 2, read from WCCMMUD.INI by LJNLOG):
     nobody may be Lawful, and players of any level may fight each other.
     */
     if (tournament == 2) {
          enablawf=0;
          lvldiff=100;
     }
     /* numeric settings, each clamped by numopt() to its allowed range */
     demolvl=numopt(DEMOLVL,1,100); /* highest level without NODMOKEY      */
     gendergo=numopt(GENDERGO,-1,32000); /* gold to change gender          */
     minhuphp=numopt(MINHUPHP,0,100); /* least % lost when hanging up      */
     maxhuphp=numopt(MAXHUPHP,0,100); /* most % lost when hanging up       */
     maxhupit=numopt(MAXHUPIT,0,100); /* most items lost when hanging up   */
     inactive=numopt(INACTIVE,60,32000); /* seconds idle before a kick     */
     maxepday=numopt(MAXEPDAY,4,100); /* evil points forgiven per day      */
     epcycle=numopt(EPCYCLE,15,360); /* minutes per evil-point cycle       */
     epamount=numopt(EPAMOUNT,1,100); /* evil points forgiven per cycle    */
     secoth=numopt(SECOTH,1,20000); /* seconds between player saves        */
     secbuff=numopt(SECBUFF,1,20000); /* seconds between buffer saves      */
     buftosav=numopt(BUFTOSAV,1,32767); /* buffers saved per save pass     */
     gamcrd=numopt(GAMCRD,0,32767); /* credits a minute in the game        */
     realcrd=numopt(REALCRD,0,32767); /* credits a minute for everyone     */
     freemin=numopt(FREEMIN,0,1440); /* free minutes for exempt users      */
     xtralvl=numopt(XTRALVL,0,16); /* extra levels before training         */
     evilkeep=numopt(EVILKEEP,0,100); /* % of evil points kept             */
     /*
     Punishment for hanging up: tokopt() gives 1-4 for the four words
     (PUN_HIGH..PUN_NONE) and 0 for anything else, which counts as HIGH.
     */
     punhup=tokopt(PUNHUP,"HIGH","MEDIUM","LOW","NONE",NULL);
     if (punhup == 0) {
          punhup=PUN_HIGH;
     }

     /*
     The ten global commands players may not use (INVGLO1-INVGLO10).
     Each one: free the old copy, take a new one, and drop it again if
     the sysop left the option empty, so that NULL means "not set".
     */
     if (invglo1 != NULL) {
          galfree(invglo1);
          invglo1=NULL;
     }
     invglo1=stgopt(INVGLO1);
     if (invglo1 != NULL && *invglo1 == '\0') {
          galfree(invglo1);
          invglo1=NULL;
     }
     if (invglo2 != NULL) {
          galfree(invglo2);
          invglo2=NULL;
     }
     invglo2=stgopt(INVGLO2);
     if (invglo2 != NULL && *invglo2 == '\0') {
          galfree(invglo2);
          invglo2=NULL;
     }
     if (invglo3 != NULL) {
          galfree(invglo3);
          invglo3=NULL;
     }
     invglo3=stgopt(INVGLO3);
     if (invglo3 != NULL && *invglo3 == '\0') {
          galfree(invglo3);
          invglo3=NULL;
     }
     if (invglo4 != NULL) {
          galfree(invglo4);
          invglo4=NULL;
     }
     invglo4=stgopt(INVGLO4);
     if (invglo4 != NULL && *invglo4 == '\0') {
          galfree(invglo4);
          invglo4=NULL;
     }
     if (invglo5 != NULL) {
          galfree(invglo5);
          invglo5=NULL;
     }
     invglo5=stgopt(INVGLO5);
     if (invglo5 != NULL && *invglo5 == '\0') {
          galfree(invglo5);
          invglo5=NULL;
     }
     if (invglo6 != NULL) {
          galfree(invglo6);
          invglo6=NULL;
     }
     invglo6=stgopt(INVGLO6);
     if (invglo6 != NULL && *invglo6 == '\0') {
          galfree(invglo6);
          invglo6=NULL;
     }
     if (invglo7 != NULL) {
          galfree(invglo7);
          invglo7=NULL;
     }
     invglo7=stgopt(INVGLO7);
     if (invglo7 != NULL && *invglo7 == '\0') {
          galfree(invglo7);
          invglo7=NULL;
     }
     if (invglo8 != NULL) {
          galfree(invglo8);
          invglo8=NULL;
     }
     invglo8=stgopt(INVGLO8);
     if (invglo8 != NULL && *invglo8 == '\0') {
          galfree(invglo8);
          invglo8=NULL;
     }
     if (invglo9 != NULL) {
          galfree(invglo9);
          invglo9=NULL;
     }
     invglo9=stgopt(INVGLO9);
     if (invglo9 != NULL && *invglo9 == '\0') {
          galfree(invglo9);
          invglo9=NULL;
     }
     if (invglo10 != NULL) {
          galfree(invglo10);
          invglo10=NULL;
     }
     invglo10=stgopt(INVGLO10);
     if (invglo10 != NULL && *invglo10 == '\0') {
          galfree(invglo10);
          invglo10=NULL;
     }

     /* the user who receives the module's internal mail, or NULL */
     if (mailuser != NULL) {
          galfree(mailuser);
          mailuser=NULL;
     }
     mailuser=stgopt(MAILUSER);
     if (mailuser != NULL && *mailuser == '\0') {
          galfree(mailuser);
          mailuser=NULL;
     }

     /*
     The name of the sysop-defined fifth currency ("runic coins" by
     default).  It is copied over the CUR_RUNIC entry of both currency
     name tables.  (The old copy is freed but the pointer is not cleared;
     it is overwritten on the next line anyway.)
     */
     if (usrcurnm != NULL) {
          galfree(usrcurnm);
     }
     usrcurnm=stgopt(USRCURNM);
     strcpy(currnames[CUR_RUNIC],usrcurnm);
     strcpy(currname1[CUR_RUNIC],usrcurnm);

     /* the names of the BBS keys that unlock or block parts of the game */
     if (sysopkey != NULL) {
          galfree(sysopkey);
          sysopkey=NULL;
     }
     sysopkey=stgopt(SYSOPKEY);    /* needed for SYSOP commands            */
     if (gamopkey != NULL) {
          galfree(gamopkey);
          gamopkey=NULL;
     }
     gamopkey=stgopt(GAMOPKEY);    /* needed for GAMEOP commands           */
     if (gosskey != NULL) {
          galfree(gosskey);
          gosskey=NULL;
     }
     gosskey=stgopt(GOSSKEY);      /* takes away gossip                    */
     if (auctkey != NULL) {
          galfree(auctkey);
          auctkey=NULL;
     }
     auctkey=stgopt(AUCTKEY);      /* takes away auctions                  */
     if (loankey != NULL) {
          galfree(loankey);
          loankey=NULL;
     }
     loankey=stgopt(LOANKEY);      /* needed for bank loans                */
     if (playkey != NULL) {
          galfree(playkey);
          playkey=NULL;
     }
     playkey=stgopt(PLAYKEY);      /* needed to play at all                */
     if (noplayky != NULL) {
          galfree(noplayky);
          noplayky=NULL;
     }
     noplayky=stgopt(NOPLAYKY);    /* bans a user from the game            */
     if (nopaykey != NULL) {
          galfree(nopaykey);
          nopaykey=NULL;
     }
     nopaykey=stgopt(NOPAYKEY);    /* no credit charges in the game        */
     if (savekey != NULL) {
          galfree(savekey);
          savekey=NULL;
     }
     savekey=stgopt(SAVEKEY);      /* needed to save a character           */
     if (nodmokey != NULL) {
          galfree(nodmokey);
          nodmokey=NULL;
     }
     nodmokey=stgopt(NODMOKEY);    /* needed to pass level DEMOLVL         */
     if (nokickey != NULL) {
          galfree(nokickey);
          nokickey=NULL;
     }
     nokickey=stgopt(NOKICKEY);    /* not thrown out when low on credits   */

     /* entries in the top-ten lists */
     maxtop=numopt(MAXTOP,10,3000);
     /*
     Hit points at which a player dies.  (sic) numopt() keeps the value
     within the option's range of -20000..0, so the test below can never
     be true; what limit was meant is unknown.
     */
     deathhp=numopt(DEATHHP,-20000,0);
     if (deathhp > 2000) {
          deathhp=2000;
     }
     keepexp=ynopt(KEEPEXP);       /* keep some experience after a final   */
                                   /*   death                              */

     /*
     Convert the settings into the units the background code needs.
     REALCRD is given per minute, but it is charged once per slow cycle
     (every secslow seconds; inferred from the division), so divide by
     the number of slow cycles in a minute.
     */
#ifdef GCWINNT
     realcrd=realcrd/(60/secslow);
#else
     realcrd/=60/secslow;
#endif
     /* save players only in whole minutes, at least once a minute */
     secoth=(secoth/60)*60;
     if (secoth < 60) {
          secoth=60;
     }
     /* the same interval in minutes, at least 1 (nothing reads minoth) */
     minoth=max(1,secoth/60);

     /* back to whatever message file was current before */
     rstmbk();
     /* rebuild the top-ten lists with the new settings */
     update_edit(topten);
}

/*
Finds out whether the BBS runs the TCP/IP software's "SUBBBS" mode.
init__wccmmud() calls it once at start-up (3:1E29).  If TCPLIBM.MSG, the
TCP/IP package's option file, is in the BBS folder and its SUBBBS
option is set to anything other than NO, subbbs is set to 1.  The
game's input routine (ljngame_sttrou), CMD_SYSOP and the screen start
and end codes (send_screen_start_code, send_screen_end_code) test it.
If the file or the option is missing, subbbs stays 0.
*/
STATIC void
read_subbbs_option(void)           /* is the TCP/IP SUBBBS option on?      */
{
     char *value;

     /* access() returns 0 when the file exists */
     if (access("tcplibm.msg",0) == 0) {
          /* msgscan() finds an option's value without opening the file */
          value=msgscan("tcplibm.msg","SUBBBS");
          if (value != NULL) {
               if (!sameas(value,"NO")) {
                    subbbs=1;
               }
          }
     }
}

/*
Module start-up, called once by the kernel when the BBS starts (the
module's _INIT__WCCMMUD export).  It does everything the game needs
before the first player can enter:

  * shows its progress on the sysop console (shocst());
  * decides whether this BBS is one of the developers' own systems (a
    fixed list of eight BBS registration numbers, bturno), which turns
    on the developer status line and debug output (devmode);
  * registers the module with the kernel and opens the three message
    files and the sixteen Btrieve data files (WCCVACN.DAT only when it
    exists), in the data directory given by the DATADIR option;
  * reads the configuration (reload__wccmmud(), WCCMMUD.INI) and opens
    the activity log;
  * checks the activation code (option ACTIVATE).  A code that is not
    accepted stops the BBS with "Invalid Activation code entered!";
  * reads the buffer sizes and pacing rates, sets the fixed game
    constants, allocates the per-channel tables and the shared record
    buffers, and starts the background timers;
  * checks that the start, reincarnation and jail rooms exist;
  * writes the crash-recovery flag file WCCRECOV.FLG (ljngame_finrou()
    deletes it again at a clean shutdown, so finding it here means the
    last run did not end cleanly), and hooks the kernel's system cycle.
*/
void EXPORT
init__wccmmud(void)                /* MajorMUD module initialisation       */
{
     FILE *fp;                     /* the recovery flag file               */
     char *opt;                    /* DATADIR option text (a copy)         */
     char *dst;                    /* where the next datapath byte goes    */
     char *src;                    /* next byte of the DATADIR text        */
     int i;
#ifdef GCWINNT
                  /* bytes for the channel list           */
#else
     unsigned listsiz;             /* bytes for the channel list           */
#endif

     shocst(spr("MajorMUD v%s",mudver),
            "MajorMUD Allocating buffers and reading CNF");
     /* remember when the BBS started, as a minute of the day */
     bootmin=dos_time_to_minutes(now());
     /* the kernel's version number (stored, never used) */
     bbsvernum=atol(version);
     /* seed the random numbers from the clock */
     srand(time(NULL));
     /*
     The developers' own systems: when this BBS's registration number is
     one of these eight, devmode turns on the developer extras: the
     console status line of update_sysop_status(), the sysop debug
     output (LJNPEND, LJNSUPP, LJNCMDA), the vacation module (LJNMISC3),
     the room-count notice of the buffer loader, and a SYSOP command
     that gets through even when the player is confused (LJNPEND).
     The buffer loader (LJNBUFF) switches devmode off again unless the
     file DREAMUDS.WCC exists, so a number on this list alone is not
     enough.  None of this affects the activation check below.
     */
#ifdef GCWINNT
     if (bturno[0] == '0' && bturno[1] == '7' && bturno[2] == '3'
     && bturno[3] == '5' && bturno[4] == '6' && bturno[5] == '8'
     && bturno[6] == '0' && bturno[7] == '1') {
          devmode=1;
     }
     else if (bturno[0] == '2' && bturno[1] == '1' && bturno[2] == '8'
     && bturno[3] == '0' && bturno[4] == '8' && bturno[5] == '0'
     && bturno[6] == '0' && bturno[7] == '1') {
          devmode=1;
     }
     else if (bturno[0] == '4' && bturno[1] == '8' && bturno[2] == '9'
     && bturno[3] == '0' && bturno[4] == '8' && bturno[5] == '4'
     && bturno[6] == '1' && bturno[7] == '7') {
          devmode=1;
     }
     else if (bturno[0] == '0' && bturno[1] == '9' && bturno[2] == '4'
     && bturno[3] == '5' && bturno[4] == '7' && bturno[5] == '9'
     && bturno[6] == '2' && bturno[7] == '1') {
          devmode=1;
     }
     else if (bturno[0] == '2' && bturno[1] == '6' && bturno[2] == '9'
     && bturno[3] == '7' && bturno[4] == '4' && bturno[5] == '7'
     && bturno[6] == '2' && bturno[7] == '4') {
          devmode=1;
     }
     else if (bturno[0] == '7' && bturno[1] == '6' && bturno[2] == '2'
     && bturno[3] == '5' && bturno[4] == '1' && bturno[5] == '2'
     && bturno[6] == '0' && bturno[7] == '1') {
          devmode=1;
     }
     else if (bturno[0] == '9' && bturno[1] == '7' && bturno[2] == '8'
     && bturno[3] == '3' && bturno[4] == '6' && bturno[5] == '3'
     && bturno[6] == '5' && bturno[7] == '3') {
          devmode=1;
     }
     else if (bturno[0] == '1' && bturno[1] == '3' && bturno[2] == '5'
     && bturno[3] == '2' && bturno[4] == '8' && bturno[5] == '0'
     && bturno[6] == '0' && bturno[7] == '1') {
#else
     if ((bturno[0] == '0' && bturno[1] == '7' && bturno[2] == '3'
       && bturno[3] == '5' && bturno[4] == '6' && bturno[5] == '8'
       && bturno[6] == '0' && bturno[7] == '1')
      || (bturno[0] == '2' && bturno[1] == '1' && bturno[2] == '8'
       && bturno[3] == '0' && bturno[4] == '8' && bturno[5] == '0'
       && bturno[6] == '0' && bturno[7] == '1')
      || (bturno[0] == '4' && bturno[1] == '8' && bturno[2] == '9'
       && bturno[3] == '0' && bturno[4] == '8' && bturno[5] == '4'
       && bturno[6] == '1' && bturno[7] == '7')
      || (bturno[0] == '0' && bturno[1] == '9' && bturno[2] == '4'
       && bturno[3] == '5' && bturno[4] == '7' && bturno[5] == '9'
       && bturno[6] == '2' && bturno[7] == '1')
      || (bturno[0] == '2' && bturno[1] == '6' && bturno[2] == '9'
       && bturno[3] == '7' && bturno[4] == '4' && bturno[5] == '7'
       && bturno[6] == '2' && bturno[7] == '4')
      || (bturno[0] == '7' && bturno[1] == '6' && bturno[2] == '2'
       && bturno[3] == '5' && bturno[4] == '1' && bturno[5] == '2'
       && bturno[6] == '0' && bturno[7] == '1')
      || (bturno[0] == '9' && bturno[1] == '7' && bturno[2] == '8'
       && bturno[3] == '3' && bturno[4] == '6' && bturno[5] == '3'
       && bturno[6] == '5' && bturno[7] == '3')
      || (bturno[0] == '1' && bturno[1] == '3' && bturno[2] == '5'
       && bturno[3] == '2' && bturno[4] == '8' && bturno[5] == '0'
       && bturno[6] == '0' && bturno[7] == '1')) {
#endif
          devmode=1;
     }
     else {
          devmode=0;
     }
     /* register with the kernel under the name in WCCMMUD.MDF */
     stzcpy(mudmodule.descrp,gmdnam("WCCMMUD.MDF"),MNMSIZ);
     mudstt=register_module(&mudmodule);
     /* open the three message files; the game cannot run without them */
     helpmb=opnmsg("WCCMMHLP.MCV");
     if (helpmb == NULL) {
          catastro("Cannot open WCCMMHLP.MCV!");
     }
     rstmbk();
     textmb=opnmsg("WCCTEXT.MCV");
     if (textmb == NULL) {
          catastro("Cannot open WCCTEXT.MCV!");
     }
     rstmbk();
     mudmb=opnmsg("WCCMMUD.MCV");
     if (mudmb == NULL) {
          catastro("Cannot open WCCMMUD.MCV!");
     }
     /*
     Build datapath, the spr() format that turns a data file name into
     its full path: the DATADIR directory with a backslash and "%s"
     added, or ".\%s" (the current directory) when the option is empty.
     */
     opt=stgopt(DATADIR);
     if (opt != NULL) {
          if (*opt == '\0') {
               sprintf(datapath,".\\%%s");
          }
          else {
               /* copy the directory name */
               src=opt;
               dst=datapath;
               while (*src != '\0') {
                    *dst=*src;
                    dst++;
                    src++;
               }
               /* add a backslash unless the name already ends in one */
#ifdef GCWINNT
               if (opt[strlen(opt)-1] == '\\') {
                    *dst='%';
                    dst++;
                    *dst='s';
                    dst++;
                    *dst='\0';
               }
               else {
#else
               if (opt[strlen(opt)-1] != '\\') {
#endif
                    *dst='\\';
                    dst++;
#ifdef GCWINNT
                    *dst='%';
                    dst++;
                    *dst='s';
                    dst++;
                    *dst='\0';
#endif
               }
#ifndef GCWINNT
               /* and the "%s" for the file name */
               *dst='%';
               dst++;
               *dst='s';
               dst++;
               *dst='\0';
#endif
          }
          /* stgopt() returned an allocated copy */
          free(opt);
     }
     else {
          sprintf(datapath,".\\%%s");
     }
     rstmbk();
#ifdef GCWINNT
     /*
     Open the Btrieve data files in the normal mode.  The second
     argument of dfaOpen() is each file's record length (the size of its
     record structure in MAJORMUD.H).
     */
     dfaMode(PRIMBV);
     racebb=dfaOpen(spr(datapath,"WCCRACE2.DAT"),126,NULL);
     classbb=dfaOpen(spr(datapath,"WCCCLAS2.DAT"),156,NULL);
     userbb=dfaOpen(spr(datapath,"WCCUSER2.DAT"),2028,NULL);
     roombb=dfaOpen(spr(datapath,"WCCMP002.DAT"),1544,NULL);
     acmonbb=dfaOpen(spr(datapath,"WCCACMS2.DAT"),400,NULL);
     shopbb=dfaOpen(spr(datapath,"WCCSHOP2.DAT"),504,NULL);
     itembb=dfaOpen(spr(datapath,"WCCITEM2.DAT"),1072,NULL);
     itownbb=dfaOpen(spr(datapath,"WCCITOW2.DAT"),72,NULL);
     spellbb=dfaOpen(spr(datapath,"WCCSPEL2.DAT"),260,NULL);
     knmonbb=dfaOpen(spr(datapath,"WCCKNMS2.DAT"),756,NULL);
     bankbb=dfaOpen(spr(datapath,"WCCBANK2.DAT"),76,NULL);
     msgbb=dfaOpen(spr(datapath,"WCCMSG2.DAT"),256,NULL);
     textbb=dfaOpen(spr(datapath,"WCCTEXT2.DAT"),2024,NULL);
     gangbb=dfaOpen(spr(datapath,"WCCGANG2.DAT"),256,NULL);
     actbb=dfaOpen(spr(datapath,"WCCACTS2.DAT"),1010,NULL);
#else
     /*
     Open the Btrieve data files in the normal mode.  The second
     argument of opnbtv() is each file's record length (the size of its
     record structure in MAJORMUD.H).
     */
     omdbtv(PRIMBV);
     racebb=opnbtv(spr(datapath,"WCCRACE.DAT"),126);
     classbb=opnbtv(spr(datapath,"WCCCLASS.DAT"),153);
     userbb=opnbtv(spr(datapath,"WCCUSERS.DAT"),1998);
     roombb=opnbtv(spr(datapath,"WCCMP001.DAT"),1528);
     acmonbb=opnbtv(spr(datapath,"WCCACMSR.DAT"),386);
     shopbb=opnbtv(spr(datapath,"WCCSHOPS.DAT"),500);
     itembb=opnbtv(spr(datapath,"WCCITEMS.DAT"),1061);
     itownbb=opnbtv(spr(datapath,"WCCITOWN.DAT"),65);
     spellbb=opnbtv(spr(datapath,"WCCSPELS.DAT"),253);
     knmonbb=opnbtv(spr(datapath,"WCCKNMSR.DAT"),732);
     bankbb=opnbtv(spr(datapath,"WCCBANKS.DAT"),72);
     msgbb=opnbtv(spr(datapath,"WCCMSG.DAT"),253);
     textbb=opnbtv(spr(datapath,"WCCTEXT.DAT"),2022);
     gangbb=opnbtv(spr(datapath,"WCCGANGS.DAT"),253);
     actbb=opnbtv(spr(datapath,"WCCACTS.DAT"),1010);
#endif
     /* the vacation file is optional: open it only if it exists */
#ifdef GCWINNT
     if (access(spr(datapath,"WCCVACN2.DAT"),0) == 0) {
          vacnbb=dfaOpen(spr(datapath,"WCCVACN2.DAT"),1740,NULL);
#else
     if (access(spr(datapath,"WCCVACN.DAT"),0) == 0) {
          vacnbb=opnbtv(spr(datapath,"WCCVACN.DAT"),1740);
#endif
     }
     else {
          vacnbb=NULL;
     }
     /* read the configuration and open the activity log */
     setmbk(mudmb);
     reload__wccmmud();
     load_mud_ini();
     open_mmlog();
     /* the buffer for mail to the sysop: a message header and its text */
     mailtxtlen=0x780;             /* 1920 characters of mail text         */
#ifdef GCWINNT
     mailmsg=(struct message *)alcmem(mailtxtlen+sizeof(struct message));
#else
     mailmsg=(struct oldmsg *)alcmem(mailtxtlen+sizeof(struct oldmsg));
#endif
     /*
     The activation code (option ACTIVATE).  check_activation_code()
     (LJNMISC1) works out the licensed player count (licusers, maxingame)
     and the demo flags from it; 0x154E is MajorMUD's product number there
     (PROD_MAJORMUD in LJNMISC1.C).  When it returns 0 the BBS stops with
     "Invalid Activation code entered!".  For this product number it
     returns 0 only when it gets no code at all (NULL): a wrong code is
     not refused here, it leaves both player limits at 0, so nobody can
     enter the game (see check_activation_code()).
     */
     activation=stgopt(ACTIVATE);
     if (!check_activation_code(activation,0x154E)) {
          catastro("Invalid Activation code entered!");
     }
     /* a dated demo shows its fixed expiry date: DOS date 0x20C1 is     */
     /* 1 June 1996                                                      */
     if (demodated) {
          shocst("MajorMUD - Demo Mode","Expires on %s",ncedat(0x20C1));
     }
     /* pacing of the start-up work and of the user polling */
     initrate=numopt(INITRATE,10,20000);
     pollrate=numopt(POLLRATE,10,2000);
     curpollrate=pollrate;
     initflag=1;
     /* the sizes of the record caches (in records) */
     roombuf=numopt(ROOMBUF,10,32767);
     itembuf=numopt(ITEMBUF,10,32767);
     monsbuf=numopt(MONSBUF,10,32767);
     kmonsbuf=numopt(KMONSBUF,10,32767);
     spelbuf=numopt(SPELBUF,10,32767);
     racebuf=numopt(RACEBUF,5,32767);
     classbuf=numopt(CLASSBUF,5,32767);
     shopbuf=numopt(SHOPBUF,5,32767);
     gangbuf=numopt(GANGBUF,3,32767);
     bankbuf=numopt(BANKBUF,5,32767);
     messbuf=numopt(MESSBUF,5,32767);
     /*
     Fixed game constants (there are no options for these in 1.11p):
     the values a new character starts with, the currency exchange
     rates, the special rooms and the items exempt from the item rules
     (meanings from the LJNGLOBL names).
     */
     newplrhp=20;
     newplrunk=1000;
     newplrenergy=1000;
     newplrval2=125;
     trainlives=5;
     platperrunic=100;             /* 100 platinum to a runic coin         */
     goldperplat=100;              /* 100 gold to a platinum piece         */
     silvpergold=10;               /* 10 silver to a gold crown            */
     copperpersilv=10;             /* 10 copper to a silver noble          */
     startroom=2140L;              /* where new characters start           */
     reincroom=2189L;              /* where reincarnated characters go     */
     evilreincroom=142L;           /* reincarnation room for evil ones     */
     jailroom=376L;                /* the jail                             */
     exemptitem1=100L;
     exemptitem2=68L;
     exemptitem3=0L;
     /* per-channel tables, and the known-monster quick list (2000) */
     uflags=(struct usrflags *)alczer(nterms*sizeof(struct usrflags));
     ustate=(struct usrstate *)alczer(nterms*sizeof(struct usrstate));
#ifdef GCWINNT
     monqref=(struct monqref *)alczer(2000*sizeof(struct monqref));
#else
     monqref=(struct monqref *)alczer(16000);
#endif
     /* no channel has a character-mode input line yet */
     for (i=0 ; i < nterms ; i++) {
          ustate[i].inpbuf=NULL;
     }
     allocate_buffers();
     init_emulation();
     /* start the background timers, each with its own interval */
     rtkick(secfast,background_fast);
     my_rtkick(seccreate,background_monster_create);
     my_rtkick(secoth,background_other);
     my_rtkick(secslow,background_slow);
     my_rtkick(secmed,background_medium);
     my_rtkick(secenergy,background_energy);
     my_rtkick(inactive,background_inactivity);
     init_autocombat();
     /*
     Reserve the kernel's volatile data area: room for the two pages of
     the character editor (full-screen data entry) and for the sysop
     bulletin editor's 1961 bytes (LJNBULL: 1921 text + 40 title).
     */
     setmbk(textmb);
     dclvda(fsdroom(EDITCHA1,statflds,0));
     dclvda(fsdroom(EDTCHAN2,statflds,0));
     dclvda(0x7A9);
     /*
     recbuf must hold the largest record of any data file, and the
     channel list that is kept in it (a long per channel, plus one),
     and at least 500 bytes.
     */
#ifdef GCWINNT
     recbufsiz=72;                 /* WCCITOWN record                      */
     if (recbufsiz < 2028) {       /* WCCUSERS record                      */
          recbufsiz=2028;
#else
     recbufsiz=65;                 /* WCCITOWN record                      */
     if (recbufsiz < 1998) {       /* WCCUSERS record                      */
          recbufsiz=1998;
#endif
     }
#ifdef GCWINNT
     if (recbufsiz < 76) {         /* WCCBANKS record                      */
          recbufsiz=76;
#else
     if (recbufsiz < 72) {         /* WCCBANKS record                      */
          recbufsiz=72;
#endif
     }
     if (recbufsiz < 600) {
          recbufsiz=600;
     }
#ifdef GCWINNT
     if (recbufsiz < 256) {        /* WCCMSG, WCCGANGS record              */
          recbufsiz=256;
#else
     if (recbufsiz < 253) {        /* WCCSPELS, WCCMSG, WCCGANGS record    */
          recbufsiz=253;
#endif
     }
#ifdef GCWINNT
     if (recbufsiz < 756) {        /* WCCKNMSR record                      */
          recbufsiz=756;
#else
     if (recbufsiz < 732) {        /* WCCKNMSR record                      */
          recbufsiz=732;
#endif
     }
#ifdef GCWINNT
     if ((nterms+1)*sizeof(long) > recbufsiz) {
          recbufsiz=(nterms+1)*sizeof(long);
#else
     if ((listsiz=(nterms+1)*sizeof(long)) > recbufsiz) {
          recbufsiz=listsiz;
#endif
     }
     if (recbufsiz < 500) {
          recbufsiz=500;
     }
     recbuf=alcmem(recbufsiz+1);
     /* and the scratch player record */
     userbufsiz=sizeof(struct player);
     userbuf=(struct player *)alcmem(userbufsiz+1);
     rstmbk();
     for (i=0 ; i < nterms ; i++) {
          editcp[i]=100;
     }
     /*
     The special rooms must exist on map 1.  One that does not is
     reported on the console and replaced by room 1.
     */
     if (get_room_data(startroom,1L) == NULL) {
          shocst("INVALID ROOM","Invalid starting room");
          startroom=1L;
     }
     if (get_room_data(reincroom,1L) == NULL) {
          shocst("INVALID ROOM","Invalid reincarnation room");
          reincroom=1L;
     }
     if (get_room_data(evilreincroom,1L) == NULL) {
          shocst("INVALID ROOM","Invalid evil reincarnation room");
          evilreincroom=1L;
     }
     if (get_room_data(jailroom,1L) == NULL) {
          shocst("INVALID ROOM","Invalid jail room");
          jailroom=1L;
     }
     /*
     A recovery flag file left over from the last run means it did not
     shut down cleanly: the buffers are then recovered as they load.
     */
     if (access("WCCRECOV.FLG",0) == 0) {
          recovflag=1;
     }
     else {
          recovflag=0;
     }
     load_monster_quickreferences();
     cycflags|=1;
     /* load the record caches on the next timer tick */
     rtkick(1,preload_and_generate_buffers);
     shuffle_mappings();
     /* (re)write the flag file: it stays until a clean shutdown */
     fp=fopen("WCCRECOV.FLG","w");
     if (fp != NULL) {
          fprintf(fp,"MajorMUD Recovery required\n");
          fclose(fp);
     }
     initialize_ljngame_actions();
     shocst(spr("MajorMUD - %d users",licusers),
            "MajorMUD Buffers allocated and CNF options verified");
     if (demomode) {
          shocst("DEMO MODE ACTIVATED","Game play and sysop control limited");
     }
     check_database_problem();
     register_mud_agent();
     /* hook the kernel's system cycle; majormud_syscyc() chains to it */
     oldsyscyc=syscyc;
     syscyc=majormud_syscyc;
     rstmbk();
     read_subbbs_option();
     /* the text variable MUDCHARINFO, for menus and screens */
     register_textvar("MUDCHARINFO",format_mudcharinfo);
     cycflags|=1;
     preload_and_generate_buffers();
     generate_top_list(topten);
     build_kai_power_cache();
     devlevel=1;
     init_vacation_module();
}

/*
Module shutdown (the finrou of struct module), called by the kernel when
the BBS goes down.  Finishes a database update that is still open, saves
every cached record, and closes the message and data files.  Then it
deals with the recovery flag file WCCRECOV.FLG: it is left in place
(with a console notice) when a recovery is still running or an offline
recovery is needed, and deleted otherwise, so the next start knows the
game shut down cleanly.
*/
void EXPORT
ljngame_finrou(void)               /* MajorMUD shutdown                    */
{
     if (upddbopen) {
          close_update_db();
     }
     /* write back every changed record in the caches */
     save_buffers(0);
     /*
     Close what init__wccmmud() opened.  (WCCTEXT.MCV and WCCVACN.DAT are
     not closed here (sic); the BBS is going down anyway.)
     */
     /* the game and help message files */
     if (mudmb != NULL) {
          clsmsg(mudmb);
     }
     if (helpmb != NULL) {
          clsmsg(helpmb);
     }
     /* the Btrieve data files: races and classes, then the players */
     if (racebb != NULL) {
#ifdef GCWINNT
          dfaClose(racebb);
#else
          clsbtv(racebb);
#endif
     }
     if (classbb != NULL) {
#ifdef GCWINNT
          dfaClose(classbb);
#else
          clsbtv(classbb);
#endif
     }
     if (userbb != NULL) {
#ifdef GCWINNT
          dfaClose(userbb);
#else
          clsbtv(userbb);
#endif
     }
     /* the map rooms and the shops */
     if (roombb != NULL) {
#ifdef GCWINNT
          dfaClose(roombb);
#else
          clsbtv(roombb);
#endif
     }
     if (shopbb != NULL) {
#ifdef GCWINNT
          dfaClose(shopbb);
#else
          clsbtv(shopbb);
#endif
     }
     /* items, the town item lists, spells and the known monsters */
     if (itembb != NULL) {
#ifdef GCWINNT
          dfaClose(itembb);
#else
          clsbtv(itembb);
#endif
     }
     if (itownbb != NULL) {
#ifdef GCWINNT
          dfaClose(itownbb);
#else
          clsbtv(itownbb);
#endif
     }
     if (spellbb != NULL) {
#ifdef GCWINNT
          dfaClose(spellbb);
#else
          clsbtv(spellbb);
#endif
     }
     if (knmonbb != NULL) {
#ifdef GCWINNT
          dfaClose(knmonbb);
#else
          clsbtv(knmonbb);
#endif
     }
     /* active monsters, bank books and game messages */
     if (acmonbb != NULL) {
#ifdef GCWINNT
          dfaClose(acmonbb);
#else
          clsbtv(acmonbb);
#endif
     }
     if (bankbb != NULL) {
#ifdef GCWINNT
          dfaClose(bankbb);
#else
          clsbtv(bankbb);
#endif
     }
     if (msgbb != NULL) {
#ifdef GCWINNT
          dfaClose(msgbb);
#else
          clsbtv(msgbb);
#endif
     }
     /* gangs, the text records and the social actions */
     if (gangbb != NULL) {
#ifdef GCWINNT
          dfaClose(gangbb);
#else
          clsbtv(gangbb);
#endif
     }
     if (textbb != NULL) {
#ifdef GCWINNT
          dfaClose(textbb);
#else
          clsbtv(textbb);
#endif
     }
     if (actbb != NULL) {
#ifdef GCWINNT
          dfaClose(actbb);
#else
          clsbtv(actbb);
#endif
     }
     /*
     Keep or remove the recovery flag file.  It stays while a crash
     recovery is still running (recovering) or when the data needs an
     offline recovery (needrecov); otherwise the game shut down cleanly
     and the file goes, so the next start does not recover.
     */
     if (recovering) {
          shocst("MajorMUD - Notice",
                 "Recovery not completed - leaving flag file");
     }
     else if (needrecov) {
          shocst("MajorMUD - Notice",
                 "Offline recovery required - leaving flag file");
     }
     else if (access("WCCRECOV.FLG",0) == 0) {
          unlink("WCCRECOV.FLG");
     }
     /* last of all, close the activity log */
     close_mmlog();
}

/*
Paces the automatic database update (LJNUPDT) while it runs: called once
per poll by ljngame_user_polling_routine() and by the start-up loader
(preload_and_generate_buffers(), LJNBUFF), it lets
automatic_update_polling_routine() do one step only every so many calls,
so that the update does not slow the game down.  How often depends on
the UPDATE_SPEED setting of WCCMMUD.INI (updspeed):

  0     every call;
  1     every nplaying calls (more players, slower update);
  2, 3  every updspeed*(nplaying+1)*10 calls;
  4     every total/2 calls;
  5     the whole update at once, here and now.

total is the caller's own pacing interval (the polling routine's buffer
save interval, or POLLRATE at start-up).
*/
void
pace_automatic_update(             /* step the database update when due    */
long total)                        /*   caller's pacing interval           */
{
#ifdef GCWINNT
     static long pacecnt=0L;       /* calls since the last update step     */
#endif
     /* nothing to do while no update is open */
     if (upddbopen) {
          switch (updspeed) {
          case 0:
          default:
               /* full speed: a step on every call */
               automatic_update_polling_routine();
               break;
          case 1:
               /* one step every nplaying calls */
               if ((long)nplaying <= pacecnt++) {
                    pacecnt=0L;
                    automatic_update_polling_routine();
               }
               break;
          case 2:
          case 3:
               /* one step every updspeed*(nplaying+1)*10 calls */
#ifdef GCWINNT
               if ((long)((nplaying+1)*updspeed*10) <= pacecnt++) {
#else
               if ((long)(updspeed*(nplaying+1)*10) <= pacecnt++) {
#endif
                    pacecnt=0L;
                    automatic_update_polling_routine();
               }
               break;
          case 4:
               /* one step every total/2 calls */
#ifdef GCWINNT
               if (pacecnt++ >= total/2) {
#else
               if (total/2 <= pacecnt++) {
#endif
                    pacecnt=0L;
                    automatic_update_polling_routine();
               }
               break;
          case 5:
               /* run the update to the end now */
               while (upddbopen) {
                    automatic_update_polling_routine();
               }
               break;
          }
     }
}

/*
The game's user polling routine: while a player is in the realm the
kernel calls it for that channel on every poll (begin_polling()).  It
does a slice of the background work each time:

  * the character-mode input of the channel, when it is in that mode;
  * every second poll, one step of the slow, fast and medium monster
    updates;
  * every POLLRATE x players polls, the saving of the next cached buffer;
  * a step of the automatic database update (pace_automatic_update());
  * one page of a long list the player asked for: the TOPTEN list, the
    gang member list, the gang TOPTEN list, the reported users, or the
    four-part display of another user that the sysop menu starts
    (bankbooks and spell lists, profile, abilities, then the prompt).

Each call shows code 13 (polling) on the developer status line while it
works and UST_IDLE when it is done.
*/
void EXPORT
ljngame_user_polling_routine(void) /* per-poll background work             */
{
#ifdef GCWINNT
     static long pollcnt=0L;       /* polls since the last buffer save     */
#endif
     long saveint;                 /* polls between buffer saves           */

     /* save interval: POLLRATE polls for each player in the game */
     saveint=(long)pollrate*(long)(nplaying < 1 ? 1 : nplaying);
     update_sysop_status(13);      /* 13: user polling (no UST_ name)      */
     /* character-mode input waiting on this channel */
     if (ustate[usrnum].flags&USF_CHARMODE) {
#ifdef GCWINNT
          handle_CHAR_input(usrnum);
#else
          handle_char_input(usrnum);
#endif
     }
     /* every second poll, move the monsters along */
     if (pollcnt&1) {
          slow_update_next_monster();
          fast_update_next_monster();
          medium_update_next_monster();
     }
     /* save the next cached buffer when the interval is up */
     pollcnt++;
     if (pollcnt >= saveint) {
          save_next_buffer();
          pollcnt=0L;
     }
     pace_automatic_update(saveint);
     update_sysop_status(13);      /* 13: user polling (no UST_ name)      */
     /* the next page of a list the player is reading */
     if (ustate[usrnum].flags&USF_TOPTEN) {
          display_next_topten(topten);
     }
     else if (ustate[usrnum].flags&USF_GANGLIST) {
          display_next_gang_member();
     }
     else if (ustate[usrnum].flags&USF_GANGTOP) {
          display_next_topten_gang();
     }
     else if (ustate[usrnum].flags&USF_REPORT) {
          display_next_reported_user();
     }
     else if (ustate[usrnum].flags&USF_SYSOPLIST) {
          /*
          The sysop's display of another user, one part per poll: listmax
          is the part, listidx the channel of the user shown.
          */
          switch (ustate[usrnum].listmax) {
          case 0:
               ustate[usrnum].listmax=1;
               display_users_bankbooks(ustate[usrnum].listidx);
               display_users_spells(ustate[usrnum].listidx,CMD_SPELLS);
               display_users_spells(ustate[usrnum].listidx,CMD_POWERS);
               break;
          case 1:
               ustate[usrnum].listmax=2;
               display_profile(ustate[usrnum].listidx);
               break;
          case 2:
               ustate[usrnum].listmax=3;
               display_user_abilities(ustate[usrnum].listidx);
               break;
          case 3:
               /* done: prompt again and end the display */
               prf_prompt(usrnum);
               tell_user(usrnum);
               ustate[usrnum].listmax=0;
               ustate[usrnum].listidx=0;
               ustate[usrnum].flags&=~USF_SYSOPLIST;
               /* normal output again: any key resumes, Ctrl-S pauses */
               btuxnf(usrnum,0,19);
               break;
          }
     }
     update_sysop_status(UST_IDLE);
}

/*
Polling routine that checks a new character's first name before the
character may enter the realm.  ljngame_sttrou() starts it with
begin_polling() once a new name has been chosen, and the kernel then calls
it again and again, once per pass, so that the check never holds up the
other channels.

Each call looks at one record.  While ST2_NAMECHECK is set in
player.status2 it walks the WCCUSERS file (another character with the same
first name); after that it walks the known monsters in WCCKNMSR (a player
may not take a monster's name).  player.scanpos remembers where the walk
is between calls.  When the name is already taken the player is asked for
a new one (SUBST_NEW_NAME).  When both files have been walked the name is
accepted: the record is marked PS_VALIDATED and saved, the other players
are told that someone entered the realm, and the channel switches to the
normal in-game polling routine, unless the game is already full
(maxingame), in which case the player goes back to the main menu.
*/
void EXPORT
ljngame_validate_name_polling(void) /* check a new name, one record a call */
{
     struct player *plr,*tplr;
     struct monster *kmon;
     char done=0;
     int cnt,i;
#ifndef GCWINNT

#endif
     update_sysop_status(UST_VALIDATE);
     plr=get_player(usrnum);
     if (plr == NULL) {
          /* no character loaded on this channel: back to the main menu */
          prf("Error\r");
          tell_user(usrnum);
          usrptr->state=mudstt;
          usrptr->substt=SUBST_MAIN_MENU;
          stop_polling(usrnum);
#ifdef GCWINNT
          update_sysop_status(UST_IDLE);
#endif
     }
     else {
          /* show any output that waited for this cycle */
          prf_wait_cycle();
          tell_user(usrnum);
          if (plr->status2&ST2_NAMECHECK) {
               /* phase 1: compare with the other characters (WCCUSERS) */
#ifdef GCWINNT
               dfaSetBlk(userbb);
#else
               setbtv(userbb);
#endif
               if (plr->scanpos == 0L) {
                    /* first call: start at the lowest record */
#ifdef GCWINNT
                    if (dfaStepLO(NULL)) {
                         plr->scanpos=dfaAbs();
#else
                    if (slobtv(NULL)) {
                         plr->scanpos=absbtv();
#endif
                    }
                    else {
                         /* empty file: nothing to compare with */
                         plr->lastdate=today();
                         plr->status2&=~ST2_NAMECHECK;
                         plr->scanpos=0L;
                    }
               }
#ifdef GCWINNT
               else if (dfaAcqAbs(NULL,plr->scanpos,1)) {
#else
               else if (aabbtv(NULL,plr->scanpos,1)) {
#endif
                    /* the record at the saved position, read by key 1 */
                    tplr=(struct player *)userbb->data;
                    if (tplr != NULL
                     && sameas(plr->firstname,tplr->firstname)) {
                         /* another character already has this name */
                         prf("\bYou may not use %s as your name.\r",
                             plr->firstname);
                         prf("Please enter a new name: ");
                         tell_user(usrnum);
                         usrptr->state=mudstt;
                         usrptr->substt=SUBST_NEW_NAME;
                         stop_polling(usrnum);
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                         update_sysop_status(UST_IDLE);
                         return;
                    }
                    /* step to the next record for the next call */
#ifdef GCWINNT
                    if (dfaStepNX(NULL)) {
                         plr->scanpos=dfaAbs();
#else
                    if (snxbtv(NULL)) {
                         plr->scanpos=absbtv();
#endif
                    }
                    else {
                         /* end of the file: go on with the monsters */
                         plr->status2&=~ST2_NAMECHECK;
                         plr->scanpos=0L;
                    }
               }
               else {
                    /* the saved record is gone: go on with the monsters */
                    plr->status2&=~ST2_NAMECHECK;
                    plr->scanpos=0L;
               }
#ifdef GCWINNT
               dfaRstBlk();
#endif
          }
          else {
               /* phase 2: compare with the known monsters (WCCKNMSR) */
#ifdef GCWINNT
               dfaSetBlk(knmonbb);
#else
               setbtv(knmonbb);
#endif
               if (plr->scanpos == 0L) {
                    /* first call of this phase: start at the lowest */
#ifdef GCWINNT
                    if (dfaStepLO(NULL)) {
                         plr->scanpos=dfaAbs();
#else
                    if (slobtv(NULL)) {
                         plr->scanpos=absbtv();
#endif
                    }
                    else {
                         done=1;
                         plr->scanpos=0L;
                    }
               }
#ifdef GCWINNT
               else if (dfaAcqAbs(NULL,plr->scanpos,0)) {
#else
               else if (aabbtv(NULL,plr->scanpos,0)) {
#endif
                    /* the monster at the saved position, read by key 0 */
                    kmon=(struct monster *)knmonbb->data;
                    if (kmon != NULL && sameas(plr->firstname,kmon->name)) {
                         /* a monster already has this name */
                         prf("\bYou may not use %s as your name.\r",
                             plr->firstname);
                         prf("Please enter a new name: ");
                         tell_user(usrnum);
                         usrptr->state=mudstt;
                         usrptr->substt=SUBST_NEW_NAME;
                         stop_polling(usrnum);
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                         update_sysop_status(UST_IDLE);
                         return;
                    }
                    /* step to the next monster for the next call */
#ifdef GCWINNT
                    if (dfaStepNX(NULL)) {
                         plr->scanpos=dfaAbs();
#else
                    if (snxbtv(NULL)) {
                         plr->scanpos=absbtv();
#endif
                    }
                    else {
                         /* every monster checked: the name is free */
                         done=1;
                         plr->scanpos=0L;
                    }
               }
               else {
                    /* the saved record is gone: treat the walk as done */
                    done=1;
                    plr->scanpos=0L;
               }
#ifdef GCWINNT
               dfaRstBlk();
#endif
          }
#ifndef GCWINNT
          rstbtv();
#endif
          if (done) {
               /* the name is accepted: count the players in the game */
               cnt=0;
               for (i=0 ; i < nterms ; i++) {
                    if (user_is_in_game(i)) {
                         cnt++;
                    }
               }
               /* mark the character checked, put it in play, save it */
               plr->settings|=PS_VALIDATED;
               usrptr->state=mudstt;
               usrptr->substt=SUBST_PLAYING;
               save_player(usrnum);
               if (cnt >= maxingame) {
                    /* the licence allows no more players in the game */
                    prf(ANSI_WHITE);
                    prf("\rWe're sorry, but the game is currently full.\r");
                    prf("Please ask your sysop to upgrade his/her user "
                        "license!\r\r");
                    prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    /* report it to the sysop, but only the first time */
                    if (!fullogged) {
                         fullogged=1;
                         internal_error("Too many users",-1);
                    }
                    /* back to the main menu */
                    usrptr->state=mudstt;
                    usrptr->substt=SUBST_MAIN_MENU;
                    stop_polling(usrnum);
               }
               else {
                    /* announce the arrival, unless the user is invisible */
#ifdef GCWINNT
                    if (!(usroff(usrnum)->flags&INVISB)) {
#else
                    if (!(user[usrnum].flags&INVISB)) {
#endif
                         prf(ANSI_CLRLINE);
                         prf("%s just entered the Realm.\r",plr->firstname);
                         tell_game(usrnum,PF_NOENTRYMSG,TELL_PROMPT,
                                   TELL_NOCOLOR);
                    }
                    /* set up the player's screen and show the prompt */
                    prf("\b");
                    start_screen_mode(usrnum);
                    show_status(usrnum);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    /* from now on the normal in-game polling runs */
                    stop_polling(usrnum);
                    begin_polling(usrnum,ljngame_user_polling_routine);
                    rebuild_user_list();
               }
          }
#ifdef GCWINNT
          update_sysop_status(UST_IDLE);
#endif
     }
#ifndef GCWINNT
     update_sysop_status(UST_IDLE);
#endif
}

/*
The kernel's logon routine for MajorMUD (the lonrou slot of struct
module): called for every user who logs on to the BBS, whether or not
they will play.  It shows the module's logon line (USRLOGIN, with the
version) and the tournament notice, except to users who were C/S clients
(WSGCSU), and clears the channel's game state: the player slot, the
queued commands, the inviter's name, the forget list and the character
editor's saved CP.  Always returns 0.
*/
#ifdef GCWINNT
GBOOL EXPORT
#else
int EXPORT
#endif
ljngame_lonrou(void)               /* user logon supplemental routine      */
{
     update_sysop_status(UST_LOGON);
     setmbk(mudmb);
     if (!(usrptr->flags&WSGCSU)) {
          /* the logon line, e.g. "MajorMUD 1.11p-WG is available" (inf) */
          prfmsg(USRLOGIN,shortver);
          if (tournament == 2) {     /* TOURNAMENT_PLAY option is on     */
               prf("*** MajorMUD Tournament Play enabled! ***\r");
          }
          tell_user(usrnum);
     }
     /* start the channel with a clean game state */
     clear_player(usrnum);
     ustate[usrnum].pending=NULL;
     ustate[usrnum].inviter[0]='\0';
     ustate[usrnum].forgets=NULL;
     editcp[usrnum]=100;           /* no editor session yet (inf)          */
     rstmbk();
     update_sysop_status(UST_IDLE);
     return(0);
}

/*
Character points a stat costs when it is raised from the race minimum
(base) to target.  The price per point rises every 10 points: the first
10 points above the minimum cost 1 CP each, the next 10 cost 2 each, and
so on up to 10 CP per point beyond 90 above the minimum.  Each line below
adds the cost of the full bands already passed (10, 30, 60, ... 450) to
the cost of the part band.  A target at or below the minimum costs 0.
Used by ljnvfy() and ljndun() for the character editor.
*/
#ifdef GCWINNT
unsigned EXPORT
#else
int EXPORT
#endif
stat_amount_used(                  /* CP needed to raise a stat            */
unsigned base,                     /*   race minimum of the stat           */
unsigned target)                   /*   value the player asked for         */
{
     /* nothing is charged for a stat at or below the race minimum */
     if (target <= base) {
          return(0);
     }
     /* band 1: 1 CP per point for the first 10 points */
     if (target <= base+10) {
          return(target-base);
     }
     /* band 2: 10 CP for band 1, then 2 CP per point */
     if (target <= base+20) {
          return((target-10-base)*2+10);
     }
     /* band 3: 30 CP for bands 1-2, then 3 CP per point */
     if (target <= base+30) {
          return((target-20-base)*3+30);
     }
     if (target <= base+40) {
          return((target-30-base)*4+60);
     }
     if (target <= base+50) {
          return((target-40-base)*5+100);
     }
     /* bands 4 to 6 follow the same pattern (4, 5 and 6 CP per point) */
     if (target <= base+60) {
          return((target-50-base)*6+150);
     }
     /* bands 7 and 8: 7 and 8 CP per point */
     if (target <= base+70) {
          return((target-60-base)*7+210);
     }
     if (target <= base+80) {
          return((target-70-base)*8+280);
     }
     if (target <= base+90) {
          return((target-80-base)*9+360);
     }
     return((target-90-base)*10+450);
}

/*
Is a name already in use?  The sysop command (cmd_sysop) uses it to
check a name.  It looks for a character whose first name matches (case
does not matter), first upwards from the name in the WCCUSERS file by
key 1, then, if no record follows the name, downwards from it; each walk
stops after 10000 records.  Then it rejects any word that is a game
command, and finally compares the name with every known monster.
Returns 1 when the name is in use, 0 when it is free.  A NULL name also
returns 1.
*/
char EXPORT
find_user_name(                    /* is this name taken?                  */
char *name)                        /*   name to look for                   */
{
     int cmd;
     struct monster *kmon;
     unsigned long monnum,lastnum;
     int cnt;
     struct player rec;
     int rc;

     if (name == NULL) {
          return(1);
     }
     /* the characters, by first name (key 1) */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     rc=dfaAcqLock(&rec,name,1,9,0);  /* GETGE: first name >= name          */
#else
     setbtv(userbb);
     rc=obtbtvl(&rec,name,1,9,0);  /* GETGE: first name >= name          */
#endif
     if (rc) {
          /* walk upwards from there */
          for (cnt=0 ; rc && cnt < 10000 ; ) {
               cnt++;
               if (sameas(name,rec.firstname)) {
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
                    return(1);
               }
#ifdef GCWINNT
               rc=dfaAcqLock(&rec,rec.firstname,1,8,0); /* GETGT: next one   */
#else
               rc=obtbtvl(&rec,rec.firstname,1,8,0); /* GETGT: next one   */
#endif
          }
     }
     else {
          /* nothing at or above the name: walk downwards instead */
#ifdef GCWINNT
          rc=dfaAcqLock(&rec,name,1,10,0); /* GETLT: last name < name        */
#else
          rc=obtbtvl(&rec,name,1,10,0); /* GETLT: last name < name        */
#endif
          if (rc) {
               for (cnt=0 ; rc && cnt < 10000 ; ) {
                    cnt++;
                    if (sameas(name,rec.firstname)) {
#ifdef GCWINNT
                         dfaRstBlk();
#else
                         rstbtv();
#endif
                         return(1);
                    }
#ifdef GCWINNT
                    rc=dfaAcqLock(&rec,rec.firstname,1,10,0); /* GETLT       */
#else
                    rc=obtbtvl(&rec,rec.firstname,1,10,0); /* GETLT       */
#endif
               }
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /* a game command may not be used as a name */
     if (parse_command(&cmd,name)) {
          return(1);
     }
     /* the known monsters, by number */
     lastnum=get_last_known_monster_number();
     for (monnum=1L ; monnum <= lastnum ; monnum++) {
          kmon=get_known_monster_data(monnum);
          if (kmon != NULL && sameas(kmon->name,name)) {
               return(1);
          }
     }
     return(0);
}

/*
Shows how many character points (CP) the player has left to spend in the
character editor: the CP earned so far (totalcp) less what the chosen
stats cost (used).  On an ANSI screen of at least 80 x 23 the number is
written in place on the editor's form (row 20, column 33); otherwise it
is printed as a line of text.
*/
STATIC void
display_cp_to_distribute(          /* show the CP still to be spent        */
struct player *plr,                /*   the character being edited         */
int used)                          /*   CP the chosen stats cost           */
{
     if ((usaptr->ansifl&ANSON) && usaptr->scnfse >= 23
      && usaptr->scnwid >= 80) {
          /* move the cursor onto the form and write the number there */
          prf("\x1B[%d;%df",20,33);
          prf("\x1B[[\x1B[0m| \b \b \b]");
          prf("%4d",plr->totalcp-used);
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          prf("\r\nYou have %d CP to distribute.\r\n",plr->totalcp-used);
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
#ifndef GCWINNT
     tell_user(usrnum);
#endif
}

/*
The field verify routine of the character editor's full-screen form
(statflds[]): the kernel calls it with each answer the player types
(fsdscb->fldvfy).  fldno is the field's number in the template: 0 is the
first name, 1 the last name, and 6, 9, 12, 15, 18 and 21 are the totals
of strength, intellect, willpower ("WISDOM"), agility, health and charm.

Names must be letters only, at most 10 (first) or 18 (last) characters;
they are capitalised.  An empty last name is allowed only when the
BLANK_LAST option is on (blanklast).  A stat may not go below the
character's current value or above the race maximum, and all six stats
together may not cost more CP than the character has (totalcp).  An
accepted stat updates the CP display.  A rejected answer leaves its
reason in fsdemg and returns VFYREJ; anything else is passed on to the
kernel's standard check, vfyadn().

How the code is laid out (CONFIRMED from the compiled bytes, 3:2CDC):
every rejection, in every case, ends at ONE shared "return(VFYREJ)"
(label reject), and the two accepted exits are the labels showcp (redraw
the CP display, then verify) and verify (just verify).  The compiler
merges the identical tails of the rejection paths completely only when
they all leave the switch in the same way, so the original must have had
this shape; the exact spelling of the original (it probably used goto in
the same places) is not known.  The stat cases are written as an
if / else-if chain for the same reason.
*/
int EXPORT
ljnvfy(                            /* verify a character editor field      */
int fldno,                         /*   field number in statflds[]         */
char *answer)                      /*   the answer the player typed        */
{
#ifdef GCWINNT
     unsigned used=0;
#else
     int used=0;
#endif
     unsigned str,intel,wil,agi,hea,cha;
     struct player *plr;
#ifdef GCWINNT
     char ans[2];                  /* never used                           */
#endif
     struct race *rac;
     int i;
     char buf[30];

     /* the character being edited, and its race (for the stat limits) */
     plr=get_player(usrnum);
#ifdef GCWINNT
     if (plr == NULL || answer == NULL) {
          return(vfyadn(fldno,answer));
     }
     rac=get_race_data(plr->race);
     if (rac == NULL) {
          return(vfyadn(fldno,answer));
     }
#else
     if (plr != NULL && answer != NULL) {
          rac=get_race_data(plr->race);
          if (rac != NULL) {
#endif
               /* the six totals as they stand on the form now */
               str=atol(fsdxan(fsdscb->newans,"TOT_STR"));
               intel=atol(fsdxan(fsdscb->newans,"TOT_INT"));
               wil=atol(fsdxan(fsdscb->newans,"TOT_WISDOM"));
               agi=atol(fsdxan(fsdscb->newans,"TOT_AGIL"));
               hea=atol(fsdxan(fsdscb->newans,"TOT_HEALTH"));
               cha=atol(fsdxan(fsdscb->newans,"TOT_CHAR"));
               /* the CP they cost together */
               used+=stat_amount_used(rac->minstr,str);
               used+=stat_amount_used(rac->minint,intel);
               used+=stat_amount_used(rac->minwil,wil);
               used+=stat_amount_used(rac->minagi,agi);
               used+=stat_amount_used(rac->minhea,hea);
               used+=stat_amount_used(rac->mincha,cha);
               switch (fldno) {
               default:
                    /* not a field this routine checks: kernel check only */
#ifdef GCWINNT
                    break;
#else
                    goto verify;
#endif
               case 0:                  /* LOCALNAME: first name            */
                    /*
                    buf starts out empty.  The original wrote the empty
                    string as "\0" (two zero bytes, seg36:3D95) here and in
                    case 1, not as "".
                    */
                    strcpy(buf,"\0");
                    /* no name at all */
                    if (answer == NULL || *answer == '\0') {
                         strcpy(fsdemg,"You have entered an invalid name!");
#ifdef GCWINNT
                         return(VFYREJ);
#else
                         break;
#endif
                    }
                    /* at most 10 characters */
                    if (strlen(answer) > 10) {
                         strcpy(fsdemg,
                            "Your given name can only be 10 "
                            "characters long!");
#ifdef GCWINNT
                         return(VFYREJ);
#else
                         break;
#endif
                    }
                    /* strip blanks; keep a copy in buf, cut to 10 */
                    rmvwht(answer);
                    strcpy(buf,answer);
                    buf[10]='\0';
                    /* capitalise the first letter of the answer */
                    *answer=toupper(*answer);
                    /* letters only; the copy in buf is upper-cased */
                    for (i=0 ; i < strlen(buf) ; i++) {
                         if (!isalpha(buf[i])) {
                              strcpy(fsdemg,
                                 "Only ALPHA characters are "
                                 "allowed in a name!");
#ifdef GCWINNT
                              return(VFYREJ);
#else
                              goto reject;
#endif
                         }
                         buf[i]=toupper(buf[i]);
                    }
                    /* the name was not empty after stripping: accepted */
                    if (*answer != '\0') {
#ifdef GCWINNT
                         break;
#else
                         goto verify;
#endif
                    }
                    /* it was only blanks */
                    strcpy(fsdemg,"You have entered an invalid name!");
#ifdef GCWINNT
                    return(VFYREJ);
#else
                    break;
#endif
               case 1:                  /* LASTNAME: family name            */
                    /*
                    buf starts out empty.  This "\0" is not a second copy:
                    the compiler's duplicate-string merging (-d) searches
                    the bytes of the literals it has already placed and
                    finds two zero bytes first at seg36:3D94, the end of
                    "TOT_CHAR" followed by case 0's "\0", so the original
                    points there (3:2FAC).  A plain "" would point at the
                    end of the file's first literal instead (seg36:3819).
                    */
                    strcpy(buf,"\0");
                    /* an empty last name is allowed only with BLANK_LAST */
                    if (answer == NULL || *answer == '\0') {
                         if (blanklast) {
#ifdef GCWINNT
                              display_cp_to_distribute(plr,used);
                              return(vfyadn(fldno,answer));
#else
                              goto showcp;
#endif
                         }
                         strcpy(fsdemg,"You must enter a last name!");
#ifdef GCWINNT
                         return(VFYREJ);
#else
                         break;
#endif
                    }
                    /* strip blanks; at most 18 characters */
                    rmvwht(answer);
                    if (strlen(answer) > 18) {
                         strcpy(fsdemg,
                            "Your family name can only be 18 "
                            "characters long!");
#ifdef GCWINNT
                         return(VFYREJ);
#else
                         break;
#endif
                    }
                    strcpy(buf,answer);
                    buf[18]='\0';
                    /* capitalise; letters only, as for the first name */
                    *answer=toupper(*answer);
                    for (i=0 ; i < strlen(buf) ; i++) {
                         if (!isalpha(buf[i])) {
                              strcpy(fsdemg,
                                 "Only ALPHA characters are "
                                 "allowed in a name!");
#ifdef GCWINNT
                              return(VFYREJ);
#else
                              goto reject;
#endif
                         }
                         buf[i]=toupper(buf[i]);
                    }
                    /* only blanks were typed and BLANK_LAST is off */
#ifdef GCWINNT
                    if (*answer == '\0') {
if (blanklast) {
display_cp_to_distribute(plr,used);
return(vfyadn(fldno,answer));
}
#else
                    if (*answer == '\0' && !blanklast) {
#endif
                         strcpy(fsdemg,"You must enter a last name!");
#ifdef GCWINNT
                         return(VFYREJ);
#else
                         break;
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
                    break;
#else
                    goto showcp;
#endif
               case 6:
                    /* TOT_STR: strength.  Replace the old
                       value's cost in "used" by the new value's cost. */
                    used-=stat_amount_used(rac->minstr,str);
                    str=atol(answer);
                    used+=stat_amount_used(rac->minstr,str);
                    if (plr->str > str) {
                         /* below what the character already has */
                         sprintf(fsdemg,"Strength may not be lower than %d.",
                                 plr->str);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (rac->maxstr < str) {
#else
                    else if (rac->maxstr < str) {
#endif
                         /* above the race maximum */
                         sprintf(fsdemg,"Strength may not be higher than %d.",
                                 rac->maxstr);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (plr->totalcp < used) {
#else
                    else if (plr->totalcp < used) {
#endif
                         /* more CP spent than the character has */
                         strcpy(fsdemg,
                                "You may not assign that much to Strength");
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
#else
                    else {
                         goto showcp;
                    }
#endif
                    break;
               case 9:
                    /* TOT_INT: intellect.  Replace the old
                       value's cost in "used" by the new value's cost. */
                    used-=stat_amount_used(rac->minint,intel);
                    intel=atol(answer);
                    used+=stat_amount_used(rac->minint,intel);
                    if (plr->intel > intel) {
                         /* below what the character already has */
                         sprintf(fsdemg,"Intellect may not be lower than %d.",
                                 plr->intel);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (rac->maxint < intel) {
#else
                    else if (rac->maxint < intel) {
#endif
                         /* above the race maximum */
                         sprintf(fsdemg,"Intellect may not be higher than %d.",
                                 rac->maxint);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (plr->totalcp < used) {
#else
                    else if (plr->totalcp < used) {
#endif
                         /* more CP spent than the character has */
                         strcpy(fsdemg,
                                "You may not assign that much to Intellect");
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
#else
                    else {
                         goto showcp;
                    }
#endif
                    break;
               case 12:
                    /* TOT_WISDOM: willpower.  Replace the old
                       value's cost in "used" by the new value's cost. */
                    used-=stat_amount_used(rac->minwil,wil);
                    wil=atol(answer);
                    used+=stat_amount_used(rac->minwil,wil);
                    if (plr->wil > wil) {
                         /* below what the character already has */
                         sprintf(fsdemg,"Willpower may not be lower than %d.",
                                 plr->wil);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (rac->maxwil < wil) {
#else
                    else if (rac->maxwil < wil) {
#endif
                         /* above the race maximum */
                         sprintf(fsdemg,"Willpower may not be higher than %d.",
                                 rac->maxwil);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (plr->totalcp < used) {
#else
                    else if (plr->totalcp < used) {
#endif
                         /* more CP spent than the character has */
                         strcpy(fsdemg,
                                "You may not assign that much to Willpower");
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
#else
                    else {
                         goto showcp;
                    }
#endif
                    break;
               case 15:
                    /* TOT_AGIL: agility.  Replace the old
                       value's cost in "used" by the new value's cost. */
                    used-=stat_amount_used(rac->minagi,agi);
                    agi=atol(answer);
                    used+=stat_amount_used(rac->minagi,agi);
                    if (plr->agi > agi) {
                         /* below what the character already has */
                         sprintf(fsdemg,"Agility may not be lower than %d.",
                                 plr->agi);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (rac->maxagi < agi) {
#else
                    else if (rac->maxagi < agi) {
#endif
                         /* above the race maximum */
                         sprintf(fsdemg,"Agility may not be higher than %d.",
                                 rac->maxagi);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (plr->totalcp < used) {
#else
                    else if (plr->totalcp < used) {
#endif
                         /* more CP spent than the character has */
                         strcpy(fsdemg,
                                "You may not assign that much to Agility");
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
#else
                    else {
                         goto showcp;
                    }
#endif
                    break;
               case 18:
                    /* TOT_HEALTH: health.  Replace the old
                       value's cost in "used" by the new value's cost. */
                    used-=stat_amount_used(rac->minhea,hea);
                    hea=atol(answer);
                    used+=stat_amount_used(rac->minhea,hea);
                    if (plr->hea > hea) {
                         /* below what the character already has */
                         sprintf(fsdemg,"Health may not be lower than %d.",
                                 plr->hea);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (rac->maxhea < hea) {
#else
                    else if (rac->maxhea < hea) {
#endif
                         /* above the race maximum */
                         sprintf(fsdemg,"Health may not be higher than %d.",
                                 rac->maxhea);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (plr->totalcp < used) {
#else
                    else if (plr->totalcp < used) {
#endif
                         /* more CP spent than the character has */
                         strcpy(fsdemg,
                                "You may not assign that much to Health");
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
#else
                    else {
                         goto showcp;
                    }
#endif
                    break;
               case 21:
                    /* TOT_CHAR: charm.  Replace the old
                       value's cost in "used" by the new value's cost. */
                    used-=stat_amount_used(rac->mincha,cha);
                    cha=atol(answer);
                    used+=stat_amount_used(rac->mincha,cha);
                    if (plr->cha > cha) {
                         /* below what the character already has */
                         sprintf(fsdemg,"Charm may not be lower than %d.",
                                 plr->cha);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (rac->maxcha < cha) {
#else
                    else if (rac->maxcha < cha) {
#endif
                         /* above the race maximum */
                         sprintf(fsdemg,"Charm may not be higher than %d.",
                                 rac->maxcha);
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    if (plr->totalcp < used) {
#else
                    else if (plr->totalcp < used) {
#endif
                         /* more CP spent than the character has */
                         strcpy(fsdemg,
                                "You may not assign that much to Charm");
#ifdef GCWINNT
                         return(VFYREJ);
#endif
                    }
#ifdef GCWINNT
                    display_cp_to_distribute(plr,used);
#else
                    else {
                         goto showcp;
                    }
#endif
                    break;
               }
#ifndef GCWINNT
          /* every rejected answer ends here (fsdemg holds the reason) */
reject:
               return(VFYREJ);
          /* accepted stat or name: redraw the CP still to be spent */
showcp:
               display_cp_to_distribute(plr,used);
          }
     }
#endif
     /* the kernel's standard checks (MIN=, MAX=, ALT= of the template) */
#ifndef GCWINNT
verify:
#endif
     return(vfyadn(fldno,answer));
}

/*
The character editor's "when done" routine: the kernel's full-screen data
entry calls it (fsdego()'s whndun) when the player leaves the editor that
edit_character_stats() started, with save=1 for SAVE and 0 for QUIT.

With save set, the stats the player chose are taken from the answers: the
character points they cost (stat_amount_used() above the race minimums)
are charged against the character's lifetime total, and the stats become
both the base and the current values.  The last name and, for a new
character, the first name are checked: letters only, a last name unless
the BLANKLAST option allows none, and a first name that is not a game
command.  A name that fails sends the player back to the main menu with
the character cleared.  A new character is then flagged as not yet
validated: the name check against the other players runs from
ljngame_validate_name_polling().  An existing character (TRAIN) goes
straight into the realm.

The game is full when maxingame players (the licence) are already in it;
the player then stays at the main menu, and the first time this happens
"Too many users" is reported to the sysop through internal_error().

When the player quits without saving, a new character goes back to the
main menu, and an existing one enters the realm as it was.
*/
void EXPORT
#ifdef GCWINNT
ljndun(                            /* character editor finished            */
SHORT save)                        /*   1 = SAVE chosen, 0 = QUIT          */
#else
ljndun(                            /* character editor finished            */
int save)                          /*   1 = SAVE chosen, 0 = QUIT          */
#endif
{
     int used;
     int str,intel,wil,agi,hea,cha;
     struct player *plr;
     struct race *rac;
     int i;
     char ok;
     int cmd;
     int ningame;
     char word[20];

     used=0;
     plr=get_player(usrnum);
     ningame=0;

     /* the editor is over: leave the full-screen mode */
     send_screen_end_code(usrnum);
     if (plr == NULL) {
          return;
     }
     rac=get_race_data(plr->race);
     if (rac == NULL) {
          return;
     }

     /* count the players who are in the realm right now */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)) {
               ningame++;
          }
     }

     /* back to line mode: no word wrap width, normal XON/XOFF (as the   */
     /* SDK's own FSD code does), and the player is in the game state    */
     setmbk(mudmb);
     btutsw(usrnum,0);
     usrptr->state=mudstt;
     usrptr->substt=SUBST_PLAYING;
     if (save) {
          /* the six stats the player chose */
          str=(int)atol(fsdnan(SF_TOT_STR));
          intel=(int)atol(fsdnan(SF_TOT_INT));
          wil=(int)atol(fsdnan(SF_TOT_WIL));
          agi=(int)atol(fsdnan(SF_TOT_AGI));
          hea=(int)atol(fsdnan(SF_TOT_HEA));
          cha=(int)atol(fsdnan(SF_TOT_CHA));

          /* what they cost in character points above the race minimums; */
          /* the rest of the lifetime total is left to spend later        */
          used=used+stat_amount_used(rac->minstr,str);
          used=used+stat_amount_used(rac->minint,intel);
          used=used+stat_amount_used(rac->minwil,wil);
          used=used+stat_amount_used(rac->minagi,agi);
          used=used+stat_amount_used(rac->minhea,hea);
          used=used+stat_amount_used(rac->mincha,cha);
          plr->cp=plr->totalcp-used;

          /* the chosen values become both the base and current stats */
          plr->basstr=plr->str=str;
          plr->basint=plr->intel=intel;
          plr->baswil=plr->wil=wil;
          plr->basagi=plr->agi=agi;
          plr->bashea=plr->hea=hea;
          plr->bascha=plr->cha=cha;

          /* the last name: no spaces, letters only, 18 characters at most */
          strcpy(plr->lastname,fsdnan(SF_LASTNAME));
          rmvwht(plr->lastname);
          ok=1;
          for (i=0 ; i < strlen(plr->lastname) ; i++) {
               if (!isalpha(plr->lastname[i])) {
                    ok=0;
               }
          }
          plr->lastname[sizeof(plr->lastname)-1]='\0';

          /* a new character needs a last name unless BLANKLAST allows    */
          /* none (an existing one keeps whatever it has)                 */
          if (plr->lastname[0] == '\0' && !blanklast
           && !(fsdscb->flddat[SF_FIRSTNAME].flags&FFFAVD)) {
               prf("You MUST have a last name!\r"
                   "You will have to start over again.\rPress Enter.");
               clear_player(usrnum);
               usrptr->state=mudstt;
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               return;
          }
          if (!ok) {
               prf("Your last name contains invalid characters!\r"
                   "You will have to start over again.\rPress Enter.");
               clear_player(usrnum);
               usrptr->state=mudstt;
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               return;
          }

          /* the looks: index into haircolors[], hairlengths[] and        */
          /* eyecolors[]                                                  */
          plr->haircol=fsdord(SF_HAIRCOL);
          plr->hairlen=fsdord(SF_HAIRLEN);
          plr->eyecol=fsdord(SF_EYECOL);
          if (fsdscb->flddat[SF_FIRSTNAME].flags&FFFAVD) {
               /* an existing character (the first name was not offered): */
               /* just show the new stats                                 */
               plr->firstname[0]=toupper(plr->firstname[0]);
               show_status(usrnum);
#ifdef GCWINNT
               clrprf();
#endif
          }
          else {
               /* a new character: the first name, letters only, at most  */
               /* 10 characters                                           */
               strcpy(plr->firstname,skpwht(fsdnan(SF_FIRSTNAME)));
               rmvwht(plr->firstname);
               ok=1;
               for (i=0 ; i < strlen(plr->firstname) ; i++) {
                    if (!isalpha(plr->firstname[i])) {
                         ok=0;
                    }
               }
               plr->firstname[sizeof(plr->firstname)-1]='\0';
               if (plr->firstname[0] == '\0' || !ok) {
                    prf(ANSI_LTRED);
                    prf("The name you have chosen is invalid!\r"
                        "You will have to start over again.\rPress Enter.");
                    clear_player(usrnum);
                    usrptr->state=mudstt;
                    usrptr->substt=SUBST_MAIN_MENU;
                    rstmbk();
                    return;
               }
               plr->firstname[0]=toupper(plr->firstname[0]);

               /* the name may not be a game command (players would not   */
               /* be able to talk to him); parse_command() wants it in    */
               /* upper case                                              */
               strcpy(word,plr->firstname);
               word[10]='\0';
               for (i=0 ; i < strlen(word) ; i++) {
                    word[i]=toupper(word[i]);
               }
               if (parse_command(&cmd,word)) {
                    prf(ANSI_LTRED);
                    prf("The name you have chosen is already in use!\r"
                        "You will have to start over again.\rPress Enter.");
                    clear_player(usrnum);
                    usrptr->state=mudstt;
                    usrptr->substt=SUBST_MAIN_MENU;
                    rstmbk();
                    return;
               }

               /* not validated yet: the name check against the other     */
               /* players follows (see the end of this routine)           */
               plr->settings&=~PS_VALIDATED;
               usrptr->state=mudstt;
               usrptr->substt=SUBST_VALIDATING;
#ifdef GCWINNT
               clrprf();
               }
#else
          }
          clrprf();
#endif

          /* note whether the account may save characters (the SAVEKEY    */
          /* option); a character made while paying cannot be played on   */
          /* an unpaid account                                            */
          if (haskey(savekey)) {
               plr->settings|=PS_PAYING;
          }
          else {
               plr->settings&=~PS_PAYING;
               if (fsdscb->flddat[SF_FIRSTNAME].flags&FFFAVD) {
                    usrptr->state=mudstt;
                    usrptr->substt=SUBST_MAIN_MENU;
                    prf("You have previously created a character while "
                        "you where paying.\r");
                    prf("As unpaid accounts may not save characters, "
                        "you may not play this\r");
                    prf("character until you have switched to a paying "
                        "class again.\r");
                    tell_user(usrnum);
               }
          }

          /* derived stats: a character with no experience yet (a new     */
          /* one) starts with full hit points and mana                    */
          calculate_secondary_stats(usrnum,plr->exp > 0L ? 2 : 0);
          save_player(usrnum);

          /* remind a player who has no suicide password yet */
          if (plr->suicpw[0] == '\0') {
               if (fsdscb->flddat[SF_FIRSTNAME].flags&FFFAVD) {
#ifdef GCWINNT
                    prf(ANSI_WHITE);
                    prf("\rTo prevent accidental suicide or reroll, these "
                    "commands\r");
                    prf("have been password protected.  You have not yet "
                    "entered\r");
                    prf("your suicide password, so please do so soon using "
                    "the\r");
                    prf("SET SUICIDE command.\r");
                    tell_user(usrnum);
                    clrprf();
#else
                    /* (sic) nothing: an empty test left in the original */
#endif
               }
#ifdef GCWINNT
               else {
                    prf(ANSI_WHITE);
                    prf("\rTo prevent accidental suicide or reroll, these "
                    "commands\r");
                    prf("have been password protected.  You have not yet "
                    "entered\r");
                    prf("your suicide password, so please do so soon using "
                    "the\r");
                    prf("SET SUICIDE command.\r");
                    tell_user(usrnum);
                    clrprf();
               }
#else
               prf(ANSI_WHITE);
               prf("\rTo prevent accidental suicide or reroll, these "
                   "commands\r");
               prf("have been password protected.  You have not yet "
                   "entered\r");
               prf("your suicide password, so please do so soon using "
                   "the\r");
               prf("SET SUICIDE command.\r");
               tell_user(usrnum);
               clrprf();
#endif
          }

          /* the game is full: back to the main menu */
#ifdef GCWINNT
          if (ningame >= maxingame) {
#else
          if (maxingame <= ningame) {
#endif
               prf(ANSI_WHITE);
               prf("\rWe're sorry, but the game is currently full.\r");
               prf("Please ask your sysop to upgrade his/her user "
                   "license!\r\r");
               prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               if (!fullogged) {
                    fullogged=1;
                    internal_error("Too many users",-1);
               }
               usrptr->state=mudstt;
               usrptr->substt=SUBST_MAIN_MENU;
          }
#ifdef GCWINNT
          else if (!(usroff(usrnum)->flags&INVISB)
                && (plr->settings&PS_VALIDATED)) {
#else
          else if (!(user[usrnum].flags&INVISB)
                && (plr->settings&PS_VALIDATED)) {
#endif
               /* an existing character enters the realm: tell everyone   */
               /* (invisible sysops enter silently)                       */
               plr->status2&=~ST2_STATRESET;
               prf(ANSI_CLRLINE);
               prf("%s just entered the Realm.\r",get_user_name(usrnum));
               tell_game(usrnum,PF_NOENTRYMSG,TELL_PROMPT,TELL_NOCOLOR);
               start_screen_mode(usrnum);
          }
     }
     else if ((fsdscb->flddat[SF_FIRSTNAME].flags&FFFAVD)
           && !(plr->status2&ST2_STATRESET)) {
          /* an existing character left the editor without saving: it    */
          /* enters the realm unchanged, unless the game is full          */
#ifdef GCWINNT
          if (ningame >= maxingame) {
#else
          if (maxingame <= ningame) {
#endif
               prf(ANSI_WHITE);
               prf("\rWe're sorry, but the game is currently full.\r");
               prf("Please ask your sysop to upgrade his/her user "
                   "license!\r\r");
               prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               if (!fullogged) {
                    fullogged=1;
                    internal_error("Too many users",-1);
               }
               usrptr->state=mudstt;
               usrptr->substt=SUBST_MAIN_MENU;
          }
#ifdef GCWINNT
          else if (!(usroff(usrnum)->flags&INVISB)
                && (plr->settings&PS_VALIDATED)) {
#else
          else if (!(user[usrnum].flags&INVISB)
                && (plr->settings&PS_VALIDATED)) {
#endif
               prf(ANSI_CLRLINE);
               prf("%s just entered the Realm.\r",get_user_name(usrnum));
               tell_game(usrnum,PF_NOENTRYMSG,TELL_PROMPT,TELL_NOCOLOR);
               usrptr->state=mudstt;
               usrptr->substt=SUBST_PLAYING;
          }
     }
     else {
          /* a new character (or one whose stats were reset) that was    */
          /* not saved: back to the main menu                             */
          prf_menu(usrnum);
          tell_user(usrnum);
          usrptr->state=mudstt;
          usrptr->substt=SUBST_MAIN_MENU;
     }

     /* remember the day, prompt a player who is now in the realm */
     plr->lastdate=today();
     if ((plr->settings&PS_VALIDATED)
      && usrptr->substt != SUBST_MAIN_MENU) {
          prf_prompt(usrnum);
     }
     btuxnf(usrnum,0,19);
     rstmbk();
     if (!(plr->settings&PS_VALIDATED)) {
          if (save) {
               /* a new name: check it against the other players in the   */
               /* background, starting at the first record                */
               prf(ANSI_LTCYAN);
               prf("Please wait - Validating your name.\r ");
               tell_user(usrnum);
               clrprf();
               plr->scanpos=0L;
               plr->status2|=ST2_NAMECHECK;
               begin_polling(usrnum,ljngame_validate_name_polling);
          }
          else {
               prf_menu(usrnum);
               tell_user(usrnum);
               usrptr->state=mudstt;
               usrptr->substt=SUBST_MAIN_MENU;
          }
     }
     else if (usrptr->substt != SUBST_MAIN_MENU) {
          /* in the realm: the per-player background routine runs */
          begin_polling(usrnum,ljngame_user_polling_routine);
     }
     rebuild_user_list();
}

/*
Starts the character editor, the kernel's full-screen data entry (FSD)
form of statflds[].  ljngame_sttrou() calls it with newchar=1 when a new
character has rolled its stats, and the TRAIN command (cmd_train()) with
newchar=0 when an existing character spends the CP it has earned.

The form is filled with the character's names, race and class, the race
minimum, race maximum and current value of each of the six stats, and the
looks.  The race and class and the minimum and maximum fields are shown
but cannot be changed; an existing character cannot change the first name
either (that flag is how ljndun() tells the two cases apart).  On an ANSI
screen of at least 80 x 23 the form is drawn full-screen (template
EDITCHA1); otherwise the editor runs line by line (EDTCHAN2) after a text
summary of the CP costs and the stat ranges.

The editor then runs on its own: ljnvfy() checks every answer and
ljndun() is called when the player leaves it.  The channel's background
routine is stopped while the editor is open.  Nothing happens when the
character, its race or class, or the kernel's FSD buffers are missing.
*/
void EXPORT
edit_character_stats(              /* open the character editor            */
char newchar)                      /*   1 = new character, 0 = TRAIN       */
{
     struct player *plr;
     struct race *rac;
     struct class *cls;
#ifndef GCWINNT

#endif
     plr=get_player(usrnum);
     if (plr == NULL) {
          return;
     }
     rac=get_race_data(plr->race);
     if (rac == NULL) {
          return;
     }
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
     if (usaptr == NULL) {
          return;
     }
     if (vdatmp == NULL) {
          return;
     }
#ifndef GCWINNT

#endif
     /* switch the terminal into full-screen mode and lay out the form:  */
     /* full-screen on a large enough ANSI screen, line by line if not    */
     send_screen_start_code(usrnum);
     setmbk(mudmb);
     setmbk(textmb);
#ifdef GCWINNT
     if ((usaptr->ansifl&ANSON) && usaptr->scnfse >= 23
     && usaptr->scnwid >= 80) {
#else
     if ((usaptr->ansifl&ANSON) && usaptr->scnfse >= 23
      && usaptr->scnwid >= 80) {
#endif
          fsdroom(EDITCHA1,statflds,1);
     }
     else {
          fsdroom(EDTCHAN2,statflds,0);
     }
     rstmbk();
#ifndef GCWINNT
     /* (the original reaches its single clean-up block below from every */
     /* failed buffer test; the jumps reproduce that code layout)         */
#endif
     if (vdatmp == NULL) {
#ifdef GCWINNT
          rstmbk();
          send_screen_end_code(usrnum);
          return;
#else
          goto fail;
#endif
     }
#ifndef GCWINNT

#endif
     /* remember the CP the character had to spend (never read)          */
     editcp[usrnum]=plr->cp;
#ifndef GCWINNT

#endif
     /* keep the looks inside the choices the form offers, and cut the   */
     /* names to their field lengths                                      */
     if (plr->hairlen > 5) {                     /* hairlengths[0..5]    */
          plr->hairlen=5;
     }
     if (plr->haircol > 9) {                     /* haircolors[0..9]     */
          plr->haircol=9;
     }
     if (plr->eyecol > 16) {                     /* eyecolors[0..16]     */
          plr->eyecol=16;
     }
     plr->firstname[sizeof(plr->firstname)-1]='\0';
     plr->lastname[sizeof(plr->lastname)-1]='\0';
#ifndef GCWINNT

#endif
     /* the form's initial answers (statanss[]), NUL-separated, in the   */
     /* field order of statflds[]                                         */
     sprintf(vdatmp,statanss,
             plr->firstname,'\0',
             plr->lastname,'\0',
             rac->name,'\0',
             cls->name,'\0',
             rac->minstr,'\0',rac->maxstr,'\0',plr->str,'\0',
             rac->minint,'\0',rac->maxint,'\0',plr->intel,'\0',
             rac->minwil,'\0',rac->maxwil,'\0',plr->wil,'\0',
             rac->minagi,'\0',rac->maxagi,'\0',plr->agi,'\0',
             rac->minhea,'\0',rac->maxhea,'\0',plr->hea,'\0',
             rac->mincha,'\0',rac->maxcha,'\0',plr->cha,'\0',
             hairlengths[plr->hairlen],'\0',
             haircolors[plr->haircol],'\0',
             eyecolors[plr->eyecol],'\0',
             "SAVE",'\0');
     if (vdaptr == NULL || vdatmp == NULL) {
#ifdef GCWINNT
          rstmbk();
          send_screen_end_code(usrnum);
          return;
#else
          goto fail;
#endif
     }
     fsdapr(vdaptr,vdasiz,vdatmp);
     if ((usaptr->ansifl&ANSON) && usaptr->scnfse >= 23
      && usaptr->scnwid >= 80) {
          /* full-screen: draw the form's background */
          fsdbkg(fsdrft());
     }
     else {
          /* line by line: show the CP cost chart and the race's range */
          /* of every stat first                                        */
          prf("\r\n     M A J O R   M U D\r\n\r\n"
              "     Character Generator\r\n\r\n"
              "+-    Point Cost Chart    -+\r\n");
          prf("|                          |\r\n"
              "| 1st 10 points: 1 CP each |\r\n"
              "| 2nd 10 points: 2 CP each |\r\n");
          prf("| 3rd 10 points: 3 CP each |\r\n"
              "|     ... and so on ...    |\r\n"
              "|                          |\r\n");
          prf("| +10 to base stat:  10 CP |\r\n"
              "| +20 to base stat:  30 CP |\r\n"
              "| +30 to base stat:  60 CP |\r\n");
          prf("| +40 to base stat: 100 CP |\r\n"
              "| +50 to base stat: 150 CP |\r\n"
              "+-    ... and so on ...   -+\r\n\r\n");
          /* (sic) each of these lines passes a '\0' after both numbers, */
          /* evidently copied from the sprintf() above; the format only  */
          /* has two %d, so the second one picks up the '\0' and shows 0 */
          /* instead of the race maximum                                  */
          prf("Strength  %d - %d\r\n",
              rac->minstr,'\0',rac->maxstr,'\0');
          prf("Intellect %d - %d\r\n",
              rac->minint,'\0',rac->maxint,'\0');
          prf("Willpower %d - %d\r\n",
              rac->minwil,'\0',rac->maxwil,'\0');
          prf("Agility   %d - %d\r\n",
              rac->minagi,'\0',rac->maxagi,'\0');
          prf("Health    %d - %d\r\n",
              rac->minhea,'\0',rac->maxhea,'\0');
          prf("Charm     %d - %d\r\n",
              rac->mincha,'\0',rac->maxcha,'\0');
          prf("\r\nYou have %d CP to distribute.\r\n",
              plr->totalcp-(plr->totalcp-plr->cp));
     }
     if (fsdscb == NULL) {
#ifdef GCWINNT

#else
fail:
#endif
          /* the editor could not be set up: back out of full-screen mode */
          rstmbk();
          send_screen_end_code(usrnum);
     }
     else {
          /* the race, the class and the race limits are shown only: the */
          /* cursor skips them                                            */
          fsdscb->flddat[SF_RACE].flags|=FFFAVD;
          fsdscb->flddat[SF_CLASS].flags|=FFFAVD;
          fsdscb->flddat[SF_BASE_STR].flags|=FFFAVD;
          fsdscb->flddat[SF_MAX_STR].flags|=FFFAVD;
          fsdscb->flddat[SF_BASE_INT].flags|=FFFAVD;
          fsdscb->flddat[SF_MAX_INT].flags|=FFFAVD;
          fsdscb->flddat[SF_BASE_WIL].flags|=FFFAVD;
          fsdscb->flddat[SF_MAX_WIL].flags|=FFFAVD;
          fsdscb->flddat[SF_BASE_AGI].flags|=FFFAVD;
          fsdscb->flddat[SF_MAX_AGI].flags|=FFFAVD;
          fsdscb->flddat[SF_BASE_HEA].flags|=FFFAVD;
          fsdscb->flddat[SF_MAX_HEA].flags|=FFFAVD;
          fsdscb->flddat[SF_BASE_CHA].flags|=FFFAVD;
          fsdscb->flddat[SF_MAX_CHA].flags|=FFFAVD;
#ifndef GCWINNT

#endif
          /* an existing character keeps its first name */
          if (!newchar) {
               fsdscb->flddat[SF_FIRSTNAME].flags|=FFFAVD;
          }
#ifndef GCWINNT

#endif
          /* start the session: ljnvfy() checks each answer, ljndun()    */
          /* runs when the player leaves                                  */
          fsdego(ljnvfy,ljndun);
          tell_user(usrnum);
          if ((usaptr->ansifl&ANSON) && usaptr->scnfse >= 23
           && usaptr->scnwid >= 80) {
               display_cp_to_distribute(plr,plr->totalcp-plr->cp);
          }
          rstmbk();
#ifndef GCWINNT

#endif
          /* no background work while the editor is open */
          stop_polling(usrnum);
     }
}

/*
The "when done" routine of the release-notes listing: the sysop menu
shows WCCMMUD.RLN with the kernel's listing(), which calls this when the
file has been shown (or the listing was stopped).  It puts the player
back at the main menu, restores normal output, and shows the main-menu
prompt.
*/
void EXPORT
#ifdef GCWINNT
end_release_note_listing(SHORT ok)     /* release notes shown: back to menu    */
#else
end_release_note_listing(void)     /* release notes shown: back to menu    */
#endif
{
     usrptr->state=mudstt;
     usrptr->substt=SUBST_MAIN_MENU;
     btuxnf(usrnum,0,19);                        /* (as ljndun() does)   */
     prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
     prf(ANSI_NORMAL);
}

/*
Tells cmd_global() whether the word the player typed (margv[0]) is one of
the up to ten words the sysop has made unavailable as global commands
(options INVGLO1 to INVGLO10; an empty option is NULL).  Returns 1 when
the word is on the list, 0 when it may be used.
*/
char EXPORT                        /*   returns 1 if the word is barred    */
invalid_global(void)               /* is this global command barred?       */
{
     /* compare the typed word with each barred word in turn; an option  */
     /* the sysop left empty is NULL and is skipped                       */
#ifdef GCWINNT
     if (invglo1 != NULL && sameas(margv[0],invglo1) || invglo2 != NULL && sameas(margv[0],invglo2) || invglo3 != NULL && sameas(margv[0],invglo3) || invglo4 != NULL && sameas(margv[0],invglo4) || invglo5 != NULL && sameas(margv[0],invglo5) || invglo6 != NULL && sameas(margv[0],invglo6) || invglo7 != NULL && sameas(margv[0],invglo7) || invglo8 != NULL && sameas(margv[0],invglo8) || invglo9 != NULL && sameas(margv[0],invglo9) || invglo10 != NULL && sameas(margv[0],invglo10)) {
#else
     if (invglo1 != NULL && sameas(margv[0],invglo1)) {
#endif
          return(1);
     }
#ifndef GCWINNT
     if (invglo2 != NULL && sameas(margv[0],invglo2)) {
          return(1);
     }
     if (invglo3 != NULL && sameas(margv[0],invglo3)) {
          return(1);
     }
     /* options INVGLO4 to INVGLO6 */
     if (invglo4 != NULL && sameas(margv[0],invglo4)) {
          return(1);
     }
     if (invglo5 != NULL && sameas(margv[0],invglo5)) {
          return(1);
     }
     if (invglo6 != NULL && sameas(margv[0],invglo6)) {
          return(1);
     }
     /* options INVGLO7 to INVGLO10 */
     if (invglo7 != NULL && sameas(margv[0],invglo7)) {
          return(1);
     }
     if (invglo8 != NULL && sameas(margv[0],invglo8)) {
          return(1);
     }
     if (invglo9 != NULL && sameas(margv[0],invglo9)) {
          return(1);
     }
     if (invglo10 != NULL && sameas(margv[0],invglo10)) {
          return(1);
     }

#endif
     /* the word is not on the list */
     return(0);
}

#ifdef GCWINNT
static char *poolbuf1=NULL;        /* up to four free 256-byte input       */
static char *poolbuf2=NULL;        /*   buffers kept for reuse by          */
static char *poolbuf3=NULL;        /*   get_pool_buffer() and              */
static char *poolbuf4=NULL;        /*   release_pool_buffer()              */

/*
Hands out a 256-byte input buffer for a channel's typed line
(ustate[].inpbuf, see ljngame_sttrou()).  Buffers given back with
release_pool_buffer() are kept in poolbuf1..4 and reused first; only when
all four slots are empty is a new one allocated (alczer(), zero-filled).
*/
#else
/*
Hands out a 256-byte input buffer for a channel's typed line
(ustate[].inpbuf, see ljngame_sttrou()).  Buffers given back with
release_pool_buffer() are kept in poolbufs[] and reused first; only when
all four slots are empty is a new one allocated (alczer(), zero-filled).
*/
#endif
STATIC char *                      /*   returns the buffer                 */
get_pool_buffer(void)              /* get a 256-byte input buffer          */
{
     char *buf;

#ifdef GCWINNT
     if (poolbuf1 != NULL) {
          buf=poolbuf1;
          poolbuf1=NULL;
#else
     if (poolbufs[0] != NULL) {
          buf=poolbufs[0];
          poolbufs[0]=NULL;
#endif
     }
#ifdef GCWINNT
     else if (poolbuf2 != NULL) {
          buf=poolbuf2;
          poolbuf2=NULL;
#else
     else if (poolbufs[1] != NULL) {
          buf=poolbufs[1];
          poolbufs[1]=NULL;
#endif
     }
#ifdef GCWINNT
     else if (poolbuf3 != NULL) {
          buf=poolbuf3;
          poolbuf3=NULL;
#else
     else if (poolbufs[2] != NULL) {
          buf=poolbufs[2];
          poolbufs[2]=NULL;
#endif
     }
#ifdef GCWINNT
     else if (poolbuf4 != NULL) {
          buf=poolbuf4;
          poolbuf4=NULL;
#else
     else if (poolbufs[3] != NULL) {
          buf=poolbufs[3];
          poolbufs[3]=NULL;
#endif
     }
     else {
          buf=alczer(256);
     }
     return(buf);
}

#ifdef GCWINNT
/*
Gives an input buffer from get_pool_buffer() back to the pool: it goes
into the first empty one of poolbuf1..4.  When all four are taken, the
buffer in the last slot is freed and replaced by this one, so at most
four spare buffers are ever kept.
*/
#else
/*
Gives an input buffer from get_pool_buffer() back to the pool: it goes
into the first empty slot of poolbufs[].  When all four are taken, the
buffer in the last slot is freed and replaced by this one, so at most
four spare buffers are ever kept.
*/
#endif
STATIC void
release_pool_buffer(               /* give an input buffer back            */
char *buf)                         /*   buffer from get_pool_buffer()      */
{
#ifdef GCWINNT
     if (poolbuf1 != NULL) {
          if (poolbuf2 != NULL) {
               if (poolbuf3 != NULL) {
#else
     if (poolbufs[0] != NULL) {
          if (poolbufs[1] != NULL) {
               if (poolbufs[2] != NULL) {
#endif
                    /* all four slots full: the last one is replaced */
#ifdef GCWINNT
                    if (poolbuf4 != NULL) {
                         galfree(poolbuf4);
#else
                    if (poolbufs[3] != NULL) {
                         galfree(poolbufs[3]);
#endif
                    }
#ifdef GCWINNT
                    poolbuf4=buf;
#else
                    poolbufs[3]=buf;
#endif
               }
               else {
#ifdef GCWINNT
                    poolbuf3=buf;
#else
                    poolbufs[2]=buf;
#endif
               }
          }
          else {
#ifdef GCWINNT
               poolbuf2=buf;
#else
               poolbufs[1]=buf;
#endif
          }
     }
     else {
#ifdef GCWINNT
          poolbuf1=buf;
#else
          poolbufs[0]=buf;
#endif
     }
}

/*
The first step of entering an add-on code in the sysop menu: lists the
add-on codes already entered (the lines of WCCADDON.SYS, if the file
exists), then asks which add-on the new code is for.  The answer is
handled by ljngame_sttrou() in state SUBST_ADDON_NUMBER.
*/
STATIC void
prompt_addon_code(void)            /* sysop: list add-on codes, ask which  */
{
     FILE *fp;
     char buf[100];

     fp=fopen("WCCADDON.SYS","rt");
     if (fp != NULL) {
          /* show every line of the file */
          prf("Current codes:\r");
          while (fgets(buf,sizeof(buf)-1,fp) != NULL) {
               prf("%s\r",buf);
          }
          fclose(fp);
     }
     else {
          prf("No codes defined yet.\r");
     }

     /* ask for the add-on; the answer comes back in the next state */
     prf("Add code for which addon? (x=exit):");
     usrptr->substt=SUBST_ADDON_NUMBER;
     tell_user(usrnum);
}

/*
Called by ljngame_sttrou() after haskey() has found that a player holds
the SYSOPKEY or GAMOPKEY key (3:4C61, 3:4CC6), so that a nonzero answer
would withhold the sysop or game-operator rights anyway.  In 1.11p it
always returns 0: the key is never disabled (a hook left empty).
*/
STATIC char                        /*   returns 1 if the key is disabled   */
check_key_disabled(                /* is this account's key disabled?      */
struct usracc *uap)                /*   the account (usaptr)               */
{
     return(0);
}

#ifdef GCWINNT
/*
The module's input routine (struct module sttrou).  The kernel calls it
for every line a player types while he is in MajorMUD, and
handle_CHAR_input() calls it for a finished character-mode line.  What the
line means depends on the input state usrptr->substt (the SUBST_ names):
the prompt the player was shown last.  The kernel has already split the
line into margc and margv.  The work is in three parts:

  1. update the developer status line and let the kernel's global command
     handlers (globs[]) have the line first;
  2. in the realm without a polling routine, start the game's one;
  3. one switch on the substate.  Its cases are, in the order of the
     code: entry to the module (SUBST_START, SUBST_CLIENT_INFO,
     SUBST_ENTER), the help list, the sysop jobs that run in the
     background (update, validate name, clearing, reindexing, user
     cross-checks), the defunct-user limits, the add-on activation
     dialog, the sysop menu, the vacation menu, the main menu (with the
     checks before a player may enter the realm), the race change
     dialog, the race and class choice and the lawful question of a new
     character, gang disband, the SUICIDE dialogs, the paged lists and
     finally the realm itself (SUBST_PLAYING: game commands go to
     execute_input()).

Returns 1 to stay in the module, 0 when the player has left MajorMUD
(X at the main menu); the Developer's Guide calls that returning to the
parent menu.  Nearly every path ends by putting the status line back to
idle (update_sysop_status(UST_IDLE)); most also restore the message
block with rstmbk().

Registration and activation code in this function: the add-on
activation dialog (sysop menu A: add-on number, then the code, which is
appended to WCCADDON.SYS), and the access checks of the main menu (the
play key, the TCP/IP caller check, the user limit, credits, and the
paying-account and demo-level tests).  They are recreated exactly as the
original has them.

Code shape: nearly every path ends with its own
update_sysop_status(UST_IDLE); return(1); (or return(0)); in the main
menu, changerace, P/E, T and the menu's last choice share the menu's last
one.  The DLL has one copy of that exit and of many other common endings
(prompt, tell_user(), rstmbk()) because the compiler's jump optimisation
merges equal endings and leaves jumps to one copy.  Which copy it keeps,
and which dead jumps it leaves, depends on the shape of the whole
function: where a branch has an exit of its own, whether a statement is
written once after an if/else or in each part, where a block ends.  That
is why some branches are written as if/else chains, some write a prompt
out in full where a goto would do, a few use goto, and two labels in the
race case are used by no goto.  The label names are ours.  The order of
the string literals in the data segment confirms several of these
shapes: a literal is placed where the source first uses it, so a prompt
the original wrote out in an earlier branch comes before that branch's
other strings (the HELP list and the new-name checks below).

This source compiles to the original's bytes (0x2EC5 bytes, 3:49A2-7867,
with the switch's search table): every merged ending and every dead jump
of the original is where this source puts it.  The shape was found by
trying candidate sources against the original's bytes.
*/
GBOOL EXPORT
#else
/*
ljngame_sttrou() is the function whose size makes the compiler drop
dead-code elimination (-Ob) for itself and the rest of the file (see
"Compiler options" at the top of the file): its code keeps the
unreachable jumps the jump optimiser leaves behind when it replaces the
end of a branch by a jump to an identical ending elsewhere (3:5101-510D is
an example).  Its prologue still saves SI and DI as with -Oe (compiled
with -O-e as well it comes out 0x26 bytes shorter).  The line below states
-O-b explicitly; in this whole file it changes nothing.
*/
#pragma option -O-b

/*
The module's input routine (struct module sttrou).  The kernel calls it
for every line a player types while he is in MajorMUD, and
handle_char_input() calls it for a finished character-mode line.  What the
line means depends on the input state usrptr->substt (the SUBST_ names):
the prompt the player was shown last.  The kernel has already split the
line into margc and margv.  The work is in three parts:

  1. update the developer status line and let the kernel's global command
     handlers (globs[]) have the line first;
  2. in the realm without a polling routine, start the game's one;
  3. one switch on the substate.  Its cases are, in the order of the
     code: entry to the module (SUBST_START, SUBST_CLIENT_INFO,
     SUBST_ENTER), the help list, the sysop jobs that run in the
     background (update, validate name, clearing, reindexing, user
     cross-checks), the defunct-user limits, the add-on activation
     dialog, the sysop menu, the vacation menu, the main menu (with the
     checks before a player may enter the realm), the race change
     dialog, the race and class choice and the lawful question of a new
     character, gang disband, the SUICIDE dialogs, the paged lists and
     finally the realm itself (SUBST_PLAYING: game commands go to
     execute_input()).

Returns 1 to stay in the module, 0 when the player has left MajorMUD
(X at the main menu); the Developer's Guide calls that returning to the
parent menu.  Nearly every path ends by putting the status line back to
idle (update_sysop_status(UST_IDLE)); most also restore the message
block with rstmbk().

Registration and activation code in this function: the add-on
activation dialog (sysop menu A: add-on number, then the code, which is
appended to WCCADDON.SYS), and the access checks of the main menu (the
play key, the TCP/IP caller check, the user limit, credits, and the
paying-account and demo-level tests).  They are recreated exactly as the
original has them.

Code shape: nearly every path ends with its own
update_sysop_status(UST_IDLE); return(1); (or return(0)); in the main
menu, changerace, P/E, T and the menu's last choice share the menu's last
one.  The DLL has one copy of that exit and of many other common endings
(prompt, tell_user(), rstmbk()) because the compiler's jump optimisation
merges equal endings and leaves jumps to one copy.  Which copy it keeps,
and which dead jumps it leaves, depends on the shape of the whole
function: where a branch has an exit of its own, whether a statement is
written once after an if/else or in each part, where a block ends.  That
is why some branches are written as if/else chains, some write a prompt
out in full where a goto would do, a few use goto, and two labels in the
race case are used by no goto.  The label names are ours.  The order of
the string literals in the data segment confirms several of these
shapes: a literal is placed where the source first uses it, so a prompt
the original wrote out in an earlier branch comes before that branch's
other strings (the HELP list and the new-name checks below).

This source compiles to the original's bytes (0x2EC5 bytes, 3:49A2-7867,
with the switch's search table): every merged ending and every dead jump
of the original is where this source puts it.  The shape was found by
trying candidate sources against the original's bytes.
*/
int EXPORT
#endif
ljngame_sttrou(void)               /* input routine: one line from a player */
{
     int racenum;                  /* race number typed (atol)             */
     int classnum;                 /* class number typed (atol)            */
     int i;                        /* loop counter                         */
     int rc;                       /* result of execute_input()            */
     struct player *plr;           /* the player's record                  */
     int cmd;                      /* parse_command() result               */

     /* developer status line: "input routine running" */
     update_sysop_status(UST_INPUT);

     /*
     Global commands.  Outside the realm, and inside it unless
     invalid_global() says otherwise, the kernel's global command handlers
     (globs[]) see the line first.  NOGLOB is cleared while they run and set
     again afterwards.
     */
     if (usrptr->substt < SUBST_PLAYING || !invalid_global()) {
          usrptr->flags&=~NOGLOB;
          for (i=0 ; i < nglobs ; i++) {
               /*
               what a handler returns (Developer's Guide, global commands): -2
               = handled, output waiting in the buffer (send it); -1 =
               handled, nothing more to do; 0 = not a global command, try the
               next; anything else (1) = handled, reprompt: injacr() simulates
               an empty line with INJOIP set, which comes back here as margc
               == 0
               */
               switch ((*globs[i])()) {
               case -2:
                    tell_user(usrnum);
               case -1:
                    update_sysop_status(UST_IDLE);
                    return(1);
               case 0:
                    break;
               default:
                    injacr();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
          }
          usrptr->flags|=NOGLOB;
     }

     /*
     In the realm without a polling routine (the channel was reset, for
     example): start the game's one.
     */
#ifdef GCWINNT
     if (usrptr->substt >= SUBST_PLAYING) {
          if (usroff(usrnum)->polrou == NULL) {
               begin_polling(usrnum,ljngame_user_polling_routine);
          }
#else
     if (usrptr->substt >= SUBST_PLAYING && user[usrnum].polrou == NULL) {
          begin_polling(usrnum,ljngame_user_polling_routine);
#endif
     }
     /* the player typed something, so the inactivity warning is over */
     ustate[usrnum].flags&=~USF_INACTWARN;
     /* all the prompts below are messages of WCCMMUD.MCV */
     setmbk(mudmb);
     /*
     Dispatch on the input state.  Substates below SUBST_PLAYING are the menus
     and dialogs; SUBST_PLAYING and above are in the realm.
     */
     switch (usrptr->substt) {
     /*
     Developer mode only: the line that answers the MUDCHARINFO request sent
     from SUBST_START.
     */
     case SUBST_CLIENT_INFO:
          /*
          three control bytes (0x96 0x9F 0x9F) of a client protocol; their
          meaning is not known *(inferred to be for a client program)*
          */
          prf("\226\237\237");
          tell_user(usrnum);
          rstrin();
          /*
          remember the line for the entry code below (copied into lastinput)
          */
          pendinput=input;
          usrptr->substt=SUBST_ENTER;
          goto enter_game;
     /*
     First call after the player selected MajorMUD (substate 0), and any
     unknown substate.
     */
     case SUBST_START:
     default:
          /*
          Developer mode (devmode) on a TCP/IP sub-BBS (subbbs): send the
          client the MUDCHARINFO text variable request, framed by 0x96 codes,
          and wait in SUBST_CLIENT_INFO for the answer *(purpose inferred)*.
          */
          if (subbbs && devmode) {
               prf("\226\201");
               prf("MUDCHARINFO");
               prf("\226\202");
               prf("\226\205");
               tell_user(usrnum);
               usrptr->substt=SUBST_CLIENT_INFO;
               return(1);
          }
     /*
     Entry: set the channel up and show the main menu.  The player never stays
     in this substate: it runs in the same call.
     */
     case SUBST_ENTER:
#ifdef GCWINNT
enter_game:
#else
     enter_game:
#endif
          /* a new session: clear the auto-combat state of the channel */
          clear_autocombat_info(usrnum);
          /* global commands are off in the menus (the realm turns them on) */
          usrptr->flags|=NOGLOB;
          /*
          GSBL terminal setup: XON 0 and XOFF 19 (Ctrl-S), no word-wrap width,
          longest input line 254 characters
          */
          btuxnf(usrnum,0,19);
          btutsw(usrnum,0);
          btumil(usrnum,0xFE);
          /*
          The keys a player holds decide what the game does for him. NOPAYKEY:
          free play, no credit charge per tick; otherwise charge the sysop's
          rate (gamcrd).
          */
          if (haskey(nopaykey)) {
               usrptr->crdrat=0;
          }
          else {
               usrptr->crdrat=gamcrd;
          }
          /* uflags[]: cached key tests for this channel */
          uflags[usrnum].debug=0;
          /* sysop: has SYSOPKEY and the key is not disabled by his account */
          if (haskey(sysopkey) && !check_key_disabled(usaptr)) {
               uflags[usrnum].sysop=1;
          }
          else {
               uflags[usrnum].sysop=0;
          }
          /* gameop: has GAMOPKEY (game operator) and the key is enabled */
          if (haskey(gamopkey) && !check_key_disabled(usaptr)) {
               uflags[usrnum].gameop=1;
          }
          else {
               uflags[usrnum].gameop=0;
          }
          /*
          hasgoss: may use the gossip channel (GOSSKEY); sysops and game
          operators have their own rights, so it is only set for others
          */
          if (haskey(gosskey)) {
               if (uflags[usrnum].gameop || uflags[usrnum].sysop) {
                    uflags[usrnum].hasgoss=0;
               }
               else {
                    uflags[usrnum].hasgoss=1;
               }
          }
          else {
               uflags[usrnum].hasgoss=0;
          }
          /* hasauct: same for the auction channel (AUCTKEY) */
          if (haskey(auctkey)) {
               if (uflags[usrnum].gameop || uflags[usrnum].sysop) {
                    uflags[usrnum].hasauct=0;
               }
               else {
                    uflags[usrnum].hasauct=1;
               }
          }
          else {
               uflags[usrnum].hasauct=0;
          }
          /*
          drop any character left over from the last session and show the menu
          */
          save_player(usrnum);
          clear_player(usrnum);
          prf(ANSI_NORMAL);
          /* MajorMUD texts (WCCTEXT.MCV) for the menu */
          setmbk(textmb);
          /*
          character mode off: the polling code switches it on when wanted
          */
          ustate[usrnum].escstate=0;
          if (ustate[usrnum].inpbuf == NULL) {
               ustate[usrnum].inpbuf=get_pool_buffer();
          }
          ustate[usrnum].echocol=0;
          ustate[usrnum].flags&=~USF_CHARMODE;
          /*
          Keep a copy of the line that brought the player here (a command
          typed ahead of the menu); with no line, release the buffer.
          */
          if (pendinput != NULL) {
               if (ustate[usrnum].lastinput == NULL) {
                    ustate[usrnum].lastinput=get_pool_buffer();
               }
               strcpy(ustate[usrnum].lastinput,pendinput);
          }
          else if (ustate[usrnum].lastinput != NULL) {
               release_pool_buffer(ustate[usrnum].lastinput);
               ustate[usrnum].lastinput=NULL;
          }
          /* show the main menu and the prompt */
          prf_menu(usrnum);
          rstmbk();
          prf(ANSI_NORMAL);
          tell_user(usrnum);
          /* next input is a choice from the main menu */
          usrptr->substt=SUBST_MAIN_MENU;
          rstmbk();
          update_sysop_status(UST_IDLE);
          /* the pending line has been used */
          pendinput=NULL;
          /* return 1 without the usual exit (no rstmbk(), status or tail) */
          return(1);
     /*
     Help list: the player is reading "Enter Help Topic".  X leaves, an empty
     line or ? shows the topic list, anything else is a topic.
     */
     case SUBST_HELP:
          /* X: back to the main menu */
          if (margc > 0 && toupper(*margv[0]) == 'X') {
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
          }
          else {
               /*
               nothing typed (or only a ?): show the topic list, then the
               prompt.  When the line was only an interrupt (INJOIP: a
               message arrived while he sat at the prompt) the list is not
               repeated, just the prompt.
               */
               if (margc == 0 || (margc == 1 && *margv[0] == '?')) {
                    /*
                    The prompt is written out in both parts here and again
                    below.  The original did the same: its "Enter Help
                    Topic" literal comes before "Help" in the data segment
                    (seg36:46F1, 4714), so this copy came first in its
                    source, and the dead jumps after the list (3:5086-508A)
                    are those of a prompt in each part.  The compiler keeps
                    one copy in the code (3:50EE).
                    */
                    if (!(usrptr->flags&INJOIP)) {
                         prf(ANSI_NORMAL);
                         help_text(NULL);
                         prf(ANSI_NORMAL);
                         prf("Enter Help Topic (x=exit,?=list) >");
                         prf(ANSI_NORMAL);
                         tell_user(usrnum);
                    }
                    else {
                         prf(ANSI_NORMAL);
                         prf("Enter Help Topic (x=exit,?=list) >");
                         prf(ANSI_NORMAL);
                         tell_user(usrnum);
                    }
               }
               else {
                    /*
                    a topic: HELP <topic> or just <topic>.  rstrin() puts the
                    line back together so help_text() sees the whole topic
                    name.
                    */
                    prf(ANSI_NORMAL);
                    if (margc > 1 && sameas(margv[0],"Help")) {
                         rstrin();
                         help_text(margv[1]);
                    }
                    else {
                         rstrin();
                         help_text(input);
                    }
                    /* prompt again and wait for the next topic */
                    prf(ANSI_NORMAL);
                    prf("Enter Help Topic (x=exit,?=list) >");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
               }
          }
          /* every branch: restore the message block, back to idle */
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* Sysop menu U: asks for the name of a database update file. */
     case SUBST_UPDATE_FILE:
          /* no name yet: ask again */
          if (margc == 0) {
               prf("Update file name (x=Exit): ");
               prf(ANSI_NORMAL);
               tell_user(usrnum);
          }
          /* a name: begin_updating() checks the file and starts the job */
          else {
               rstrin();
               if (begin_updating(input)) {
                    /*
                    the update runs in the polling routine; SUBST_UPDATING
                    just shows progress dots until it ends
                    */
                    usrptr->substt=SUBST_UPDATING;
                    prf("The update is now in progress.\r");
                    prf("Please do not hang-up or exit.\r");
                    prf("Updating:  ");
                    tell_user(usrnum);
               }
               else {
                    /*
                    the file is missing or not a valid update: back to the
                    sysop menu
                    */
                    prf("File not found or invalid.\r");
                    prf("\r" PROMPT_SYSOP);
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    usrptr->substt=SUBST_SYSOP_MENU;
               }
          }
          update_sysop_status(UST_IDLE);
          return(1);
     /* Update running: any input only repeats the status text. */
     case SUBST_UPDATING:
          prf("Updating:  ");
          tell_user(usrnum);
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     New-name check running (polling routine ljngame_validate_name_polling):
     ignore input until it finishes.
     */
     case SUBST_VALIDATING:
          prf("Validating your name, please wait.\r"
              " ");
          tell_user(usrnum);
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     New first name: the check found the name taken or unusable and the player
     is asked for another one (or X to give up).
     */
     case SUBST_NEW_NAME:
          {
               char ok;
               int pos;

               /*
               One if / else-if chain: each reply below ends at the shared
               update_sysop_status(UST_IDLE); return(1); after the chain.
               No name typed: ask again.
               */
               if (margc == 0) {
                    prf("Please enter a new name or X to exit:");
                    tell_user(usrnum);
               }
               /*
               X: give up, back to the main menu with no character.  The
               ending is the same as the "Error." reply's below; the
               compiler makes this branch jump into that copy (3:520F).
               */
               else if (sameas(margv[0],"x")) {
                    prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    clear_player(usrnum);
                    usrptr->substt=SUBST_MAIN_MENU;
               }
               /*
               At most 10 characters.  This reply and the next one each
               write out "Please try another one: ", and the original did
               the same: in its data segment that literal comes before "You
               may not use that name." (seg36:483F, 4858), so the copy in
               this branch came first in its source.  The compiler keeps one
               copy of the ending (3:52FC, in the invalid-name reply below)
               and makes these two branches jump into it.
               */
               else if (strlen(margv[0]) > 10) {
                    prf("Your name may only be 10 characters long.\r");
                    prf("Please try another one: ");
                    tell_user(usrnum);
               }
               /* a name may not be a game command word */
               else if (parse_command(&cmd,margv[0])) {
                    prf("You may not use that name.\r");
                    prf("Please try another one: ");
                    tell_user(usrnum);
               }
               else {
                    /* letters only (blanks are stripped first) */
                    ok=1;
                    rmvwht(margv[0]);
                    for (pos=0 ; pos < strlen(margv[0]) ; pos++) {
                         if (!isalpha(margv[0][pos])) {
                              ok=0;
                         }
                    }
                    if (strlen(margv[0]) == 0 || !ok) {
                         prf(ANSI_LTRED);
                         prf("The name you have chosen is invalid!\r");
                         prf("Please try another one: ");
                         tell_user(usrnum);
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /*
                    the name is fine: store it in the new character's
                    record and start the duplicate-name check in the
                    background (polling)
                    */
                    plr=get_player(usrnum);
                    if (plr != NULL) {
                         strcpy(plr->firstname,margv[0]);
                         plr->firstname[0]=toupper(plr->firstname[0]);
                         prf("Please wait - Validating your name.\r"
                             " ");
                         tell_user(usrnum);
                         clrprf();
                         plr->scanpos=0L;
                         plr->status2|=ST2_NAMECHECK;
                         usrptr->substt=SUBST_VALIDATING;
                         begin_polling(usrnum,ljngame_validate_name_polling);
                    }
                    /* no record for this channel: back to the main menu */
                    else {
                         prf("Error.\r");
                         tell_user(usrnum);
                         clear_player(usrnum);
                         usrptr->substt=SUBST_MAIN_MENU;
                    }
               }
               /* every reply: back to idle */
               update_sysop_status(UST_IDLE);
               return(1);
          }
     /*
     Sysop job "clear evil points / profiles" running: X cancels it, anything
     else only shows the progress text.
     */
     case SUBST_CLEARING:
          if (margc == 1 && toupper(*margv[0]) == 'X') {
               stop_polling(usrnum);
               prf("Cancelled\r");
#ifdef GCWINNT
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
#else
               /* the sysop prompt, in SUBST_XREF_STRIP's cancel below */
               goto sysop_prompt;
#endif
          }
          else {
               prf("Clearing:  ");
               tell_user(usrnum);
          }
          update_sysop_status(UST_IDLE);
          return(1);
     /* Sysop job "reindex limited items" running: X cancels it. */
     case SUBST_REINDEXING:
          if (margc == 1 && toupper(*margv[0]) == 'X') {
               stop_polling(usrnum);
               prf("Cancelled - Please run fast-offline-recovery as soon as"
                   " possible\r");
#ifdef GCWINNT
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
#else
               /* the sysop prompt, in SUBST_XREF_STRIP's cancel below */
               goto sysop_prompt;
#endif
          }
          else {
               prf("Reindexing Limited Items:  ");
               tell_user(usrnum);
          }
          update_sysop_status(UST_IDLE);
          return(1);
     /* Sysop job "check for deleted users" running: show progress only. */
     case SUBST_XREF_USERS:
          prf("\rChecking for deleted users:  ");
          tell_user(usrnum);
          update_sysop_status(UST_IDLE);
          return(1);
     /* Sysop job "check users with limited items" running: progress only. */
     case SUBST_XREF_ITEMS:
          prf("\rChecking for users with limited items:  ");
          tell_user(usrnum);
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Sysop job, limited items: "Remove ALL limited items from this user?" Y
     sets the strip flag, any other answer keeps the items; X ends the check.
     Then the job goes on with the next user.
     */
     case SUBST_XREF_STRIP:
          if (margc == 0 || toupper(*margv[0]) != 'Y') {
               xrefitems=0;
          }
          else {
               xrefitems=1;
          }
          if (margc == 1 && toupper(*margv[0]) == 'X') {
               reset_user_check_key();
#ifndef GCWINNT
          cancel_check:
#endif
               prf("Cancelled Checking Users\r");
               stop_polling(usrnum);
#ifdef GCWINNT
               /*
               Back to the sysop menu prompt; the CLEARING and REINDEXING cancels
               above jump here too.  The label is placed here, not in the update
               file case (whose else-part has its own copy of these lines),
               because that is the only placement found that reproduces the
               original's jumps: 3:5491/5494 and 3:5538/553B in the DLL each show
               the doubled jump this layout leaves.
               */
#else
          /*
          Back to the sysop menu prompt; the CLEARING and REINDEXING cancels
          above jump here too.  The label is placed here, not in the update
          file case (whose else-part has its own copy of these lines),
          because that is the only placement found that reproduces the
          original's jumps: 3:5491/5494 and 3:5538/553B in the DLL each show
          the doubled jump this layout leaves.
          */
          sysop_prompt:
#endif
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
          }
          else {
               prf(" ");
               tell_user(usrnum);
               usrptr->substt=SUBST_XREF_ITEMS;
          }
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Sysop job, deleted users: "Delete this user?" (no undo).  Y deletes;
     after the answer the job goes on with the next user.
     */
     case SUBST_XREF_DELETE:
          /* an interrupt message: just repeat the question */
          if (usrptr->flags&INJOIP) {
               prf("Delete this user? (THERE IS NO UNDO) :");
               tell_user(usrnum);
#ifdef GCWINNT
               update_sysop_status(UST_IDLE);
               return(1);
          }
          if (margc == 0 || toupper(*margv[0]) != 'Y') {
               xrefdelete=0;
#endif
          }
          else {
#ifdef GCWINNT
               xrefdelete=1;
          }
          if (margc == 1 && toupper(*margv[0]) == 'X') {
               prf("Cancelled Checking Users\r");
               stop_polling(usrnum);
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
          }
          else {
#else
               if (margc == 0 || toupper(*margv[0]) != 'Y') {
                    xrefdelete=0;
               }
               else {
                    xrefdelete=1;
               }
               if (margc == 1 && toupper(*margv[0]) == 'X') {
                    goto cancel_check;
               }
#endif
               prf(" ");
               tell_user(usrnum);
               usrptr->substt=SUBST_XREF_USERS;
          }
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Sysop L option, step 1: new limit of minutes played (users with less are
     listed as defunct); a number above 0 replaces the old limit.
     */
     case SUBST_PURGE_MINUTES:
          if (margc != 0 && atoi(margv[0]) > 0) {
               purgemins=atoi(margv[0]);
          }
          prf("Limit on minutes of play: %d\r",purgemins);
          prf("New days without playing: ");
          tell_user(usrnum);
          usrptr->substt=SUBST_PURGE_DAYS;
          update_sysop_status(UST_IDLE);
          return(1);
     /* step 2: days since the last visit */
     case SUBST_PURGE_DAYS:
          if (margc != 0 && atoi(margv[0]) > 0) {
               purgedays=atoi(margv[0]);
          }
          prf("Days without playing: %d\r",purgedays);
          prf("New experience limit: ");
          tell_user(usrnum);
          usrptr->substt=SUBST_PURGE_EXP;
          update_sysop_status(UST_IDLE);
          return(1);
     /* step 3: experience limit; then back to the sysop menu */
     case SUBST_PURGE_EXP:
          if (margc != 0 && atoi(margv[0]) > 0) {
               purgeexp=atoi(margv[0]);
          }
          prf("Experience limit to check: %d\r",purgeexp);
          /* the sysop prompt, without the colour reset the others send */
          prf(PROMPT_SYSOP);
          tell_user(usrnum);
          usrptr->substt=SUBST_SYSOP_MENU;
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Addon activation, step 1: which add-on?  (Sysop menu A.)  The number is
     kept in ustate[].listkey for the next step.
     */
     case SUBST_ADDON_NUMBER:
          /* nothing typed: ask again */
          if (margc == 0) {
#ifdef GCWINNT
               prf("Add code for which addon? (x=exit):");
#else
               goto addon_ask;
#endif
          }
#ifdef GCWINNT
          else if (toupper(*margv[0]) == 'X') {
#else
          /* X: leave, back to the sysop menu */
          if (toupper(*margv[0]) == 'X') {
#endif
               prf("\r[SYSOP MENU]\r\rC - Clear all saved evil points\r"
                   "CP- Clear all saved profiles (for resetting only)\r"
                   "U - Apply an update\rR - Reindex the Limited Items  (RF"
                   " = Full reindex)\rD - Check for defunct MUD users, etc."
                   "\rH - Check for item hoarders\r"
                   "I - Sysop Instructions (wccmmud.rln)\r"
                   "N - Sysop Release notes (wccmmsys.rel)\r"
                   "S - Online Sysop Command Help (wccmmsys.not)\r"
                   "B - Edit the sysop bulletin file\r"
                   "E - Edit the wccmmud.ini file (only if it is small)\r"
                   "L - Change the limits for defunct user checking\r"
                   "A - Addon module activation codes\r"
                   "X - Exit to Main Menu\r\r");
               prf(PROMPT_SYSOP);
               usrptr->substt=SUBST_SYSOP_MENU;
          }
          /* not a number: complain and ask again */
          else if (atoi(margv[0]) == 0) {
               prf("The addon code must be a number!\r");
#ifndef GCWINNT
          addon_ask:
#endif
               prf("Add code for which addon? (x=exit):");
          }
          else {
               /* the add-on number is accepted */
               ustate[usrnum].listkey=atoi(margv[0]);
               prf("Enter the code you were given:");
               usrptr->substt=SUBST_ADDON_CODE;
          }
          /* every branch: send what was prepared */
          tell_user(usrnum);
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Addon activation, step 2: the activation code that came with the add-on.
     The line is appended to WCCADDON.SYS as "number:code" and nothing is
     checked here: free_addon_sys() drops the cached code list, so the add-on
     code that looks the code up reads the file again.
     */
     case SUBST_ADDON_CODE:
          {
               FILE *fp;

               /* nothing typed: ask again */
               if (margc == 0) {
                    prf("Enter the code you were given:");
               }
               /* X alone: back to the sysop menu */
               else if (toupper(*margv[0]) == 'X' && margv[0][1] == '\0') {
                    prf("\r[SYSOP MENU]\r\rC - Clear all saved evil points\r"
                        "CP- Clear all saved profiles (for resetting only)\r"
                        "U - Apply an update\rR - Reindex the Limited Items"
                        "  (RF = Full reindex)\rD - Check for defunct MUD use"
                        "rs, etc.\rH - Check for item hoarders\r"
                        "I - Sysop Instructions (wccmmud.rln)\r"
                        "N - Sysop Release notes (wccmmsys.rel)\r"
                        "S - Online Sysop Command Help (wccmmsys.not)\r"
                        "B - Edit the sysop bulletin file\r"
                        "E - Edit the wccmmud.ini file (only if it is small)\r"
                        "L - Change the limits for defunct user checking\r"
                        "A - Addon module activation codes\r"
                        "X - Exit to Main Menu\r\r");
                    prf(PROMPT_SYSOP);
                    usrptr->substt=SUBST_SYSOP_MENU;
               }
               else {
                    /* append mode: create the file if it is not there */
                    fp=fopen("WCCADDON.SYS","at");
                    if (fp != NULL) {
                         /*
                         one line per code: add-on number, colon, the code as
                         typed
                         */
                         fprintf(fp,"%ld:%s\n",ustate[usrnum].listkey,
                                 margv[0]);
                         fclose(fp);
                         prf("Activation code added.\r");
                         free_addon_sys();
                    }
                    else {
                         prf("Error opening file! Please create manually.\r");
                    }
                    /* only the sysop prompt, not the whole menu */
                    prf(PROMPT_SYSOP);
                    usrptr->substt=SUBST_SYSOP_MENU;
               }
               /* every branch: send what was prepared */
               tell_user(usrnum);
               update_sysop_status(UST_IDLE);
               return(1);
          }
     /* The sysop menu: one letter per job. */
     case SUBST_SYSOP_MENU:
          /*
          no choice: show the menu, or only the prompt when the line was an
          interrupt message
          */
          if (margc == 0) {
               if (!(usrptr->flags&INJOIP)) {
                    prf("\r[SYSOP MENU]\r\rC - Clear all saved evil points"
                        "\rCP- Clear all saved profiles (for resetting only"
                        ")\rU - Apply an update\r"
                        "R - Reindex the Limited Items  (RF = Full reindex)"
                        "\rD - Check for defunct MUD users, etc.\r"
                        "H - Check for item hoarders\r"
                        "I - Sysop Instructions (wccmmud.rln)\r"
                        "N - Sysop Release notes (wccmmsys.rel)\r"
                        "S - Online Sysop Command Help (wccmmsys.not)\r"
                        "B - Edit the sysop bulletin file\r"
                        "E - Edit the wccmmud.ini file (only if it is small"
                        ")\rL - Change the limits for defunct user checking"
                        "\rA - Addon module activation codes\r"
                        "X - Exit to Main Menu\r\r");
                    prf(PROMPT_SYSOP);
               }
               else {
                    prf("\r" PROMPT_SYSOP);
               }
               prf(ANSI_NORMAL);
               tell_user(usrnum);
          }
          /* X: leave the menu and show the main menu */
          else if (toupper(*margv[0]) == 'X') {
               usrptr->substt=SUBST_MAIN_MENU;
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
          }
          /*
          R: reindexing was moved to the offline recovery program; set the
          flag that makes it run at the next shutdown
          */
          else if (toupper(*margv[0]) == 'R') {
               needrecov=1;
               prf("This option has been obsoleted.  The offline recovery p"
                   "rogram will run after the next shutdown.\n");
               tell_user(usrnum);
          }
          /* E: edit WCCMMUD.INI in the sysop editor (only if it is small) */
          else if (toupper(*margv[0]) == 'E') {
               edit_mud_ini();
          }
          /* B: edit the sysop bulletin file */
          else if (toupper(*margv[0]) == 'B') {
               edit_sysop_bulletin();
          }
          /* A: addon activation (see SUBST_ADDON_NUMBER) */
          else if (toupper(*margv[0]) == 'A') {
               prompt_addon_code();
          }
          /* D: check for defunct (deleted) users and other leftovers */
          else if (toupper(*margv[0]) == 'D') {
               begin_user_xref();
          }
          /* H: check for item hoarders (users with limited items) */
          else if (toupper(*margv[0]) == 'H') {
               begin_user_item_xref();
          }
          /* L: show the defunct-user checking limits and ask for new ones */
          else if (toupper(*margv[0]) == 'L') {
               prf("Currently all users who have played less than %d minute"
                   "s,\r",purgemins);
               prf("or who have not played in %d days,\r",purgedays);
               prf("or who have less than %d experience,\r",purgeexp);
               prf("will be listed in the defunct user checking.\r");
               prf("New limit on minutes of play: ");
               tell_user(usrnum);
               usrptr->substt=SUBST_PURGE_MINUTES;
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /*
          I, N, S: show a text file with page breaks (the callback at the end
          of the listing is end_release_note_listing()).  These three end with
          their own exit rather than the shared one after the chain: that is
          the shape that reproduces the original's single jumps into the main
          menu's R option (3:5B6E, 5BB2, 5BF6).
          */
          else if (toupper(*margv[0]) == 'I') {
               btuxnf(usrnum,0,-19,22,"Hit any key to continue...");
               listing("WCCMMUD.RLN",end_release_note_listing);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          else if (toupper(*margv[0]) == 'N') {
               btuxnf(usrnum,0,-19,22,"Hit any key to continue...");
               listing("WCCMMSYS.REL",end_release_note_listing);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          else if (toupper(*margv[0]) == 'S') {
               btuxnf(usrnum,0,-19,22,"Hit any key to continue...");
               listing("WCCMMSYS.NOT",end_release_note_listing);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /*
          U: apply a database update (warns that a wrong file crashes the
          BBS)
          */
          else if (toupper(*margv[0]) == 'U') {
               usrptr->substt=SUBST_UPDATE_FILE;
               prf(ANSI_LTRED);
               prf("WARNING:  If you enter an invalid update database file "
                   "at\r");
               prf("          the following prompt, your board WILL CATASTR"
                   "O\r");
               prf("          and therefore crash.  Type X to stop now.\r");
               prf("\r");
               prf("What is the name of the update file: ");
               prf(ANSI_NORMAL);
               tell_user(usrnum);
          }
          /*
          C: clear all saved evil points; CP clears the saved profiles too
          (for resetting only).  Both start a polling job.
          */
          else if (toupper(*margv[0]) == 'C') {
               /* each part sends its own text (the original's 3:5C9E-5CF3) */
               if (toupper(margv[0][1]) == 'P') {
                    if (begin_clearing_permanent_info() != 0) {
                         prf("Clearing:  ");
                         usrptr->substt=SUBST_CLEARING;
                    }
                    else {
                         prf("Error - no clearing performed.\r");
                    }
                    tell_user(usrnum);
               }
               else {
                    if (begin_clearing_evil_points() != 0) {
                         prf("Clearing:  ");
                         usrptr->substt=SUBST_CLEARING;
                    }
                    else {
                         prf("Error - no clearing performed.\r");
                    }
                    tell_user(usrnum);
               }
          }
          /* not a menu letter: show the prompt again */
          else {
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
          }
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* Vacation menu (see LJNMISC / handle_vacation_input()) */
     case SUBST_VACATION:
          handle_vacation_input();
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* The main menu.  Entry: stop any polling job the channel had. */
     case SUBST_MAIN_MENU:
          /* stop_polling(usrnum) first: the player is not in the realm */
          stop_polling(usrnum);
          /*
          Hidden word "sysop" opens the sysop menu for players who hold the
          key.
          */
          if (sameas(margv[0],"sysop") && uflags[usrnum].sysop) {
               usrptr->substt=SUBST_SYSOP_MENU;
               prf("\r[SYSOP MENU]\r\rC - Clear all saved evil points\r"
                   "CP- Clear all saved profiles (for resetting only)\r"
                   "U - Apply an update\rR - Reindex the Limited Items  (RF"
                   " = Full reindex)\rD - Check for defunct MUD users, etc."
                   "\rH - Check for item hoarders\r"
                   "I - Sysop Instructions (wccmmud.rln)\r"
                   "N - Sysop Release notes (wccmmsys.rel)\r"
                   "S - Online Sysop Command Help (wccmmsys.not)\r"
                   "B - Edit the sysop bulletin file\r"
                   "E - Edit the wccmmud.ini file (only if it is small)\r"
                   "L - Change the limits for defunct user checking\r"
                   "A - Addon module activation codes\r"
                   "X - Exit to Main Menu\r\r");
               prf(PROMPT_SYSOP);
               /* colour reset, send, restore the message block */
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /*
          "changerace": a one-time race/class change, when the player may
          still do it (checked by can_user_change_race())
          */
          if (sameas(margv[0],"changerace")
           && can_user_change_race(usaptr->userid,NULL)) {
               usrptr->substt=SUBST_CHG_READHELP;
               prf("\rHave you read all the help files on the races and cla"
                   "sses?\r(You must answer YES to continue): ");
               tell_user(usrnum);
               rstmbk();
#ifdef GCWINNT
               update_sysop_status(UST_IDLE);
               return(1);
#endif
          }
#ifdef GCWINNT
          else if (margc > 0
          && (toupper(*margv[0]) == 'P' || toupper(*margv[0]) == 'E')) {
#else
          /*
          P (play) or E (enter): the checks before a player may enter the
          realm. This is where access to the game is controlled: the databases
          must be sound, there must be room for another player under the limit
          maxingame, the player needs the play key, a TCP/IP caller must be
          authorised, and his credits must last.
          */
          else if (margc > 0
           && (toupper(*margv[0]) == 'P' || toupper(*margv[0]) == 'E')) {
#endif
               int count;

               /* count the players already in the game */
               count=0;
               /*
               a damaged database: let the automatic update run up to 100
               passes and look again
               */
               if (dbcorrupt && check_database_problem()) {
                    i=0;
                    while (upddbopen && i < 100) {
                         i++;
                         automatic_update_polling_routine();
                    }
                    if (check_database_problem()) {
                         prf("There is a severe problem with the databases "
                             "on this system.\r");
                         if (upddbopen) {
                              prf("Keep trying to enter the game and it may"
                                  " resolve itself.\r");
                         }
                         else {
                              prf("It is not automatically resolvable.\r");
                              prf("Please ask your sysop to re-apply the la"
                                  "test database update.\n");
                         }
                         tell_user(usrnum);
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
               }
               /* how many players are in the game now */
               for (i=0 ; i < nterms ; i++) {
                    if (user_is_in_game(i)) {
                         count++;
                    }
               }
               /*
               Player limit: when maxingame players are in the game the new
               one is refused and told to ask the sysop to upgrade the user
               licence.  The first refusal is also reported to the error log
               ("Too many users").
               */
#ifdef GCWINNT
               if (count >= maxingame) {
#else
               if (maxingame <= count) {
#endif
                    prf(ANSI_WHITE);
                    prf("\rWe're sorry, but the game is currently full.\r");
                    prf("Please ask your sysop to upgrade his/her user lice"
                        "nse!\r\r");
                    prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    if (!fullogged) {
                         fullogged=1;
                         internal_error("Too many users",-1);
                    }
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               /*
               The play key: PLAYKEY is needed (NOPLAYKY denies it unless he
               is a sysop).
               */
               if (!haskey(playkey)
                || (haskey(noplayky) && !haskey(sysopkey))) {
                    prf(ANSI_WHITE);
                    prf("\rWe're sorry, but you do not have the appropriate"
                        " key to play this game.\r");
                    prf("Please ask your sysop for access.\r"
                        "\r");
                    /* the bare main menu prompt, then send */
                    prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               else {
                    /*
                    Callers on sub-BBS TCP/IP channels (legend letter "d") must
                    pass user_ip_is_authorized(); otherwise they are told to
                    ask their sysop to buy MajorMUD from the publisher.
                    */
                    if (subbbs && uidarr[channel[usrnum]].sing == 'd'
                     && !user_ip_is_authorized(usrnum)) {
                         prf(ANSI_WHITE);
                         prf("\rWe're sorry but you may not play MajorMUD on "
                             "thi"
                             "s system.\r");
                         prf("Please contact your local sysop and ask them to"
                             " pu"
                             "rchase MajorMUD from\r");
                         prf("Metropolis (http://www.majormud.com or 913-661-"
                             "060"
                             "1)\r");
                         /* the bare main menu prompt, then send */
                         prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                         prf(ANSI_NORMAL);
                         tell_user(usrnum);
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /*
                    remember how many players there are for the polling code
                    */
                    nplaying=count;
                    /*
                    Credit charging: if the sysop charges credits and the
                    player cannot pay, and has neither the free-play key
                    (NOPAYKEY) nor the no-kick key (NOKICKEY), he may not play.
                    */
                    if (gamcrd > 0 && !otstcrd(usrnum,(long)gamcrd,0)
                     && !haskey(nopaykey) && !haskey(nokickey)) {
                         prf(ANSI_CLRLINE ANSI_LTRED);
                         prf("You have run out of credits for Major Mud.\r");
                         /* the main menu prompt, then send */
                         prf("\r\x1B[1;30m[\x1B[0mMAJORMUD"
                             "\x1B[1;30m]\x1B[0m: ");
                         prf(ANSI_NORMAL);
                         tell_user(usrnum);
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /*
                    No character yet (load_player() found none): create one and
                    send the player to the race list.
                    */
                    if (!load_player(usrnum)) {
                         btuxnf(usrnum,0,19);
                         create_player(usrnum);
                         prf(ANSI_WHITE);
                         prf("Please choose a race from the following "
                             "list:\r");
                         tell_user(usrnum);
                         display_race_list(0);
                         setmbk(textmb);
                         prfmsg(CHSRACE);
                         rstmbk();
                         tell_user(usrnum);
                         usrptr->substt=SUBST_NEW_RACE;
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /* an existing character; with no record, leave */
                    plr=get_player(usrnum);
                    if (plr == NULL) {
                         update_sysop_status(UST_IDLE);
                         return(0);
                    }
                    /*
                    a character whose stats were reset must go through the
                    editor again
                    */
                    if (plr->status2&ST2_STATRESET) {
                         edit_character_stats(0);
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /*
                    SAVEKEY (paying): remember that the account has paid.
                    Without the key the character may not be played (unpaid
                    accounts cannot save characters) and the player returns to
                    the main menu.
                    */
                    if (haskey(savekey)) {
                         plr->settings|=PS_PAYING;
                    }
                    else {
                         plr->settings&=~PS_PAYING;
                         prf("You have previously created a character while y"
                             "ou "
                             "where paying.\r");
                         prf("As unpaid accounts may not save characters, you"
                             " ma"
                             "y not play this\r");
                         prf("character until you have switched to a paying c"
                             "las"
                             "s again.\r");
                         tell_user(usrnum);
                         usrptr->substt=SUBST_MAIN_MENU;
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /*
                    Over the level limit for unpaid play (demolvl) without the
                    key that lifts it (NODMOKEY): back to the main menu.
                    */
                    if (plr->level > demolvl && !haskey(nodmokey)) {
                         prf("You have trained too far to continue playing wi"
                             "th "
                             "an unpaid account.\r");
                         prf("Please contact your sysop to purchase time on t"
                             "his"
                             " system to continue\r");
                         prf("playing MajorMUD.\r");
                         usrptr->substt=SUBST_MAIN_MENU;
                         rstmbk();
                         update_sysop_status(UST_IDLE);
                         return(1);
                    }
                    /* All checks passed: enter the realm. */
                    start_screen_mode(usrnum);
                    /*
                    "entering the game" text, start screen mode and the polling
                    job
                    */
                    prfmsg(USRFOLED);
                    tell_user(usrnum);
                    display_recovery_mode_status();
                    begin_polling(usrnum,ljngame_user_polling_routine);
#ifdef GCWINNT
                    if (uflags[usrnum].ingame == 3) {
                         uflags[usrnum].ingame=4;
                    }
#endif
                    usrptr->substt=SUBST_PLAYING;
                    display_sysop_bulletin();
                    /*
                    Tournament play (the sysop switch is 2): announce it and,
                    for a player with no time online yet this login (sesstime
                    0), start him in map 1, room 0xE0 *(meaning of the room
                    inferred)*
                    */
                    if (tournament == 2) {
                         prf("*** MajorMUD Tournament Play enabled! ***\r");
                         tell_user(usrnum);
                         if (plr->sesstime == 0) {
                              plr->map=1L;
                              plr->room=0xE0L;
                         }
                    }
                    /* show the room and the prompt */
                    display_room_desc(usrnum,plr->verbose,0,-1,0);
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    /* tell the others, unless the player is invisible */
#ifdef GCWINNT
                    if (!(usroff(usrnum)->flags&INVISB)) {
#else
                    if (!(user[usrnum].flags&INVISB)) {
#endif
                         prf(ANSI_CLRLINE);
                         prf("%s just entered the Realm.\r",
                             get_user_name(usrnum));
                         tell_game(usrnum,PF_NOENTRYMSG,TELL_PROMPT,
                                   TELL_NOCOLOR);
                    }
                    /* kill-check on entry (a player who died offline) */
                    check_kill_user(NULL,usrnum);
                    rstmbk();
#ifndef GCWINNT
                    /* rebuild the list of players for the WHO displays */
#endif
                    rebuild_user_list();
#ifdef GCWINNT
                    update_sysop_status(UST_IDLE);
                    return(1);
#endif
               }
          }
          /* V: the vacation menu, when the sysop allows vacations */
          else if (margc > 0 && toupper(*margv[0]) == 'V' && vacavail) {
               display_vacation_menu();
               tell_user(usrnum);
               usrptr->substt=SUBST_VACATION;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /*
          X: leave MajorMUD: free the channel's buffers and return 0.  A zero
          from sttrou() sends the player back to the parent menu page.
          */
          else if (margc > 0 && toupper(*margv[0]) == 'X') {
               cleanup_when_user_leaves(usrnum);
               clear_player(usrnum);
               usrptr->flags&=~NOGLOB;
               prfmsg(LEAVEMNU);
               rstrxf();
               rstmbk();
               if (ustate[usrnum].inpbuf != NULL) {
                    release_pool_buffer(ustate[usrnum].inpbuf);
                    ustate[usrnum].inpbuf=NULL;
                    ustate[usrnum].echocol=0;
               }
               end_screen_mode(usrnum);
               update_sysop_status(UST_IDLE);
               return(0);
          }
          /* R: show the release notes (WCCMMUD.NOT) page by page */
          else if (margc > 0 && toupper(*margv[0]) == 'R') {
               btuxnf(usrnum,0,-19,22,"Hit any key to continue...");
               listing("WCCMMUD.NOT",end_release_note_listing);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* H: help list */
          else if (margc > 0 && toupper(*margv[0]) == 'H') {
               prf(ANSI_NORMAL);
               help_text(NULL);
               prf(ANSI_NORMAL);
               prf("Enter Help Topic (x=exit,?=list) >");
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_HELP;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /*
          I: the information screen (credits).  ANSI terminals get a
          framed screen, others plain text.
          */
          else if (margc > 0 && toupper(*margv[0]) == 'I') {
               if (usaptr->ansifl&ANSON) {
                    prf("\x1B[40m\x1B[2J\x1B[1C\x1B[0m");
                    prf("\332\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\277\x1B[2;1H ");
                    prf("\263\x1B[76C\263\x1B[3;1H ");
                    prf("\263\x1B[27C\x1B[1;34mM A J O R   M U D\x1B[32C"
                        "\x1B[0m\263\x1B[4;1H ");
                    prf("\263\x1B[76C\263\x1B[5;1H ");
                    prf("\263    We would like to thank the users of the "
                        "following boards in their\x1B[7C\263\x1B[6;1H ");
                    prf("\263    assistance and ideas during the BETA "
                        "testing phase of this "
                        "program.\x1B[5C\263\x1B[7;1H ");
                    prf("\263\x1B[76C\263\x1B[8;1H ");
                    prf("\263\x1B[6CArgus Information\x1B[5CGameland\x1B["
                        "13CRock Garden\x1B[16C\263\x1B[9;1H ");
                    prf("\263\x1B[6CComputer Source\x1B[7CGranola "
                        "Board\x1B[8CThe ADEPT\x1B[18C\263\x1B[10;1H ");
                    prf("\263\x1B[6CComputrek\x1B[13CMagic "
                        "Bus\x1B[12CThe Castle\x1B[17C\263\x1B[11;1H ");
                    prf("\263\x1B[6CCreative Cafe\x1B[9CMalum\x1B[16CThe "
                        "Imposium\x1B[15C\263\x1B[12;1H ");
                    prf("\263\x1B[6CCybercomm\x1B[13CMasterpiece\x1B[10CT"
                        "he Link          \x1B[9C\263\x1B[13;1H ");
                    prf("\263\x1B[6CCyberspace\x1B[12CMetropolis\x1B[11CT"
                        "rilogy\x1B[20C\263\x1B[14;1H ");
                    prf("\263\x1B[6CFarwest\x1B[15CMulti-comm\x1B[11CWest"
                        " Coast Connection\x1B[6C\263\x1B[15;1H ");
                    prf("\263\x1B[76C\263\x1B[16;1H ");
                    prf("\263   If you wish to contact the creators of "
                        "MajorMUD, visit our website at    "
                        "\263\x1B[17;1H ");
                    prf("\263   http://www.majormud.com                  "
                        "                                \263\x1B[18;1H "
                        "");
                    prf("\263\x1B[76C\263\x1B[19;1H ");
                    prf("\263\x1B[76C\263\x1B[20;1H ");
                    prf("\263\x1B[8C\x1B[1;30mCopyright (c) 1992-2001 "
                        "Metropolis Inc. All Rights Reserved.        "
                        "\x1B[0m\263\x1B[21;1H ");
                    prf("\300\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\304\304\304\304\304\304\304"
                        "\304\304\304\304\304\331\x1B[22;1H");
                    prf("\x1B[23;1H\x1B[24;1H\x1B[25;1H\x1B[0m\x1B[255D");
               }
               else {
                    prf(" +----------------------------------------------"
                        "------------------------------+\r");
                    prf(" |                                              "
                        "                              |\r");
                    prf(" |                           M A J O R   M U D  "
                        "                              |\r");
                    prf(" |                                              "
                        "                              |\r");
                    prf(" |    We would like to thank the users of the "
                        "following boards in their       |\r");
                    prf(" |    assistance and ideas during the BETA "
                        "testing phase of this program.     |\r");
                    prf(" |                                              "
                        "                              |\r");
                    prf(" |      Argus Information     Gameland          "
                        "   Rock Garden                |\r");
                    prf(" |      Computer Source       Granola Board     "
                        "   The ADEPT                  |\r");
                    prf(" |      Computrek             Magic Bus         "
                        "   The Castle                 |\r");
                    prf(" |      Creative Cafe         Malum             "
                        "   The Imposium               |\r");
                    prf(" |      Cybercomm             Masterpiece       "
                        "   The Link                   |\r");
                    prf(" |      Cyberspace            Metropolis        "
                        "   Trilogy                    |\r");
                    prf(" |      Farwest               Multi-comm        "
                        "   Dreamscape OES             |\r");
                    prf(" |                                              "
                        "                              |\r");
                    prf(" |  If you wish to contact the creators of "
                        "MajorMUD, please visit our         |\r");
                    prf(" |  website at http://www.majormud.com          "
                        "                              |\r");
                    prf(" |                                              "
                        "                              |\r");
                    prf(" |                                              "
                        "                              |\r");
                    prf(" |      Copyright (c) 1992-2001 Metropolis Inc. "
                        "All Rights Reserved.          |\r");
                    prf(" +----------------------------------------------"
                        "------------------------------+\r\r");
               }
               /* the bare main menu prompt, then send */
               prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          else {
               /*
               C: statistics of the game (numbers of rooms, monsters and
               so on)
               */
               if (margc > 0 && toupper(*margv[0]) == 'C') {
                    if (usaptr->ansifl&ANSON) {
                         prf("\x1B[40m\x1B[2J\x1B[1C\x1B[0m");
                         prf("\332\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\277\x1B[2;1H "
                             "");
                         prf("\263\x1B[76C\263\x1B[3;1H ");
                         prf("\263\x1B[27C\x1B[1;34mM A J O R   M U "
                             "D\x1B[32C\x1B[0m\263\x1B[4;1H ");
                         prf("\263\x1B[76C\263\x1B[5;1H ");
                         prf("\263    Here are some statistical pieces "
                             "of information regarding the 1.1  "
                             "\x1B[5C\263\x1B[6;1H ");
                         prf("\263    release of MajorMUD (with all the "
                             "addons activated):               "
                             "\x1B[5C\263\x1B[7;1H ");
                         prf("\263\x1B[76C\263\x1B[8;1H ");
                         prf("\263\x1B[6CRooms:    over 19,000           "
                             " \x1B[10C           \x1B[16C\263\x1B[9;1H "
                             "");
                         prf("\263\x1B[6CMonsters: over 750              "
                             "   \x1B[8C         \x1B[18C\263\x1B[10;1H "
                             "");
                         prf("\263\x1B[6CItems:    over 1800            "
                             "\x1B[12C          \x1B[17C\263\x1B[11;1H ");
                         prf("\263\x1B[6CSpells:   over 1200             "
                             "\x1B[12C          \x1B[17C\263\x1B[12;1H ");
                         prf("\263\x1B[6CShops:    over 150             "
                             "\x1B[12C          \x1B[17C\263\x1B[13;1H ");
                         prf("\263\x1B[6CClasses:  15                   "
                             "\x1B[12C          \x1B[17C\263\x1B[14;1H ");
                         prf("\263\x1B[6CRaces:    13                   "
                             "\x1B[12C          \x1B[17C\263\x1B[15;1H ");
                         prf("\263\x1B[76C\263\x1B[16;1H ");
                         prf("\263\x1B[76C\263\x1B[17;1H ");
                         prf("\263\x1B[76C\263\x1B[18;1H ");
                         prf("\263\x1B[76C\263\x1B[19;1H ");
                         prf("\263\x1B[76C\263\x1B[20;1H ");
                         prf("\263\x1B[8C\x1B[1;30mCopyright (c) "
                             "1992-2001 Metropolis Inc. All Rights "
                             "Reserved.        \x1B[0m\263\x1B[21;1H ");
                         prf("\300\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\304\304\304"
                             "\304\304\304\304\304\304\304\331\x1B[22;1H"
                             "");
                         prf("\x1B[23;1H\x1B[24;1H\x1B[25;1H\x1B[0m\x1B[2"
                             "55D");
                    }
                    else {
                         prf(" +-----------------------------------------"
                             "-----------------------------------+\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                           M A J O R   M "
                             "U D                                |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |    Here are some statistical pieces of "
                             "information regarding the 1.1       |\r");
                         prf(" |    release of MajorMUD (with all the "
                             "addons activated):                    |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |      Rooms:    over 19,000              "
                             "                                   |\r");
                         prf(" |      Monsters: over 750                 "
                             "                                   |\r");
                         prf(" |      Items:    over 1800                "
                             "                                   |\r");
                         prf(" |      Spells:   over 1200                "
                             "                                    |\r");
                         prf(" |      Shops:    over 150                 "
                             "                                   |\r");
                         prf(" |      Classes:  15                       "
                             "                                   |\r");
                         prf(" |      Races:    13                       "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |      Copyright (c) 1992-2001 Metropolis "
                             "Inc. All Rights Reserved.          |\r");
                         prf(" +-----------------------------------------"
                             "-----------------------------------+\r\r");
                    }
                    /* the bare main menu prompt, then send */
                    prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               /* A: about / credits screen */
               else if (margc > 0 && toupper(*margv[0]) == 'A') {
                    if (usaptr->ansifl&ANSON) {
                         prf("\x1B[0m\r   \x1B[35m_______________________"
                             "___________________________________________"
                             "_______\r\r                              "
                             "\x1B[1;34mM A J O R  M U D\r\r    "
                             "\x1B[0mThe following people have been "
                             "involved in the development of this "
                             "game\r\r                     "
                             "\x1B[35mDoretta Watson   [ Project Manager "
                             " ]\r                     Craig Maddux     "
                             "[   Programmer     ]\r                     "
                             "Dion Spanggaard  [   Programmer     ] \r   "
                             "                  Isaac Stewart    [ "
                             "Writing / Design ]\r                     "
                             "Shannon Stewart  [ Writing / Design ]\r\r  "
                             "  \x1B[37mSpecial thanks to Ed McCullough, "
                             "Darren Kamensek, Scott Kahler and last\r   "
                             "     but not least the numerous Beta "
                             "Testers that have devoted immense\r        "
                             "        effort towards making MajorMUD a "
                             "better game!\r\r\r\r\r        Copyright "
                             "(c) 1993-2001 Metropolis Inc.   All Rights "
                             "reserved.\r        Originally by Lance "
                             "Neumann and West Coast Creations "
                             "1993-1999\r\r   \x1B[35m___________________"
                             "___________________________________________"
                             "___________\r\r");
                    }
                    else {
                         prf(" +-----------------------------------------"
                             "-----------------------------------+\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                           M A J O R   M "
                             "U D                                |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" | The following people have been involved "
                             "in the development of this game    |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                     Ed McCullough   [ "
                             "Project Manager ]                    |\r");
                         prf(" |                     Dion Spanggaard [   "
                             "Programmer    ]                    |\r");
                         prf(" |                     Isaac Stewart   [ "
                             "Writing/Design  ]                    |\r");
                         prf(" |                     Shannon Stewart [ "
                             "Writing/Design  ]                    |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |  Special thanks to Ed McCullough, "
                             "Darren Kamensek, Scott Kahler and last   "
                             "|\r");
                         prf(" |     but not least the numerous Beta "
                             "Testers that have devoted immense      |\r"
                             "");
                         prf(" |              effort towards making "
                             "MajorMUD a better game!                 |\r"
                             "");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |                                         "
                             "                                   |\r");
                         prf(" |      Copyright (c) 1993-2004 Metropolis "
                             "Inc. All rights reserved.          |\r");
                         prf(" |     Originally by Lance Neumann and "
                             "West Coast Creations 1993-1999         |\r"
                             "");
                         prf(" +-----------------------------------------"
                             "-----------------------------------+\r\r");
                    }
                    /* the bare main menu prompt, then send */
                    prf("\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               /* T: top ten list */
               else if (margc > 0 && toupper(*margv[0]) == 'T') {
                    display_only_topten();
#ifdef GCWINNT
                    prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
#else
                    /*
                    then the main menu prompt (a goto here, unlike G and S:
                    with the prompt written out the compiler's output
                    differs from the original's)
                    */
                    goto main_prompt;
#endif
               }
               /* G: top gangs */
               else if (margc > 0 && toupper(*margv[0]) == 'G') {
                    display_top_gangs(10);
                    /* then the main menu prompt */
                    prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               /* S or W: scan the players in the game */
               else if (margc > 0
                && (toupper(*margv[0]) == 'S'
                    || toupper(*margv[0]) == 'W')) {
                    display_scan_of_users(0);
                    /* then the main menu prompt */
                    prf("\r\x1B[1;30m[\x1B[0mMAJORMUD\x1B[1;30m]\x1B[0m: ");
                    prf(ANSI_NORMAL);
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               else {
                    /*
                    Any other word may belong to an add-on module: when
                    call_addon_command_hooks() takes it, nothing more is
                    shown here; otherwise the menu or the prompt follows
                    */
                    if (margc == 0 || !call_addon_command_hooks()) {
                         /* empty input, no interrupt: show the menu */
                         if (!(usrptr->flags&INJOIP) && margc == 0) {
                              /*
                              (the compiler shares this call with the sysop
                              menu's X branch: the original jumps there,
                              3:6C3A to 59A7)
                              */
                              prf_menu(usrnum);
                              prf(ANSI_NORMAL);
                              tell_user(usrnum);
                         }
                         /* otherwise the prompt, after a complaint */
                         else {
                              /* unknown word */
                              if (margc != 0) {
                                   prf("\rInvalid Option.");
                              }
#ifdef GCWINNT
                              prf("\r\x1B[1;30m[\x1B[0mMAJORMUD"
                                       "\x1B[1;30m]\x1B[0m: ");
#else
                         main_prompt:
                              prf("\r\x1B[1;30m[\x1B[0mMAJORMUD"
                                  "\x1B[1;30m]\x1B[0m: ");
#endif
                              prf(ANSI_NORMAL);
                              tell_user(usrnum);
                         }
                         /* either way: restore the message block */
                         rstmbk();
                    }
               }
          }
          /*
          The menu's shared exit: changerace, P/E, T and the last choice (the
          menu or the prompt) end here (the original's play/enter code jumps
          to it: the dead jump at 3:63AA); the other choices return by
          themselves.
          */
          update_sysop_status(UST_IDLE);
          return(1);
#ifdef GCWINNT
     /* every path of the main menu has returned by now */
#else
          /* every path of the main menu has returned by now */
#endif
     /* Race change, question 1: "Have you read all the help files?" (YES) */
     case SUBST_CHG_READHELP:
          if (margc == 0 || !sameas(margv[0],"yes")) {
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          prf("\rDo you understand that you have only a short time to chang"
              "e the decision you are making?\r"
              "(You must answer YES to continue): ");
          tell_user(usrnum);
          usrptr->substt=SUBST_CHG_TIMELIMIT;
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* question 2: "Do you understand you have only a short time?" (YES) */
     case SUBST_CHG_TIMELIMIT:
          if (margc == 0 || !sameas(margv[0],"yes")) {
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          prf("\rDo you understand that your sysop can never change your "
              "race or class for you?\r(You must answer YES to "
              "continue): ");
          tell_user(usrnum);
          usrptr->substt=SUBST_CHG_NOSYSOP;
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     question 3: "Your sysop can never change your race or class" (YES); then
     the race list
     */
     case SUBST_CHG_NOSYSOP:
          if (margc == 0 || !sameas(margv[0],"yes")) {
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          prf(ANSI_WHITE);
          prf("Please choose a race from the following list:\r");
          tell_user(usrnum);
          display_race_list(0);
          setmbk(textmb);
          prfmsg(CHSRACE);
          rstmbk();
          tell_user(usrnum);
          usrptr->substt=SUBST_CHG_RACE;
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* Never set by this DLL; same as the new-character race list. */
     case SUBST_NEW_CHAR:
          prf(ANSI_WHITE);
          prf("Please choose a race from the following list:\r");
          tell_user(usrnum);
          display_race_list(0);
          setmbk(textmb);
          prfmsg(CHSRACE);
          rstmbk();
          tell_user(usrnum);
          usrptr->substt=SUBST_NEW_RACE;
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Race choice, for a new character (SUBST_NEW_RACE) or a race change
     (SUBST_CHG_RACE).
     */
     case SUBST_NEW_RACE:
     case SUBST_CHG_RACE:
          /* no input */
          if (margc == 0) {
               prf("You must choose a race. [ ? for help ]");
               tell_user(usrnum);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* X: back to the main menu */
          if (toupper(*margv[0]) == 'X') {
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* ? or HELP: the race list, or help on the race named */
          if (toupper(*margv[0]) == '?' || sameas(margv[0],"help")) {
               if (margc == 1) {
                    display_race_list(0);
               }
               else {
                    rstrin();
                    help_text(margv[1]);
               }
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* a race number */
          racenum=atoi(margv[0]);
          /*
          race change: one_time_race_change() does the change and uses up the
          player's change
          */
          if (usrptr->substt == SUBST_CHG_RACE) {
               if (!one_time_race_change(usaptr->userid,racenum)) {
                    prf("You must choose a valid race. [ ? for help ]");
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               prf(ANSI_WHITE);
               /*
               the class may be changed too (classchg): go on to the class
               list
               */
               if (classchg) {
                    prf("Please choose a class from the following list:\r");
                    display_class_list(0);
                    setmbk(textmb);
                    prfmsg(CHSCLASS);
                    rstmbk();
                    usrptr->substt=SUBST_CHG_CLASS;
               }
               else {
                    /* done: back to the main menu */
                    prf("You have now completed your race change.\r");
                    prf("Don't forget that there is a time limit after which "
                        "you cannot change again.\r");
                    prf("Press <enter> to continue.\r");
                    usrptr->substt=SUBST_MAIN_MENU;
               }
               /* either way: send the text, restore the message block */
               tell_user(usrnum);
#ifndef GCWINNT
          /*
          race_done and race_refused (below) are labels used by no goto.  They
          only end a block of the compiler's code there, which reproduces the
          original's jumps: without race_refused the main menu prompt's copy
          and the race refusal's (3:6F7C) are merged differently, without
          race_done the dead jump at 3:6F5C goes elsewhere.  What made the
          original's blocks end there is not known.
          */
          race_done:
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* new character: store the race */
          else if (!set_user_race(usrnum,racenum)) {
               prf("You must choose a valid race. [ ? for help ]");
          race_refused:
               tell_user(usrnum);
#endif
          }
          else {
#ifdef GCWINNT
               if (!set_user_race(usrnum,racenum)) {
                    prf("You must choose a valid race. [ ? for help ]");
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
#endif
               prf(ANSI_WHITE);
               prf("Please choose a class from the following list:\r");
               display_class_list(0);
               setmbk(textmb);
               prfmsg(CHSCLASS);
               rstmbk();
               tell_user(usrnum);
               usrptr->substt=SUBST_NEW_CLASS;
          }
          /* both: restore the message block */
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* Class choice, for a new character or a class change */
     case SUBST_NEW_CLASS:
     case SUBST_CHG_CLASS:
          /* no input */
          if (margc == 0) {
               prf(ANSI_WHITE);
               prf("You must choose a class. [ ? for help ]");
               tell_user(usrnum);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* X: back to the main menu */
          if (toupper(*margv[0]) == 'X') {
               prf_menu(usrnum);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* ? or HELP: the class list, or help on the class named */
          if (toupper(*margv[0]) == '?' || sameas(margv[0],"help")) {
               if (margc == 1) {
                    display_class_list(0);
                    /*
                    only this path calls rstmbk(); the topic path below does
                    not (the original's code is the same)
                    */
                    rstmbk();
               }
               else {
                    rstrin();
                    help_text(margv[1]);
               }
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /* a class number */
          classnum=atoi(margv[0]);
          /* class change: one_time_class_change() does it */
          if (usrptr->substt == SUBST_CHG_CLASS) {
               if (!one_time_class_change(usaptr->userid,classnum)) {
                    prf("You must choose a valid class. [ ? for help ]");
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               prf(ANSI_WHITE);
               prf("You have now completed your class change.\r");
               prf("Don't forget that there is a time limit after which you "
                   "cannot change again.\r");
               prf("Press <enter> to continue.\r");
               tell_user(usrnum);
               usrptr->substt=SUBST_MAIN_MENU;
          }
          /* new character: store the class */
          else {
               if (!set_user_class(usrnum,classnum)) {
                    prf(ANSI_WHITE);
                    prf("You must choose a valid class. [ ? for help ]");
                    tell_user(usrnum);
                    rstmbk();
                    update_sysop_status(UST_IDLE);
                    return(1);
               }
               /*
               Good-aligned races (evil points at most 0) and servers with the
               ENABLAWF option may let the player choose to be lawful;
               otherwise the stat roll follows at once.
               */
               plr=get_player(usrnum);
               if ((plr != NULL && plr->evil > 0) || !enablawf) {
                    /* roll the stats and start the new-character editor */
                    roll_stats(usrnum);
                    edit_character_stats(1);
               }
               /* ask the lawful question (WCCTEXT GOODTEXT and GOODPMPT) */
               else {
                    setmbk(textmb);
                    prfmsg(GOODTEXT);
                    prfmsg(GOODPMPT);
                    rstmbk();
                    tell_user(usrnum);
                    usrptr->substt=SUBST_NEW_LAWFUL;
               }
          }
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     Answer to "Do you want to be Lawful?": Y forces him lawful (lawful -10,
     evil points -51); N takes the force off (negative evil points become 0).
     Then the stats are rolled and the editor starts.
     */
     case SUBST_NEW_LAWFUL:
          plr=get_player(usrnum);
          if (margc == 1 && toupper(*margv[0]) == 'Y') {
               if (plr != NULL) {
                    plr->lawful=-10;
                    plr->evil=-51;
               }
          }
          else if (margc == 1 && toupper(*margv[0]) == 'N') {
               if (plr != NULL) {
                    plr->lawful=0;
                    /* negative evil points become 0 */
                    if (plr->evil < 0) {
                         plr->evil=0;
                    }
               }
          }
          /* neither: ask again */
          else {
               prf("You must respond with a Y or an N.\r");
               setmbk(textmb);
               prfmsg(GOODPMPT);
               /* back from WCCTEXT, send, and the case's usual exit */
               rstmbk();
               tell_user(usrnum);
               rstmbk();
               update_sysop_status(UST_IDLE);
               return(1);
          }
          /*
          Y or N: roll the new character's stats and start the stat editor
          (edit_character_stats(1): the editor for a new character).  The
          class case above has the same two calls; the original wrote them
          in both places (3:71A7 and the dead stubs at 3:72E9/72EC, which
          only an own copy here produces).
          */
          roll_stats(usrnum);
          edit_character_stats(1);
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* Gang disband: "Are you sure you want to disband <gang>?" (Y) */
     case SUBST_DISBAND:
          if (margc == 1 && toupper(*margv[0]) == 'Y') {
               struct gang *gng;

               /*
               look up the player and his gang; with no record for either
               there is nothing to disband, and he only goes back to the realm
               */
               plr=get_player(usrnum);
               if (plr != NULL) {
                    gng=get_gang_data(plr->gang);
                    if (gng != NULL) {
                         /* tell the gang it is gone, remove the leader */
                         prf("The gang %s has now been disbanded.\r",
                             gng->name);
                         prf("The name may not be used again until all memb"
                             "ers have entered the game!\r");
                         tell_gang(plr->gang,usrnum);
                         remove_from_gang(usrnum,plr->gang);
                         prf_prompt(usrnum);
                         tell_user(usrnum);
                    }
               }
          }
          /* any other answer: keep the gang */
          else {
               prf("Your gang has not been disbanded.\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          /* either way: back to the realm */
          usrptr->substt=SUBST_PLAYING;
          update_sysop_status(UST_IDLE);
          return(1);
     /*
     SUICIDE: the player typed the suicide password.  No password set and none
     typed, or a match, kills the character (commit_suicide()). (sic) plr is
     not tested for NULL here, as in the original.
     */
     case SUBST_SUICIDE:
          plr=get_player(usrnum);
          /* wrong password (or an empty one): back to the realm */
          if ((margc == 0 && strlen(plr->suicpw) != 0)
           || (margc > 0 && !sameas(margv[0],plr->suicpw))
           || (margc > 0 && strlen(plr->suicpw) == 0)) {
               usrptr->substt=SUBST_PLAYING;
               echon();
               prf("\rInvalid password specified.\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          /* right password: echo back on and carry out the suicide */
          else {
               echon();
               /* the character is gone: back to the main menu */
               if (commit_suicide(usrnum)) {
                    usrptr->substt=SUBST_MAIN_MENU;
               }
               else {
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    usrptr->substt=SUBST_PLAYING;
               }
          }
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* SET SUICIDE, step 1: the current password (when one is set) */
     case SUBST_SUICIDE_OLDPW:
          plr=get_player(usrnum);
          /* (sic) no record: state reset, but plr is still used below */
          if (plr == NULL) {
               usrptr->substt=SUBST_PLAYING;
          }
          /* nothing typed and a password is set: cancel */
          if (margc == 0 && strlen(plr->suicpw) != 0) {
               echon();
               usrptr->substt=SUBST_PLAYING;
               prf("\rPassword NOT changed\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          /* right (or no password set): ask for the new one, echo off */
          else if (margc == 0 || sameas(margv[0],plr->suicpw)) {
               usrptr->substt=SUBST_SUICIDE_NEWPW;
               prf(ANSI_CLRLINE);
               prf("Enter New Password:");
               tell_user(usrnum);
          }
          /* wrong current password */
          else {
               echon();
               usrptr->substt=SUBST_PLAYING;
               prf("\rInvalid password!");
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
     /* SET SUICIDE, step 2: the new password, 8 characters at most */
     case SUBST_SUICIDE_NEWPW:
          /* nothing typed: password not changed */
          if (margc == 0) {
               echon();
               usrptr->substt=SUBST_PLAYING;
               prf("\rPassword NOT changed\r");
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          /* too long: ask again */
          else if (strlen(margv[0]) > 8) {
               prf("\rThe password may not be longer than 8 characters.\r");
               prf("Enter New Password:");
               tell_user(usrnum);
          }
          else {
               struct player *plr2;

               /* store the new password in the player's record */
               plr2=get_player(usrnum);
               /* no record: nothing to store */
               if (plr2 == NULL) {
                    usrptr->substt=SUBST_PLAYING;
                    prf("\rPassword not changed\r");
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifndef GCWINNT
               /* store it, echo back on, back to the realm */
#endif
               else {
                    strcpy(plr2->suicpw,margv[0]);
                    usrptr->substt=SUBST_PLAYING;
                    prf("\rPassword changed\r");
                    echon();
                    prf_prompt(usrnum);
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
#ifdef GCWINNT
               tell_user(usrnum);
#endif
          }
          rstmbk();
          update_sysop_status(UST_IDLE);
          return(1);
#ifndef GCWINNT
     /* Paged lists (TOPTEN, gang list): X interrupts the paging. */
#endif
     case SUBST_LISTING:
          if (margc == 1 && toupper(*margv[0]) == 'X') {
               usrptr->substt=SUBST_PLAYING;
               ustate[usrnum].flags&=~USF_TOPTEN;
               prf("Command interrupted.\r");
               tell_user(usrnum);
          }
          update_sysop_status(UST_IDLE);
          return(1);
     /* Sysop user report paging: X interrupts it. */
     case SUBST_USER_REPORT:
          if (margc == 1 && toupper(*margv[0]) == 'X') {
               usrptr->substt=SUBST_PLAYING;
               ustate[usrnum].flags&=~USF_REPORT;
               prf("Sysop user report interrupted\r");
               tell_user(usrnum);
          }
          /*
          set the status line back to idle and tell the kernel to stay in this
          module (return 1)
          */
          update_sysop_status(UST_IDLE);
          return(1);
     /* Substate 1 is never set by this DLL; it behaves like SUBST_PLAYING. */
     case SUBST_PLAY_ALT:
          usrptr->substt=SUBST_PLAYING;
     /* In the realm: the line is a game command.  execute_input() runs it. */
     case SUBST_PLAYING:
          /* run the game command and give its result back to the kernel */
          rc=execute_input(0);
          update_sysop_status(UST_IDLE);
          rstmbk();
#ifdef GCWINNT
          break;
#else
          return(rc);
#endif
     }
#ifdef GCWINNT
     return(rc);
#else
     return(1);
#endif
}

/*
Character-mode input: collects a player's keystrokes one at a time while
the channel is in character mode (USF_CHARMODE in ustate[].flags), echoes
them, and hands the finished line to the normal input handler when the
player presses Enter.  It is exported, but the only caller found in the
module is the kernel's status routine ljngame_stsrou() (status INBLK),
which passes the channel number.

The line is kept in a 256-byte buffer from the pool (get_pool_buffer()),
ustate[unum].inpbuf, with its length in ustate[unum].inplen, so a line
typed over several calls is not lost.  Keys handled:

  * Backspace (8) and Tab (9): echo the key and drop the last character;
  * Enter (CR 13 or LF 10): copy the line into the kernel's input[],
    parse it (parsin()) and run it through ljngame_sttrou();
  * Ctrl-U (21): move the cursor back over the whole line and empty it;
  * ESC (27): start of an ANSI escape sequence.  ESC [ and the final
    letter (the cursor keys ESC [ A to ESC [ D) are swallowed, using
    ustate[unum].escstate to remember how far the sequence has got;
  * any other printable character (up to 0x7F) is echoed and added,
    up to 253 characters; anything else rings the bell.

When no buffer can be had, character mode is switched off for the
channel so that the kernel's normal line input takes over.
*/
void EXPORT
#ifdef GCWINNT
handle_CHAR_input(                 /* collect character-mode keystrokes    */
int unum)                          /*   channel number                     */
#else
handle_char_input(                 /* collect character-mode keystrokes    */
int unum)                          /*   channel number                     */
#endif
{
     char key[2];                  /* the key just read (see note below)   */
#ifdef GCWINNT
     char *buf;               /* the channel's line buffer            */
     char *src;               /* copy loop: next byte of the line     */
#else
     char huge *buf;               /* the channel's line buffer            */
     char huge *src;               /* copy loop: next byte of the line     */
#endif
     char *dst;                    /* copy loop: next byte of input[]      */
     int len;                      /* characters in the line so far        */
#ifndef GCWINNT

#endif
     /*
     (Note on key[2]: the compiled frame keeps the key byte in a two-byte
     slot, which a plain 'char' does not give; a two-byte array does.
     Only key[0] is ever used.  The original declaration is not known.)
     */
#ifndef GCWINNT

#endif
     /* first key of a line: get a buffer from the pool and empty it */
     if (ustate[unum].inpbuf == NULL) {
          ustate[unum].inpbuf=get_pool_buffer();
          if (ustate[unum].inpbuf == NULL) {
               /* no buffer: give up character mode for this channel     */
               ustate[usrnum].flags&=~USF_CHARMODE;
               return;
          }
          ustate[unum].inplen=0;
          *ustate[unum].inpbuf='\0';
     }
     /* work on local copies of the buffer pointer and the length */
     buf=ustate[unum].inpbuf;
     len=ustate[unum].inplen;
     if (buf == NULL) {
          ustate[usrnum].flags&=~USF_CHARMODE;
          return;
     }
     /* take the waiting keys one by one */
#ifdef GCWINNT
     for (; btuibw(unum) > 0 ; ) {
#else
     while (btuibw(unum) > 0) {
#endif
          btuica(unum,&key[0],1);
          /* inside an ANSI escape sequence? */
          switch (ustate[unum].escstate) {
          case ESS_CSI:
               /*
               ESC [ seen: this is the final letter.  The cursor keys
               (A up, B down, C right, D left) are recognised but do
               nothing; any letter ends the sequence.
               */
               switch (key[0]) {
               case 'A':
                    break;
               case 'B':
                    break;
               case 'C':
                    break;
               case 'D':
                    break;
               default:
                    break;
               }
               ustate[unum].escstate=ESS_NONE;
               continue;
          case ESS_ESC:
               /* ESC seen: '[' continues the sequence */
               if (key[0] == '[') {
                    ustate[unum].escstate=ESS_CSI;
                    continue;
               }
#ifdef GCWINNT
          /* anything else after ESC is treated as an ordinary key */
#else
               /* anything else after ESC is treated as an ordinary key */
#endif
          default:
               /* (the ordinary-key handling is the default arm of the
                  escape-state switch: that is what the compiled jumps
                  show) */
               switch (key[0]) {
               case 27:            /* ESC: an escape sequence starts       */
                    ustate[unum].escstate=ESS_ESC;
                    continue;
               case 1:
               case 2:
               case 3:
               case 4:
               case 5:
               case 6:
               case 7:
               case 11:
               case 12:
               case 14:
               case 15:
               case 16:
               case 17:
               case 18:
               case 19:
               case 20:
               case 22:
               case 23:
               case 24:
               case 25:
               case 26:
                    /* other control keys: ring the bell and go on to the
                       next key                                       */
                    btuxct(unum,1,"\a");
                    break;
               case 8:             /* Backspace                            */
               case 9:             /* Tab (treated like Backspace)         */
                    if (len > 0) {
                         /*
                         Echo the key (it moves the cursor back) and
                         shorten the line.  (sic) The terminator is
                         written at the old end before the length
                         drops, so the dropped character stays in the
                         buffer; it does no harm, because the next key
                         overwrites it and Enter puts a terminator at
                         the current length.
                         */
                         btuxct(unum,1,&key[0]);
                         buf[len]='\0';
                         len--;
                         continue;
                    }
                    break;
               case 21:            /* Ctrl-U: erase the whole line         */
                    while (len != 0) {
                         btuxct(unum,1,"\b");
                         len--;
                    }
                    len=0;
                    *buf='\0';
                    continue;
               case 10:            /* LF                                   */
               case 13:            /* CR: the line is finished             */
                    btuxct(unum,2,"\n\r");
                    clrprf();
                    buf[len]='\0';
                    /* copy the line into the kernel's input buffer */
                    src=buf;
                    dst=input;
                    while (*src != '\0') {
                         *dst=*src;
                         dst++;
                         src++;
                    }
                    *dst='\0';
                    /* start the next line empty */
                    ustate[unum].inplen=0;
                    *buf='\0';
                    /* split it into words and run it as typed input */
                    parsin();
                    ljngame_sttrou();
                    return;
               default:
                    /* a printable key: echo it and add it to the line */
                    if (key[0] > 0x7F) {
                         /* not ASCII: ring the bell                     */
                         btuxct(unum,1,"\a");
                         continue;
                    }
                    else if (len < 253) {
                         btuxct(unum,1,&key[0]);
                         buf[len]=key[0];
                         len++;
                         buf[len]='\0';
                         continue;
                    }
                    else {
                         /* the line is full: ring the bell              */
                         btuxct(unum,1,"\a");
                    }
                    break;
               }
               break;
          }
     }
     /* no more keys for now: keep the length for the next call */
     ustate[unum].inplen=len;
}

#ifdef GCWINNT
/*
The kernel's status routine for MajorMUD channels (mudmodule.stsrou).
The kernel calls it whenever a channel in the module reports a status
event:

  * INBLK: a block of characters has arrived while the channel is in
    character mode: collect it with handle_CHAR_input();
  * OUTMT: the output buffer has emptied: turn off the output-empty
    event again (btuoes());
  * CRSTG: a whole line has been typed: if an injoth() message was
    being shown, switch the output-empty event off and finish that
    first; then read the line (getin()) and, unless the user is chatting
    with the sysop or typed a global command, pass it to the module's
    input handler (hdlinp());
  * anything else goes to the kernel's default handler (dfsthn()).
*/
#else
/*
From here to the end of the file the original's code is that of a build
without global register allocation (-Oe) as well as without dead-code
elimination (-Ob): ljngame_stsrou() (3:7BBA) pushes neither SI nor DI,
which only that option set produces.  The compiler switched both off by
itself after ljngame_sttrou() (see "Compiler options" at the top of the
file); the line below states it explicitly and changes nothing in this
whole file.  It stands above the first function whose code depends on it
(handle_char_input() above compiles the same either way), and -O-b is
repeated so that the line states the whole option set.
*/
#pragma option -O-e -O-b

/*
The kernel's status routine for MajorMUD channels (mudmodule.stsrou).
The kernel calls it whenever a channel in the module reports a status
event:

  * INBLK: a block of characters has arrived while the channel is in
    character mode: collect it with handle_char_input();
  * OUTMT: the output buffer has emptied: turn off the output-empty
    event again (btuoes());
  * CRSTG: a whole line has been typed: if an injoth() message was
    being shown, switch the output-empty event off and finish that
    first; then read the line (getin()) and, unless the user is chatting
    with the sysop or typed a global command, pass it to the module's
    input handler (hdlinp());
  * anything else goes to the kernel's default handler (dfsthn()).
*/
#endif
void EXPORT
ljngame_stsrou(void)               /* status input routine                 */
{
     switch (status) {
     case INBLK:
#ifdef GCWINNT
          handle_CHAR_input(usrnum);
#else
          handle_char_input(usrnum);
#endif
          break;
     case OUTMT:
          btuoes(usrnum,0);
          break;
     case CRSTG:
          if (usrptr->flags&INJOIP) {
               btuoes(usrnum,0);
               usrptr->flags&=~INJOIP;
          }
#ifdef GCWINNT
          inplen=btuinp(usrnum,input);
          paccit();
          parsin();
#else
          getin();
#endif
          if (!(usrptr->flags&OPCHAT) && !invalid_global()) {
               hdlinp();
          }
          break;
     default:
          dfsthn();
     }
}

/*
The kernel's injoth() routine (mudmodule.injrou): another channel wants
to show a message to channel othusn, whose text is in the kernel's prfbuf.
A player who is not yet in the realm (substate below SUBST_PLAYING) gets
it at once.  A player in the realm gets it only when paging is allowed
and the page count of the current period is still within the limit.
Delivering means tell_user() (the message is shown and the prompt
redrawn), turning on the output-empty event unless the channel is in
character mode, and marking the injoth() as in progress (INJOIP), which
ljngame_stsrou() finishes.  Returns 1 if the message was delivered, 0 if
it was refused.
*/
#ifdef GCWINNT
GBOOL EXPORT
#else
int EXPORT
#endif
ljngame_injrou(void)               /* deliver a message from another user  */
{
     struct player *plr;           /* the receiving player, if any         */

     /* the receiver's game record (only for a valid channel number) */
     plr=NULL;
     if (othusn >= 0 && othusn < nterms) {
          plr=get_player(othusn);
     }
     /* not in the realm yet: always deliver */
#ifdef GCWINNT
     if (usroff(othusn)->substt < SUBST_PLAYING) {
#else
     if (user[othusn].substt < SUBST_PLAYING) {
#endif
          tell_user(othusn);
          if (!(ustate[othusn].flags&USF_CHARMODE)) {
               btuoes(othusn,1);
          }
#ifdef GCWINNT
          usroff(othusn)->flags|=INJOIP;
#else
          user[othusn].flags|=INJOIP;
#endif
          return(1);
     }
     /* in the realm: only when paging is on and the limit not reached */
     if (plr != NULL && plr->paging != 0) {
          plr->pagecnt++;
          if (plr->pagecnt <= plr->pagemax) {
               tell_user(othusn);
               if (!(ustate[othusn].flags&USF_CHARMODE)) {
                    btuoes(othusn,1);
               }
#ifdef GCWINNT
               usroff(othusn)->flags|=INJOIP;
#else
               user[othusn].flags|=INJOIP;
#endif
               return(1);
          }
     }
     return(0);
}

/*
The kernel's logoff routine (mudmodule.lofrou), called when a player
leaves MajorMUD normally (back to the BBS menu, or logging off).  It
forgets the player's forget list, takes the player out of the realm
(groups, combat, following: cleanup_when_user_leaves()), saves the
character and frees the channel's game record, and marks the channel as
outside the game.  The sysop console status line shows the logoff while
this runs.  Always returns 0.
*/
#ifdef GCWINNT
GBOOL EXPORT
#else
int EXPORT
#endif
ljngame_lofrou(void)               /* user logoff routine                  */
{
     update_sysop_status(UST_LOGOFF);
     clear_forget_list(usrnum);
     cleanup_when_user_leaves(usrnum);
     save_player(usrnum);
     clear_player(usrnum);
     uflags[usrnum].ingame=UIG_OUTSIDE;
     update_sysop_status(UST_IDLE);
     return(0);
}

/*
The kernel's hang-up routine (mudmodule.huprou), called when a channel
in MajorMUD loses carrier.  The character is saved first.  If the player
was in the realm (substate SUBST_PLAYING or above, the channel still in
this module and not already being logged off), the hang-up is dealt with:

  * In a safe room (a protected room, unless the player is in
    auto-combat or under attack; or a Colliseum room while the arena is
    in safe mode, arenasafe) nothing is taken: the player is only moved
    to the room's hang-up room, if it has one.
  * Elsewhere the PUNHUP option decides whether the hang-up is punished
    (always; only in auto-combat or under attack; only in player-versus-
    player combat).  A punished player loses between MINHUPHP and
    MAXHUPHP per cent of the maximum hit points (a player already at 0
    or below gets DEATHHP added instead), and drops up to MAXHUPIT items
    from the inventory and then the key ring into the room.  Loyal items
    (ability 100) are kept; items marked to be destroyed on death are
    removed without being dropped.  In either case the player is moved
    to the room's hang-up room, if it has one, and ST_HUNGUP is set so
    that the next logon tells the player about it.

Everyone in the game is then told "<name> just disconnected!!!" and
check_kill_user() handles a player whose hit points are now gone.
Finally a fully created character is taken out of the realm and saved,
and the channel's game record is freed.
*/
void EXPORT
ljngame_huprou(void)               /* hang-up (lost carrier) routine       */
{
     struct player *plr;           /* the player who hung up               */
     struct item *itm;             /* the item being dropped               */
     struct room *rm;              /* the room the player was in           */
     int uses;                     /* uses left on the item being dropped  */
     int loyal;                    /* 1 = the item is a Loyal Item         */
     char dropped;                 /* 1 = the item left the inventory      */
     int dmg;                      /* hit points taken                     */
     int lo;                       /* smallest loss in hit points          */
     int hi;                       /* largest loss in hit points           */
     int cnt;                      /* items dropped so far                 */
     int i,j;

     /* save the character as it was when the line dropped */
     plr=get_player(usrnum);
     clear_forget_list(usrnum);
     save_player(usrnum);
     /*
     Deal with the hang-up only for a player in the realm: the channel is
     still in this module and not already on its way out (BYEBYE), and
     the channel holds a real character.
     */
#ifdef GCWINNT
     if (usrptr != NULL && usrptr->state == mudstt
      && !(usrptr->flags&BYEBYE) && !(usroff(usrnum)->flags&BYEBYE)
      && plr != NULL && plr->userid[0] != '\0'
      && usroff(usrnum)->substt >= SUBST_PLAYING) {
#else
     if (usrptr != NULL && usrptr->state == mudstt
      && !(usrptr->flags&BYEBYE) && !(user[usrnum].flags&BYEBYE)
      && plr != NULL && plr->userid[0] != '\0'
      && user[usrnum].substt >= SUBST_PLAYING) {
#endif
          rm=get_room_data(plr->room,plr->map);
          clear_search_flags(plr,rm);
          if (rm != NULL
           && (((rm->flags&RF_PROTECTED) && !is_inside_autocombat(usrnum)
             && !is_being_attacked(usrnum))
            || (rm->type == ROOM_COLLISEUM && arenasafe))) {
               /* a safe room: no punishment, only the hang-up room      */
               if (rm->huproom != 0) {
                    plr->room=rm->huproom;
               }
          }
          else {
               /* PUNHUP decides whether this hang-up is punished */
               if (punhup == PUN_HIGH
                || (punhup == PUN_MEDIUM && (is_inside_autocombat(usrnum)
                                         || is_being_attacked(usrnum)))
                || (punhup == PUN_LOW && is_in_pvp_combat(usrnum))) {
                    if (plr->hp > 0) {
                         /*
                         Take a random MINHUPHP..MAXHUPHP per cent of the
                         maximum hit points (the smaller bound wins if
                         the options are the wrong way round).
                         */
                         lo=(plr->maxhp*minhuphp)/100;
                         hi=(plr->maxhp*maxhuphp)/100;
                         if (lo > hi) {
                              lo=hi;
                         }
                         dmg=genrdn(0,hi-lo+1);
                         dmg+=lo;
                         if (dmg < 0) {
                              dmg=0;
                         }
                         plr->hp-=dmg;
                    }
                    else if (plr->hp <= 0) {
                         /* already down: DEATHHP is added */
                         plr->hp+=deathhp;
                    }
                    /*
                    Drop up to MAXHUPIT inventory items into the room.
                    (sic) Only every second slot is looked at (i
                    steps by 2).
                    */
                    cnt=0;
                    for (i=0 ; cnt < maxhupit && i < NINVITEMS ; i+=2) {
                         if (plr->items[i] != 0) {
                              dropped=0;
                              itm=get_item_data(plr->items[i]);
                              if (itm != NULL) {
                                   uses=plr->itemuses[i];
                                   loyal=0;
                                   dropped=0;
                                   /*
                                   Loyal Items stay with the player.
                                   (sic) The loop also reads one slot
                                   past the item's 20 abilities.
                                   */
                                   for (j=0 ; j <= NITEMABILS ; j++) {
                                        if (itm->abilities[j]
                                            == ABL_LOYALITEM) {
                                             loyal=1;
                                        }
                                   }
                                   if (loyal == 0) {
                                        remove_item_from_inventory(usrnum,
                                             plr->items[i],&uses,NULL);
                                        if (itm->destroy == 0) {
                                             if (add_item_to_room(
                                                  plr->room,plr->map,
                                                  itm->number,0,uses)
                                                  != -1) {
                                                  dropped=1;
                                             }
                                        }
                                        else {
                                             dropped=1;
                                        }
                                   }
                              }
                              if (dropped) {
                                   cnt++;
                              }
                         }
                    }
                    /* then up to the same total from the key ring */
                    uses=0;
                    for (i=0 ; cnt < maxhupit && i < NKEYS ; i+=2) {
                         if (plr->keys[i] != 0) {
                              itm=get_item_data(plr->keys[i]);
                              if (itm != NULL) {
                                   loyal=0;
                                   for (j=0 ; j <= NITEMABILS ; j++) {
                                        if (itm->abilities[j]
                                            == ABL_LOYALITEM) {
                                             loyal=1;
                                        }
                                   }
                                   if (loyal == 0) {
                                        remove_item_from_inventory(usrnum,
                                             plr->keys[i],&uses,NULL);
                                        if (itm->destroy == 0) {
                                             if (add_item_to_room(
                                                  plr->room,plr->map,
                                                  itm->number,0,uses)
                                                  != -1) {
                                             }
                                        }
                                   }
                                   cnt++;
                              }
                         }
                    }
               }
               /* move to the hang-up room and remember the hang-up */
               if (rm != NULL && rm->huproom != 0) {
                    plr->room=rm->huproom;
               }
               plr->status|=ST_HUNGUP;
          }
          /* tell everyone in the game */
          prf(ANSI_CLRLINE ANSI_WHITE);
          prf("%s just disconnected!!!\r",plr->firstname);
          tell_game(usrnum,PF_NOENTRYMSG,TELL_PROMPT,TELL_NOCOLOR);
          check_kill_user(plr,usrnum);
     }
     /*
     A fully created character (strength no longer the starting 5 and
     the name validated) is taken out of the realm and saved again.
     */
     if (plr != NULL && plr->userid[0] != '\0' && plr->str != 5
      && (plr->settings&PS_VALIDATED)) {
          cleanup_when_user_leaves(usrnum);
          save_player(usrnum);
          clear_player(usrnum);
          rebuild_user_list();
     }
     /* free the channel's game record and mark it outside the game */
     clear_player(usrnum);
     uflags[usrnum].ingame=UIG_OUTSIDE;
}

#ifdef GCWINNT
/*
The midnight cleanup, the kernel's "mcurou" hook of the module block
(mudmodule).  The BBS calls it once a night, and it does the game's daily
housekeeping in four passes.  Progress goes to the sysop console
(shocst()) and to the activity log (MMLog()); "UST_MIDNIGHT" is shown on
the console status line meanwhile.

  1. Gang house taxes.  Every character with a gang is read from
     WCCUSERS.  A "Gang House Deed" in his inventory (ability ABL_GANGDEED,
     whose value is the gang house number 1-10) makes him the holder of
     that house; the deed's "Gang House Tax" value (ABL_GANGTAX, times 100)
     is the daily tax.  The tax is taken from the holder's account at bank
     number 8 (WCCBANKS).  If it cannot be paid, or the holder has no
     account there, the house is marked evicted.  The result for each
     house is kept in the table gh[] (struct ghouse).
  2. Rooms.  Every room of every map is visited (the walk of a map ends
     after 50 missing room numbers, the walk of all maps after 100 maps
     that had no room at all).  A gang house room whose house is closed
     (evicted, unpaid or without a holder) is emptied: coins, items and
     the gang shop's stock.  The deed shop puts the deed of a closed house
     back on sale.  Loose coins on the floor of an ordinary room are moved
     to its hidden coins.  Items on the floor are deleted or hidden
     according to the room flag RF_CLEANUP and the item abilities
     "Delete at cleanup" and "Remain Visible at cleanup", and a crowded
     room (more than 8 items) is thinned out.  Gang house deeds lying on
     the floor are removed.
  3. Characters.  Every character in WCCUSERS is read again.  Characters
     who played since the last cleanup have their session time added to
     their lifetime total and are forgiven some evil points, then items
     with the abilities "Recharge at cleanup" and "Delete from inventory
     at cleanup" are handled and items of closed gang houses are taken
     away.  A character standing in a closed gang house is moved to the
     reincarnation room.
  4. Gangs.  A gang with no members left, or marked for deletion, is
     removed from WCCGANGS.

Every Btrieve walk is limited to 10000 records (1000 for the bankbook
search) so that a damaged file cannot make the cleanup run forever.
*/
#else
/*
The midnight cleanup, the kernel's "mcurou" hook of the module block
(mudmodule).  The BBS calls it once a night, and it does the game's daily
housekeeping in four passes.  Progress goes to the sysop console
(shocst()) and to the activity log (mmlog()); "UST_MIDNIGHT" is shown on
the console status line meanwhile.

  1. Gang house taxes.  Every character with a gang is read from
     WCCUSERS.  A "Gang House Deed" in his inventory (ability ABL_GANGDEED,
     whose value is the gang house number 1-10) makes him the holder of
     that house; the deed's "Gang House Tax" value (ABL_GANGTAX, times 100)
     is the daily tax.  The tax is taken from the holder's account at bank
     number 8 (WCCBANKS).  If it cannot be paid, or the holder has no
     account there, the house is marked evicted.  The result for each
     house is kept in the table gh[] (struct ghouse).
  2. Rooms.  Every room of every map is visited (the walk of a map ends
     after 50 missing room numbers, the walk of all maps after 100 maps
     that had no room at all).  A gang house room whose house is closed
     (evicted, unpaid or without a holder) is emptied: coins, items and
     the gang shop's stock.  The deed shop puts the deed of a closed house
     back on sale.  Loose coins on the floor of an ordinary room are moved
     to its hidden coins.  Items on the floor are deleted or hidden
     according to the room flag RF_CLEANUP and the item abilities
     "Delete at cleanup" and "Remain Visible at cleanup", and a crowded
     room (more than 8 items) is thinned out.  Gang house deeds lying on
     the floor are removed.
  3. Characters.  Every character in WCCUSERS is read again.  Characters
     who played since the last cleanup have their session time added to
     their lifetime total and are forgiven some evil points, then items
     with the abilities "Recharge at cleanup" and "Delete from inventory
     at cleanup" are handled and items of closed gang houses are taken
     away.  A character standing in a closed gang house is moved to the
     reincarnation room.
  4. Gangs.  A gang with no members left, or marked for deletion, is
     removed from WCCGANGS.

Every Btrieve walk is limited to 10000 records (1000 for the bankbook
search) so that a damaged file cannot make the cleanup run forever.
*/
#endif
void EXPORT
ljngame_mcurou(void)               /* midnight cleanup of the realm        */
{
     unsigned long roomnum;        /* room being visited                   */
     unsigned long nswept=0L;      /* items moved to the hidden slots      */
     unsigned long totmins=0L;     /* minutes played, all characters       */
     unsigned long mins;           /* one character's minutes              */
     int k;                        /* inner loop counter, ability value    */
     int eps;                      /* evil points forgiven to one          */
                                   /*   character                          */
     struct room *rm;              /* room being cleaned                   */
     struct item *itm;             /* item being looked at                 */
     int rc;                       /* Btrieve status, 0 = end of file      */
     int nactive=0;                /* characters who played today          */
     int epstot=0;                 /* evil points forgiven, all            */
     int nusers=0;                 /* characters examined                  */
     int cnt;                      /* guard against endless Btrieve walks  */
     unsigned long mapnum;         /* map being visited                    */
     int nemptymaps=0;             /* maps that had no room at all         */
     int nemptyrooms;              /* missing room numbers in this map     */
     char seen;                    /* a room exists in this map            */
     char counted;                 /* this map is counted in nemptymaps    */
     char hidden;                  /* returned by remove_item_from_room    */
     int charges;                  /* returned by remove_item_from_...     */
     int nitems;                   /* items on the floor of this room      */
     char found;                   /* merged into a hidden stack           */
     struct bankbook *bkb=(struct bankbook *)recbuf; /* record buffer      */
     struct shop *shp;             /* shop of a shop room                  */
#ifdef GCWINNT
     USHORT idx;                   /* gang house number from a deed        */
#else
     unsigned idx;                 /* gang house number from a deed        */
#endif
     long tax;                     /* daily tax value from a deed          */
     int paid;                     /* tax was paid                         */
     int done;                     /* the holder's bankbook was found      */
     int house;                    /* gang house number in the deed shop   */
     int i;                        /* loop counter (item slot, house)      */
     struct player rec;            /* character read from WCCUSERS         */
     struct bankkey bkey;          /* key of the holder's bankbook         */
     struct ghouse gh[GH_WHITE+1]; /* tax result per gang house, 1-10      */

     /* start with no house held and nothing to collect */
     for (i=1 ; i <= GH_WHITE ; i++) {
          gh[i].flags=0;
          gh[i].occupied=0;
          gh[i].tax=0L;
     }
     shocst("MajorMUD - Notice","Starting Cleanup");
     update_sysop_status(UST_MIDNIGHT);
     open_mmlog();
#ifdef GCWINNT
     MMLog("Entering cleanup\n");
#else
     mmlog("Entering cleanup\n");
#endif

     /*
     Pass 1a: find the holder of each gang house.  Only characters who
     belong to a gang can hold a deed.
     */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     rc=dfaAcqLO(&rec,0);
#else
     setbtv(userbb);
     rc=alobtv(&rec,0);
#endif
     cnt=0;
     /* (sic) cnt is never incremented here, so only the end of the file
        stops this walk; the limit of 10000 is not effective */
     while (rc != 0 && cnt < 10000) {
          if (rec.gang[0] != '\0') {
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (rec.items[i] != 0L
                     && item_has_ability(ABL_GANGDEED,rec.items[i],NULL)) {
                         itm=get_item_data(rec.items[i]);
                         if (itm != NULL) {
                              /* the deed's value is the house number */
                              idx=get_item_ability_value(ABL_GANGDEED,0L,
                                   itm);
                              if (idx <= GH_WHITE) {
                                   strcpy(gh[idx].leader,rec.userid);
                                   strcpy(gh[idx].gang,rec.gang);
                                   /* the tax value is in silver; kept in
                                      copper (inferred) */
                                   tax=get_item_ability_value(ABL_GANGTAX,
                                        0L,itm);
                                   gh[idx].tax=tax*100L;
                                   gh[idx].flags=0;
                                   gh[idx].occupied=1;
#ifdef GCWINNT
                                   MMLog("GANGHOUSE : NMBR %d - LEADER %s"
                                        " - GANG %s - HOUSE TAX %s. \r\n",
                                        idx,gh[idx].leader,gh[idx].gang,
                                        spr("%lu",gh[idx].tax));
#else
                                   mmlog("GANGHOUSE : NMBR %d - LEADER %s"
                                        " - GANG %s - HOUSE TAX %s. \r\n",
                                        idx,gh[idx].leader,gh[idx].gang,
                                        spr("%lu",gh[idx].tax));
#endif
                              }
                              else {
                                   /* the original has an empty else here
                                      (the compiler's output shows it) */
                              }
                         }
                    }
               }
          }
#ifdef GCWINNT
          rc=dfaAcqGT(&rec,&rec,0);
#else
          rc=agtbtv(&rec,&rec,0);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif

     /*
     Pass 1b: collect the tax of every held house from the holder's
     bankbook at bank number 8.
     */
     for (i=1 ; i <= GH_WHITE ; i++) {
          if (gh[i].tax != 0L) {
#ifdef GCWINNT
               dfaSetBlk(bankbb);
#else
               setbtv(bankbb);
#endif
               setmem(&bkey,sizeof(struct bankkey),0);
               bkey.bank=8L;
               strcpy(bkey.userid,gh[i].leader);
               paid=0;
               done=0;
#ifdef GCWINNT
               rc=dfaAcqGE(bkb,&bkey,0);
#else
               rc=agebtv(bkb,&bkey,0);
#endif
               cnt=0;
               /* (sic) when the record found belongs to somebody else
                  the same search is repeated unchanged until cnt reaches
                  1000, then the house counts as unpaid */
               while (rc != 0 && done == 0 && cnt < 1000) {
                    cnt++;
                    if (sameas(bkb->userid,gh[i].leader)) {
#ifdef GCWINNT
                         if (bkb->balance < gh[i].tax) {
#else
                         if (gh[i].tax > bkb->balance) {
#endif
                              /* not enough money: the house is evicted */
                              paid=0;
                              done=1;
#ifdef GCWINNT
                              MMLog("GANGHOUSE : Gang leader %s couldn't "
                                   "pay his gang house tax. BALANCE %s. "
                                   "\r\n",bkb->userid,
                                   spr("%lu",bkb->balance));
#else
                              mmlog("GANGHOUSE : Gang leader %s couldn't "
                                   "pay his gang house tax. BALANCE %s. "
                                   "\r\n",bkb->userid,
                                   spr("%lu",bkb->balance));
#endif
                         }
                         else {
                              /* take the tax out of the account */
                              paid=1;
                              done=1;
#ifdef GCWINNT
                              MMLog("GANGHOUSE : Leader %s paid house tax."
                                   " OLD SILVERMERE BALANCE %s NEW "
                                   "BALANCE %s. \r\n",bkb->userid,
                                   spr("%lu",bkb->balance),
                                   spr("%lu",bkb->balance-gh[i].tax));
#else
                              mmlog("GANGHOUSE : Leader %s paid house tax."
                                   " OLD SILVERMERE BALANCE %s NEW "
                                   "BALANCE %s. \r\n",bkb->userid,
                                   spr("%lu",bkb->balance),
                                   spr("%lu",bkb->balance-gh[i].tax));
#endif
                              bkb->balance-=gh[i].tax;
                              /* position on the record just read, then
                                 write it back */
#ifdef GCWINNT
                              dfaAbsRec(NULL,0);
                              if (!dfaUpdateDup(bkb)) {
#else
                              gcrbtv(NULL,0);
                              if (!dupdbtv(bkb)) {
#endif
                                   internal_error("Failed update of "
                                        "bankbook during Ganghouse "
                                        "Taxation",-1);
                              }
                         }
                    }
#ifdef GCWINNT
                    rc=dfaAcqGE(bkb,&bkey,0);
#else
                    rc=agebtv(bkb,&bkey,0);
#endif
               }
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               /* record the outcome: bit 0 evicted, bit 1 tax paid */
               if (paid == 0) {
                    gh[i].flags|=1;
                    gh[i].flags&=~2;
                    gh[i].occupied=0;
               }
               else if (paid != 0) {
                    gh[i].flags&=~1;
                    gh[i].flags|=2;
                    gh[i].occupied=1;
               }
          }
     }

     /*
     Pass 2: visit the rooms.  Maps are numbered from 1; the walk stops
     when 100 maps have turned out to have no room.  In a map the rooms are
     numbered from 1 and the walk of the map stops after 50 missing room
     numbers.
     */
     for (mapnum=1L ; nemptymaps < 100 && mapnum <= 0x7FFFFFFFL ;
          mapnum++) {
          nemptyrooms=0;
          seen=0;
          counted=0;
          for (roomnum=1L ; nemptyrooms < 50 && roomnum <= 0x7FFFFFFFL ;
               roomnum++) {
               rm=get_room_data(roomnum,mapnum);
               if (rm != NULL) {
                    seen=1;
                    if (rm->flags&RF_GANGHOUSE) {
                         /* (sic) a house number above 10 is skipped
                            without looking at the rest of the room */
                         if (rm->ganghouse > GH_WHITE) {
                              continue;
                         }
                         if (HOUSE_CLOSED(gh[rm->ganghouse])) {
                              /* the house is closed: empty the room */
                              if (rm->ganghouse != 0) {
                                   gh[rm->ganghouse].nitems=0;
                                   gh[rm->ganghouse].nhidden=0;
                                   /* coins on the floor and hidden coins
                                      (the runic coins are not touched) */
                                   if (rm->platinum != 0L) {
                                        rm->changed=1;
                                        rm->platinum=0L;
                                        rm->hidplatinum=0L;
                                   }
                                   if (rm->gold != 0L) {
                                        rm->changed=1;
                                        rm->gold=0L;
                                        rm->hidgold=0L;
                                   }
                                   if (rm->silver != 0L) {
                                        rm->changed=1;
                                        rm->silver=0L;
                                        rm->hidsilver=0L;
                                   }
                                   if (rm->copper != 0L) {
                                        rm->changed=1;
                                        rm->copper=0L;
                                        rm->hidcopper=0L;
                                   }
                                   /* items on the floor */
                                   for (i=0 ; i < NROOMITEMS ; i++) {
                                        if (rm->items[i] != 0L) {
                                             gh[rm->ganghouse].nitems++;
                                             EMPTY_ROOM_ITEM(rm,i);
                                        }
                                   }
                                   /* hidden items */
                                   for (i=0 ; i < NHIDITEMS ; i++) {
                                        if (rm->hiditems[i] != 0L) {
                                             gh[rm->ganghouse].nhidden++;
                                             EMPTY_ROOM_HIDDEN(rm,i);
                                        }
                                   }
                                   /* the house's gang shop loses its
                                      stock (the first 10 slots) and its
                                      owner */
                                   if (rm != NULL && rm->type == ROOM_SHOP) {
                                        shp=get_shop_data(rm->shopnum);
                                        if (shp->type == SHOP_GANG) {
                                             for (i=0 ; i < 10 ; i++) {
                                                  shp->items[i]=0L;
                                                  shp->qty[i]=0;
                                                  shp->regentime[i]=0;
                                                  shp->regennum[i]=0;
                                             }
                                             ((char *)shp->maxqty)[0]='\0';
                                             shp->dirty=1;
                                        }
                                   }
                              }
                         }
                         else {
                              /*
                              The house stays open: take away the "Gang
                              House Item"s that belong to a house that is
                              closed (the item's value is its house
                              number).
                              */
                              int n;

                              for (i=0 ; i < NROOMITEMS ; i++) {
                                   if (rm->items[i] != 0L
                                    && item_has_ability(ABL_GANGITEM,
                                         rm->items[i],NULL)) {
                                        n=get_item_ability_value(
                                             ABL_GANGITEM,rm->items[i],
                                             NULL);
                                        if (n <= GH_WHITE) {
                                             if (HOUSE_CLOSED(gh[n])) {
                                                  gh[n].nitems++;
                                                  EMPTY_ROOM_ITEM(rm,i);
                                             }
                                             else {
                                                  /* (empty in the
                                                     original) */
                                             }
                                        }
                                   }
                              }
                              /* the same for the hidden items; (sic)
                                 they are counted in nitems as well */
                              for (i=0 ; i < NHIDITEMS ; i++) {
                                   if (rm->hiditems[i] != 0L
                                    && item_has_ability(ABL_GANGITEM,
                                         rm->hiditems[i],NULL)) {
                                        n=get_item_ability_value(
                                             ABL_GANGITEM,rm->hiditems[i],
                                             NULL);
                                        if (n <= GH_WHITE) {
                                             if (HOUSE_CLOSED(gh[n])) {
                                                  gh[n].nitems++;
                                                  EMPTY_ROOM_HIDDEN(rm,i);
                                             }
                                             else {
                                                  /* (empty in the
                                                     original) */
                                             }
                                        }
                                   }
                              }
                         }
                    }
                    else {
                         /*
                         An ordinary room.  In the deed shop, a deed for
                         a closed house is put back on sale (one copy in
                         stock) and the house is marked evicted.
                         */
                         if (rm->type == ROOM_SHOP) {
                              shp=get_shop_data(rm->shopnum);
                              if (shp != NULL && shp->type == SHOP_DEED) {
                                   for (i=0 ; i < NSHOPITEMS ; i++) {
                                        if (shp->items[i] != 0L
                                         && item_has_ability(ABL_GANGDEED,
                                              shp->items[i],NULL)) {
                                             house=get_item_ability_value(
                                                  ABL_GANGDEED,
                                                  shp->items[i],NULL);
                                             if (house > GH_WHITE) {
                                                  continue;
                                             }
                                             if (HOUSE_CLOSED(gh[house])) {
                                                  if (shp->qty[i] != 1) {
#ifdef GCWINNT
                                                       MMLog("GANGHOUSE : "
                                                            "Adding gang "
                                                            "house deed "
                                                            "for gang "
                                                            "house %d "
                                                            "back into "
                                                            "deed shop."
                                                            "\r\n",house);
#else
                                                       mmlog("GANGHOUSE : "
                                                            "Adding gang "
                                                            "house deed "
                                                            "for gang "
                                                            "house %d "
                                                            "back into "
                                                            "deed shop."
                                                            "\r\n",house);
#endif
                                                       shp->qty[i]=1;
                                                       shp->regentime[i]=0;
                                                       shp->regenpct[i]=0;
                                                       shp->dirty=1;
                                                       gh[house].flags|=1;
                                                  }
                                             }
                                        }
                                   }
                              }
                         }
                    }

                    /*
                    Loose coins on the floor of an ordinary room are moved
                    to the room's hidden coins.
                    */
                    if (rm->runic != 0L && rm->ganghouse == 0) {
                         rm->changed=1;
                         rm->hidrunic+=rm->runic;
                         rm->runic=0L;
                    }
                    if (rm->platinum != 0L && rm->ganghouse == 0) {
                         rm->changed=1;
                         rm->hidplatinum+=rm->platinum;
                         rm->platinum=0L;
                    }
                    if (rm->gold != 0L && rm->ganghouse == 0) {
                         rm->changed=1;
                         rm->hidgold+=rm->gold;
                         rm->gold=0L;
                    }
                    if (rm->silver != 0L && rm->ganghouse == 0) {
                         rm->changed=1;
                         rm->hidsilver+=rm->silver;
                         rm->silver=0L;
                    }
                    if (rm->copper != 0L && rm->ganghouse == 0) {
                         rm->changed=1;
                         rm->hidcopper+=rm->copper;
                         rm->copper=0L;
                    }

                    /*
                    Items on the floor of an ordinary room.  Count them
                    (nitems), then deal with each one:
                     - an item that cannot be picked up is only removed if
                       it is a gang house deed;
                     - in a room flagged RF_CLEANUP everything is deleted;
                       a limited item is removed copy by copy so that the
                       owner list (WCCITOWN) stays right;
                     - elsewhere an unlimited item that is free, or has
                       the ability "Delete at cleanup", is deleted;
                     - anything else is hidden (moved to the hidden slots,
                       merged with an equal hidden stack when it has no
                       charges), unless the room places it there on
                       purpose or it has the ability "Remain Visible at
                       cleanup".
                    */
                    nitems=0;
                    if (rm->ganghouse == 0) {
                         for (i=0 ; i < NROOMITEMS ; i++) {
                              if (rm->items[i] == 0L) {
                                   continue;
                              }
                              itm=get_item_data(rm->items[i]);
                              if (itm == NULL) {
                                   continue;
                              }
                              nitems++;
                              if (itm->gettable != 0) {
                                   if (rm->flags&RF_CLEANUP) {
                                        if (itm->limit != 0) {
                                             int n;

                                             /* take away every copy, but
                                                at most 500 */
                                             n=0;
                                             strcpy(recbuf,itm->name);
                                             recbuf[30]='\0';
                                             while (rm->itemcounts[i] > 0
                                              && n < 500) {
                                                  n++;
                                                  remove_item_from_room(
                                                       rm->roomnum,
                                                       rm->mapnum,recbuf,
                                                       &hidden,&charges);
                                             }
                                        }
                                        else {
                                             /* (sic) jumps into the
                                                branch below that empties
                                                the slot */
#ifdef GCWINNT
                                             EMPTY_ROOM_ITEM(rm,i);
#else
                                             goto clear_slot;
#endif
                                        }
                                   }
                                   else if ((itm->cost == 0
                                         || item_has_ability(ABL_DELCLEANUP,
                                              0L,itm))
                                         && itm->limit == 0) {
#ifndef GCWINNT
clear_slot:
#endif
                                        EMPTY_ROOM_ITEM(rm,i);
                                   }
                                   else {
                                        char keep;

                                        /* items the room places there on
                                           purpose, and items that must
                                           remain visible, stay */
                                        keep=1;
                                        for (k=0 ; k < NPLACED ; k++) {
                                             if (rm->placed[k]
                                              == rm->items[i]) {
                                                  keep=0;
                                             }
                                        }
                                        if (item_has_ability(
                                             ABL_KEEPVISIBLE,0L,itm)) {
                                             keep=0;
                                        }
                                        if (keep != 0) {
                                             /* first look for a hidden
                                                stack of the same item
                                                (no charges) to join */
                                             found=0;
                                             for (k=0 ; k < NHIDITEMS ;
                                                  k++) {
                                                  if (rm->hiditems[k]
                                                   == rm->items[i]
                                                   && rm->itemuses[i]
                                                   == -1) {
                                                       rm->changed=1;
                                                       rm->hiduses[k]=
                                                            rm->itemuses[i];
                                                       rm->hidcounts[k]+=
                                                            rm->itemcounts[i];
                                                       rm->items[i]=0L;
                                                       rm->itemuses[i]=-1;
                                                       rm->itemcounts[i]=0;
                                                       nswept++;
                                                       k=NHIDITEMS;
                                                       found=1;
                                                  }
                                             }
                                             /* otherwise take the first
                                                free hidden slot */
                                             if (found == 0) {
                                                  for (k=0 ;
                                                       k < NHIDITEMS ;
                                                       k++) {
                                                       if (rm->hiditems[k]
                                                        == 0L) {
                                                            HIDE_ITEM(rm,i,k);
                                                            nswept++;
                                                            k=NHIDITEMS;
                                                       }
                                                  }
                                             }
                                        }
                                   }
                              }
                              else {
                                   /* an item that cannot be picked up:
                                      only gang house deeds are taken off
                                      the floor */
                                   if (item_has_ability(ABL_GANGDEED,0L,
                                        itm)) {
                                        strcpy(recbuf,itm->name);
                                        recbuf[30]='\0';
                                        idx=get_item_ability_value(
                                             ABL_GANGDEED,0L,itm);
                                        remove_item_from_room(rm->roomnum,
                                             rm->mapnum,recbuf,&hidden,
                                             &charges);
#ifdef GCWINNT
                                        MMLog("GANGHOUSE : Removing "
                                             "GANGHOUSE DEED %d from Room "
                                             "%s Map %s floor.\r\n",idx,
                                             spr("%lu",rm->roomnum),
                                             spr("%lu",rm->mapnum));
#else
                                        mmlog("GANGHOUSE : Removing "
                                             "GANGHOUSE DEED %d from Room "
                                             "%s Map %s floor.\r\n",idx,
                                             spr("%lu",rm->roomnum),
                                             spr("%lu",rm->mapnum));
#endif
                                   }
                              }
                         }
                    }

                    /*
                    A crowded room (more than 8 items): thin it out by
                    deleting the cheap unlimited items.  Items the room
                    places there on purpose stay, and so do items that cost
                    more than 14 gold or are priced in platinum or runic
                    coins.
                    */
                    if (nitems > 8 && rm->ganghouse == 0) {
                         for (i=0 ; i < NROOMITEMS ; i++) {
                              if (rm->items[i] == 0L) {
                                   continue;
                              }
                              itm=get_item_data(rm->items[i]);
                              if (itm != NULL && itm->gettable != 0) {
                                   char ok;     /* the item may go */

                                   ok=1;
                                   for (k=0 ; k < NPLACED ; k++) {
                                        if (rm->placed[k] == rm->items[i]) {
                                             ok=0;
                                        }
                                   }
                                   if (ok) {
                                        if (itm->currency > CUR_GOLD) {
                                             ok=0;
                                        }
                                        else if (itm->currency == CUR_GOLD
                                         && itm->cost > 14) {
                                             ok=0;
                                        }
                                   }
                                   if (ok) {
                                        if (itm->limit != 0) {
                                             /* (empty in the original) */
                                        }
                                        else {
                                             EMPTY_ROOM_ITEM(rm,i);
                                        }
                                   }
                              }
                         }
                    }

                    /*
                    The hidden items of a room flagged RF_CLEANUP are
                    deleted as well (limited ones copy by copy).  In a
                    gang house room nothing is deleted, and a line is
                    written to the log instead.
                    */
                    if ((rm->flags&RF_CLEANUP) && rm->ganghouse == 0) {
                         for (i=0 ; i < NHIDITEMS ; i++) {
                              if (rm->hiditems[i] == 0L) {
                                   continue;
                              }
                              itm=get_item_data(rm->hiditems[i]);
                              if (itm != NULL && itm->gettable != 0) {
                                   if (itm->limit != 0) {
                                        int n;

                                        n=0;
                                        strcpy(recbuf,itm->name);
                                        recbuf[30]='\0';
                                        while (rm->hidcounts[i] > 0
                                         && n < 500) {
                                             n++;
                                             remove_item_from_room(
                                                  rm->roomnum,rm->mapnum,
                                                  recbuf,&hidden,&charges);
                                        }
                                   }
                                   else {
                                        EMPTY_ROOM_HIDDEN(rm,i);
                                   }
                              }
                         }
                    }
                    else if (rm->ganghouse != 0) {
#ifdef GCWINNT
                         MMLog("GANGHOUSE : DELETE_AT_CLEANUP : Skipping "
                              "room cleanup. Room %s Map %s Gang house "
                              "Number %s.\r\n",spr("%lu",rm->roomnum),
                              spr("%lu",rm->mapnum),
                              spr("%u",rm->ganghouse));
#else
                         mmlog("GANGHOUSE : DELETE_AT_CLEANUP : Skipping "
                              "room cleanup. Room %s Map %s Gang house "
                              "Number %s.\r\n",spr("%lu",rm->roomnum),
                              spr("%lu",rm->mapnum),
                              spr("%u",rm->ganghouse));
#endif
                    }
                    else if (rm->flags&RF_CLEANUP) {
                         /* (sic) cannot be reached: the first test above
                            already took a RF_CLEANUP room that is not a
                            gang house */
#ifdef GCWINNT
                         MMLog("GANGHOUSE : ERROR : DELETE_AT_CLEANUP : "
                              "Skipping room cleanup. Room %s Map %s Gang "
                              "house Number %s.\r\n",
                              spr("%lu",rm->roomnum),
                              spr("%lu",rm->mapnum),
                              spr("%u",rm->ganghouse));
#else
                         mmlog("GANGHOUSE : ERROR : DELETE_AT_CLEANUP : "
                              "Skipping room cleanup. Room %s Map %s Gang "
                              "house Number %s.\r\n",
                              spr("%lu",rm->roomnum),
                              spr("%lu",rm->mapnum),
                              spr("%u",rm->ganghouse));
#endif
                    }

                    /*
                    Hidden items that can be picked up, are free or have
                    the ability "Delete at cleanup", and are unlimited
                    are deleted from every ordinary room.
                    */
                    if (rm->ganghouse == 0) {
                         for (i=0 ; i < NHIDITEMS ; i++) {
                              if (rm->hiditems[i] == 0L) {
                                   continue;
                              }
                              itm=get_item_data(rm->hiditems[i]);
                              if (itm != NULL && itm->gettable != 0) {
                                   if ((itm->cost == 0
                                    || item_has_ability(ABL_DELCLEANUP,0L,
                                         itm))
                                    && itm->limit == 0) {
                                        EMPTY_ROOM_HIDDEN(rm,i);
                                   }
                              }
                         }
                    }
               }
               else {
                    /*
                    No such room.  A map whose very first missing room
                    comes before any existing one counts as an empty map
                    (once).
                    */
                    nemptyrooms++;
                    if (seen == 0 && counted == 0) {
                         nemptymaps++;
                         counted=1;
                    }
               }
          }
     }
     shocst("MajorMUD Items swept up","Hid %d items.",nswept);

     /*
     Log what became of each gang house.  (sic) The middle test is
     written !flags&2, so it is never true and its line is never logged.
     */
     for (i=1 ; i <= GH_WHITE ; i++) {
          if (gh[i].flags&1) {
#ifdef GCWINNT
               MMLog("GANGHOUSE : HOUSE %s : Effective eviction flag "
                    "set.\r\n",spr("%d",i));
#else
               mmlog("GANGHOUSE : HOUSE %s : Effective eviction flag "
                    "set.\r\n",spr("%d",i));
#endif
          }
          if (!gh[i].flags&2) {
#ifdef GCWINNT
               MMLog("GANGHOUSE : HOUSE %s : House tax paid flag NOT "
                    "set.\r\n",spr("%d",i));
#else
               mmlog("GANGHOUSE : HOUSE %s : House tax paid flag NOT "
                    "set.\r\n",spr("%d",i));
#endif
          }
          if (gh[i].occupied == 0) {
#ifdef GCWINNT
               MMLog("GANGHOUSE : HOUSE %s : Not Occupied.\r\n",
                    spr("%d",i));
#else
               mmlog("GANGHOUSE : HOUSE %s : Not Occupied.\r\n",
                    spr("%d",i));
#endif
          }
     }

     /*
     Pass 3: read every character again.
     */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     rc=dfaAcqLO(&rec,0);
#else
     setbtv(userbb);
     rc=alobtv(&rec,0);
#endif
     cnt=0;
     while (rc != 0 && cnt < 10000) {
          cnt++;
          nusers++;
          /* only a character who played since the last cleanup */
          if (rec.sesstime > 0) {
               nactive++;
               /* the session time counts double: half of it is minutes
                  (inferred) */
               mins=rec.sesstime/2;
               totmins+=mins;
               rec.sesstime=0;
               rec.lifemins+=mins;

               /*
               Evil points forgiven today: a flat 2 when evil points were
               charged to the character (PS_EVILADDED), otherwise 3 plus
               the minutes divided by the forgiveness period (epcycle)
               times the amount (epamount), at most maxepday.
               */
               if (rec.settings&PS_EVILADDED) {
                    eps=2;
               }
               else {
                    eps=(int)(mins/epcycle)*epamount+3;
               }
#ifdef GCWINNT
               if (eps > maxepday) {
#else
               if (maxepday < eps) {
#endif
                    eps=maxepday;
               }
               /*
               Low level characters (below 4) are only forgiven while they
               have evil points.  Evil points can go negative (good) down
               to -200, but a negative value is pulled back up by 2 each
               time (and by that much less is counted as forgiven), never
               below -220.
               */
               if ((rec.level < 4 && rec.evil > 0) || rec.level > 3) {
                    if (rec.evil-eps < -200) {
                         if (rec.evil > -200) {
                              epstot+=rec.evil+200;
                              rec.evil=-200;
                         }
                    }
                    else {
                         rec.evil-=eps;
                         epstot+=eps;
                         if (rec.evil < 0) {
                              if (rec.level > 3) {
                                   rec.evil+=2;
                                   epstot-=2;
                                   if (rec.evil > 0) {
                                        rec.evil=0;
                                   }
                                   if (rec.evil < -220) {
                                        rec.evil=-220;
                                   }
                              }
                              else {
                                   rec.evil=0;
                              }
                         }
                    }
               }
               rec.settings&=~PS_EVILADDED;

               /*
               The inventory: recharge, delete, and gang house items.
               An item of a closed house is taken away; the holder is told
               the house was closed (PF_HOUSECLOSED) and a member of the
               same gang that the house items were taken (PF_HOUSEITEMS).
               An item of another gang's house is taken away too.
               */
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (rec.items[i] != 0L) {
                         /* "Recharge at cleanup": new number of uses */
                         if (rec.itemuses[i] >= 0) {
                              k=get_item_ability_value(
                                   ABL_RECHARGECLEANUP,rec.items[i],NULL);
                              if (k != 0) {
                                   rec.itemuses[i]=k;
                              }
                         }
                         /* "Delete from inventory at cleanup" */
                         if (item_has_ability(ABL_DELINVCLEANUP,
                              rec.items[i],NULL)) {
                              remove_item_from_inventory(-1,rec.items[i],
                                   &charges,&rec);
                         }
                         k=get_item_ability_value(ABL_GANGITEM,
                              rec.items[i],NULL);
                         if (k == 0) {
                              continue;
                         }
                         if (k > GH_WHITE) {
                              continue;
                         }
                         if (HOUSE_CLOSED(gh[k])) {
                              remove_item_from_inventory(-1,rec.items[i],
                                   &charges,&rec);
                              if (sameas(gh[k].leader,rec.userid)) {
                                   rec.flags|=PF_HOUSECLOSED;
                              }
                              if (sameas(gh[k].gang,rec.gang)) {
                                   rec.flags|=PF_HOUSEITEMS;
                              }
                         }
                         if (!sameas(rec.gang,gh[k].gang)) {
                              remove_item_from_inventory(-1,rec.items[i],
                                   &charges,&rec);
                         }
                    }
               }
               /* the same for the key ring */
               for (i=0 ; i < NKEYS ; i++) {
                    if (rec.keys[i] != 0L) {
                         if (rec.keyuses[i] >= 0) {
                              k=get_item_ability_value(
                                   ABL_RECHARGECLEANUP,rec.keys[i],NULL);
                              if (k != 0) {
                                   rec.keyuses[i]=k;
                              }
                         }
                         if (item_has_ability(ABL_DELINVCLEANUP,
                              rec.keys[i],NULL)) {
                              remove_item_from_inventory(-1,rec.keys[i],
                                   &charges,&rec);
                         }
                         k=get_item_ability_value(ABL_GANGITEM,
                              rec.keys[i],NULL);
                         if (k == 0) {
                              continue;
                         }
                         if (k > GH_WHITE) {
                              continue;
                         }
                         if (HOUSE_CLOSED(gh[k])) {
                              remove_item_from_inventory(-1,rec.keys[i],
                                   &charges,&rec);
                              if (sameas(gh[k].leader,rec.userid)) {
                                   rec.flags|=PF_HOUSECLOSED;
                              }
                              if (sameas(gh[k].gang,rec.gang)) {
                                   rec.flags|=PF_HOUSEITEMS;
                              }
                         }
                         if (!sameas(rec.gang,gh[k].gang)) {
                              remove_item_from_inventory(-1,rec.keys[i],
                                   &charges,&rec);
                         }
                    }
               }
               /* forget the last monster whose no-attack item was not
                  honoured, and let the character buy from a deed shop
                  again */
               rec.lastmon=0L;
               rec.flags&=~PF_SOLDDEED;

               /*
               A character who is standing in a closed gang house is
               moved to map 1: the evil reincarnation room with 40 or more
               evil points, the normal reincarnation room otherwise.
               (sic) The house number is not range checked here.
               */
               rm=get_room_data(rec.room,rec.map);
               if (rm->flags&RF_GANGHOUSE) {
                    if (HOUSE_CLOSED(gh[rm->ganghouse])) {
                         if (rm->ganghouse != 0) {
                              if (rec.evil >= 40) {
                                   rec.map=1L;
                                   rec.room=evilreincroom;
                              }
                              else {
                                   rec.map=1L;
                                   rec.room=reincroom;
                              }
                         }
                    }
               }
#ifdef GCWINNT
               if (!dfaUpdateDup(&rec)) {
#else
               if (!dupdbtv(&rec)) {
#endif
                    internal_error("Failplayerupdatclean",-1);
               }
          }
#ifdef GCWINNT
          rc=dfaAcqGT(&rec,&rec,0);
#else
          rc=agtbtv(&rec,&rec,0);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     shocst("MajorMUD User cleanup",
          "%d (%d) users, %s mins, %d EPs forgiven",nactive,nusers,
          spr("%lu",totmins),epstot);
     /* the developers' BBS also gets the figures as an error report */
     if (devmode) {
          internal_error(spr("%d users, %lu minutes, %d evil points, %d "
               "total users.\r",nactive,totmins,epstot,nusers),-1);
     }
     save_buffers(0);

     /*
     Pass 4: delete the gangs that have no members left or are marked for
     deletion.
     */
#ifdef GCWINNT
     dfaSetBlk(gangbb);
     rc=dfaStepLO(NULL);
#else
     setbtv(gangbb);
     rc=slobtv(NULL);
#endif
     cnt=0;
     while (rc != 0 && cnt < 10000) {
          cnt++;
          if (gangbb->data != NULL
           && (((struct gang *)gangbb->data)->members == 0
            || (((struct gang *)gangbb->data)->flags&GF_DELETE))) {
#ifdef GCWINNT
               if (dfaAcqAbs(NULL,dfaAbs(),0)) {
                    dfaDelete();
#else
               if (aabbtv(NULL,absbtv(),0)) {
                    delbtv();
#endif
               }
#ifdef GCWINNT
               rc=dfaStepLO(NULL);
#else
               rc=slobtv(NULL);
#endif
          }
          else {
#ifdef GCWINNT
               rc=dfaStepNX(NULL);
#else
               rc=snxbtv(NULL);
#endif
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     shocst("MajorMUD - Notice","Cleanup Complete");
     close_mmlog();
}

/*
Called by the BBS kernel when it deletes an account (the "delete-account"
routine of mudmodule).  If the kernel's deluser flag is set and a user-id
was given, the deletion is logged and the character that belongs to that
account is removed from the MajorMUD data files as well.
*/
void EXPORT
ljngame_dlarou(                    /* account deleted: drop the character  */
char *uid)                         /*   user-id of the deleted account     */
{
     if (deluser && uid != NULL) {
          /* write the activity log and remove the character */
#ifdef GCWINNT
          MMLog("Deleting Mud user %s\n",uid);
#else
          mmlog("Deleting Mud user %s\n",uid);
#endif
          delete_offline_mmud_user(uid);
     }
}

/*
Removes a character that is not logged on from the game's files.  Called
by ljngame_dlarou() and by the user cross-reference poll in LJNUPDT.
It deletes the evil points and bankbooks kept for the user-id, hands every
inventory and key item back to the item files (so limited items become
available again), takes the character out of its gang's member count
(flagging the gang when the leader goes), and finally deletes the
WCCUSERS record itself.  Nothing is shown to any player.
*/
void EXPORT
delete_offline_mmud_user(          /* remove a character from all files    */
char *userid)                      /*   BBS user-id of the character       */
{
     struct player *plr;           /* the shared WCCUSERS record buffer    */
     struct gang *gng;             /* the character's gang, if any         */
     int found,i;
     int charges;                  /* charges left on a returned item      */

     plr=userbuf;
     /* forget the evil points and bankbooks kept for this user-id */
     delete_evil_points(userid);
     delete_users_bankbooks(userid);
     /* read the character's record; stop if there is none */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     found=dfaAcqEQ(plr,userid,0);
     dfaRstBlk();
#else
     setbtv(userbb);
     found=acqbtv(plr,userid,0);
     rstbtv();
#endif
     if (!found) {
          return;
     }
     /* give back every carried item (100 inventory slots) */
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] != 0L) {
               remove_item_from_inventory(-1,plr->items[i],&charges,plr);
          }
     }
     /* and every key (50 key slots) */
     for (i=0 ; i < NKEYS ; i++) {
          if (plr->keys[i] != 0L) {
               remove_item_from_inventory(-1,plr->keys[i],&charges,plr);
          }
     }
     /*
     A gang member leaves the gang: one member fewer, the gang record is
     marked modified, and if the character was the leader the gang is
     flagged as disbanded.
     */
     if (plr->gang != NULL) {
          gng=get_gang_data(plr->gang);
          if (gng != NULL) {
               gng->modified=1;
               gng->members--;
               if (sameas(plr->firstname,gng->leader)) {
                    gng->flags|=GF_DISBANDED;
               }
          }
     }
     /* finally delete the character's record from WCCUSERS */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     if (dfaAcqEQ(plr,userid,0)) {
          dfaDelete();
#else
     setbtv(userbb);
     if (acqbtv(plr,userid,0)) {
          delbtv();
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Tells whether the file WCCKNOWS.SYS exists in the BBS folder.  Used only
by is_bturno_listed(): the registration number 94675841 counts as listed
only while this file is absent.  What the file is for is not known.
*/
STATIC char                        /*   returns 1 if the file exists       */
check_wccknows_file(void)          /* is WCCKNOWS.SYS present?             */
{
     if (access("wccknows.sys",0) == 0) {
          return(1);
     }
     return(0);
}

/*
Sends a mail message from "Sysop" to a BBS user through the kernel's
mail system (the old 6.x message structure).  Used for internal-error
reports and player feedback.  The message is built in the buffer mailmsg
that init__wccmmud() allocated, so only one mail can be built at a time.
The subject is cut to 50 characters.  When the sysop has set up a
second mail recipient (mailuser, owned by another part of the module) and
this is not a developer's BBS, a second copy is sent to that user, unless
it is the same person.
*/
void EXPORT
majormud_send_mail(                /* mail a message from "Sysop"          */
char *to,                          /*   recipient user-id                  */
char *subject,                     /*   subject line (cut to 50 chars)     */
char *text)                        /*   message text                       */
{
     /* start from an empty message and fill in the fixed parts */
#ifdef GCWINNT
     setmem(mailmsg,mailtxtlen+sizeof(struct message),0);
#else
     setmem(mailmsg,mailtxtlen+sizeof(struct oldmsg),0);
#endif
     strcpy(mailmsg->from,"Sysop");
     /* the kernel's topic field holds TPCSIZ-1 characters (50) */
     if (strlen(subject) >= TPCSIZ) {
          subject[TPCSIZ-1]=0;
     }
#ifndef GCWINNT
     mailmsg->auxtpc[0]=0;
     mailmsg->nreply=0;
     /* next message number from the kernel's running total */
     mailmsg->msgno=++sv.msgtot;
#endif
     mailmsg->crdate=today();
     mailmsg->crtime=now();
     mailmsg->flags=0;
     strcpy(mailmsg->to,to);
#ifndef GCWINNT
     strcpy(mailmsg->userto,to);
#endif
     strcpy(mailmsg->topic,subject);
#ifdef GCWINNT
     simpsnd(mailmsg,text,NULL);
     /*
     The second copy, for the person who watches the reports: the same
     message again with a new time, addressed to mailuser.
     */
#else
     strcpy(mailmsg->text,text);
     /*
     send it with GALME's backward-compatible call for 6.x-style messages
     (GME.H _oldsend(), imported as GALME ordinal 30)
     */
     _oldsend(mailmsg,NULL);
     /*
     The second copy, for the person who watches the reports: the same
     message again with a new number and time, addressed to mailuser.
     */
#endif
     if (mailuser != NULL && !devmode && !sameas(mailuser,to)) {
#ifndef GCWINNT
          mailmsg->msgno=++sv.msgtot;
#endif
          mailmsg->crdate=today();
          mailmsg->crtime=now();
          strcpy(mailmsg->to,mailuser);
#ifdef GCWINNT
          simpsnd(mailmsg,text,NULL);
#else
          strcpy(mailmsg->userto,mailuser);
          _oldsend(mailmsg,NULL);
#endif
     }
}

/*
Reports an internal error of the game (a missing record, a bad state)
that the code detected.  The player (when there is one) sees a red
"MUD Internal Error" notice with the detail text.  A report is then
mailed to the support address: the text names the character and the last
game status code (update_sysop_status()), the detail, the player's last
input line (cut so that the whole report fits in the 0x780-byte mail),
the module version and the BBS registration number.  Called from 53 places
all over the module.
*/
void EXPORT
internal_error(                    /* tell the player, mail the report     */
char *msg,                         /*   what went wrong (may be NULL)      */
int unum)                          /*   channel number, or -1 for none     */
{
#ifdef GCWINNT
     static char errtext[1921];    /* the report: a mail text and its NUL  */
#endif
     struct player *plr;
     char to[14];                  /* recipient of the report mail         */

     if (unum != -1) {
          /* show the error to the player on the channel */
          plr=get_player(unum);
          prf(ANSI_CLRLINE ANSI_LTRED);
          prf("MUD Internal Error - Please tell your sysop\r");
          if (msg != NULL) {
               prf(msg);
          }
          tell_user(unum);
          /* the report starts with "userid -- firstname" */
          if (plr != NULL) {
               strcpy(errtext,plr->userid);
               strcat(errtext," -- ");
               strcat(errtext,plr->firstname);
               strcat(errtext,"\n");
          }
     }
     else {
          strcpy(errtext,"\n");
     }
     /* then the last game status code */
     strcat(errtext,spr("GS: %d\n",gamestatus));
     /*
     The BBS with registration number 07356801 (evidently the developers'
     own) mails the local user "support"; every other BBS mails
     "support@WCC", an address on the developers' network (inferred).
     */
     if (sameas(bturno,"07356801")) {
          strcpy(to,"support");
     }
     else {
          strcpy(to,"support@WCC");
     }
     if (msg != NULL) {
          strcat(errtext,msg);
     }
     strcat(errtext,"\nINP:");
     /*
     (sic) Cut the kernel's input line so the report fits in the mail
     text.  The cut is made in input[] itself, not in a copy, so the
     player's line is shortened for good.
     */
     /* 0x77C: 1916, a few bytes short of the 1920-byte mail text     */
     if (strlen(input)+strlen(errtext)+strlen(mudver) > 0x77C) {
          input[0x77C-strlen(errtext)-strlen(mudver)]=0;
     }
     strcat(errtext,input);
     strcat(errtext,"\r\nV");
     strcat(errtext,mudver);
     /* subject "Internal Error - <registration number>[-Demo]" */
     majormud_send_mail(to,
          spr("Internal Error - %s%s",bturno,demomode ? "-Demo" : ""),
          errtext);
}

/*
Mails a player's FEEDBACK comments to the support address.  Called by
handle_commands() (LJNCMDS) for the FEEDBACK command, after it has restored
the player's whole typed line with rstrin().  The mail text is "user-id --
first name (map/room)", then "INP:" and the typed line (so the comments
themselves), then the module version, and goes to the same address as the
reports of internal_error().
(sic) When get_player() returns NULL, buf is never filled in and the
mail starts with whatever the stack held.
*/
void EXPORT
send_feedback_mail(                /* mail a player's feedback to support  */
int unum)                          /*   channel number, or -1 for none     */
{
     struct player *plr;
     char to[14];                  /* recipient of the report mail         */
     char buf[1922];               /* the mail text                        */

     /* the first line says who is writing and where he stands */
     if (unum != -1) {
          plr=get_player(unum);
          if (plr != NULL) {
               sprintf(buf,"%s -- %s (%d/%d)\n",plr->userid,plr->firstname,
                    (int)plr->map,(int)plr->room);
          }
     }
     else {
          strcpy(buf,"\n");
     }
     /* number 07356801 mails "support", all others "support@WCC" */
     if (sameas(bturno,"07356801")) {
          strcpy(to,"support");
     }
     else {
          strcpy(to,"support@WCC");
     }
     strcat(buf,"\nINP:");
     /* (sic) cut the kernel's input line in place, as internal_error() */
     if (strlen(input)+strlen(buf)+strlen(mudver) > 0x77C) {
          input[0x77C-strlen(buf)-strlen(mudver)]=0;
     }
     strcat(buf,input);
     strcat(buf,"\r\nV");
     strcat(buf,mudver);
     majormud_send_mail(to,
          spr("Feedback - %s%s",bturno,demomode ? "-Demo" : ""),buf);
}

/*
Shows the game's activity on the sysop console (developer BBS only).
Top line columns 40-53: the previous status code, the new one and the
channel number, with a spinning bar (- \ | /) at column 44 that moves
every call, so the sysop can see the game is alive.  The status code is
remembered in gamestatus for internal_error() to report.
*/
void
update_sysop_status(               /* show a status code on the console    */
int code)                          /*   what the game is doing now         */
{
#ifdef GCWINNT
     static char spinner=0;        /* console activity spinner, 0..3       */
#endif
     int x,y;

     if (devmode) {
          /* remember where the cursor is */
          x=curcurx();
          y=curcury();
          /* the spinner character */
          switch (spinner) {
          case 0:
               prat(44,0,"-");
               break;
          case 1:
               prat(44,0,"\\");
               break;
          case 2:
               prat(44,0,"|");
               break;
          case 3:
               prat(44,0,"/");
               break;
          }
          spinner++;
          if (spinner > 3) {
               spinner=0;
          }
          /* old code, new code and channel number */
          prat(40,0,"%3d",gamestatus);
          prat(46,0,"%3d",code);
          prat(51,0,"%3d",usrnum);
          locate(x,y);
     }
     gamestatus=code;
}

/*
DEMO CHECK.  Decides how many days of the 14-day demo are left and tells
the sysop on the console.  The first run stores today's date in the
BBS's general file (genbb) under the key "WCCREQUIREDUSERID" /
"WCCMMUDD"; later runs count the days from that date.  Called by
check_activation_code().  Returns 1 while days remain and 0 once the
demo has expired.  (This check is part of the registration code and is
reproduced unchanged.)
*/
char
check_demo_days_left(void)         /* days of the demo that remain         */
{
     int days;                     /* days left, 0 = expired               */
     int firstday,today_cof;
     struct demorec key,rec;

     /*
     Build the key one character at a time (the original wrote it this
     way, so that the names do not show up as strings in the DLL).
     First the record name "WCCREQUIREDUSERID" ...
     */
     setmem(&key,sizeof(struct demorec),0);
     key.name[0]='W';
     key.name[1]='C';
     key.name[2]='C';
     key.name[3]='R';
     key.name[4]='E';
     key.name[5]='Q';
     key.name[6]='U';
     key.name[7]='I';
     key.name[8]='R';
     key.name[9]='E';
     key.name[10]='D';
     key.name[11]='U';
     key.name[12]='S';
     key.name[13]='E';
     key.name[14]='R';
     key.name[15]='I';
     key.name[16]='D';
     key.name[17]=0;
     /* ... then the module name "WCCMMUDD"; the date stays 0 */
     key.modnam[0]='W';
     key.modnam[1]='C';
     key.modnam[2]='C';
     key.modnam[3]='M';
     key.modnam[4]='M';
     key.modnam[5]='U';
     key.modnam[6]='D';
     key.modnam[7]='D';
     key.modnam[8]=0;
     /* look the demo record up in the BBS general file */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(&rec,&key,0)) {
#else
     setbtv(genbb);
     if (acqbtv(&rec,&key,0)) {
#endif
          /* found: the demo started on rec.date and lasts 14 days */
          firstday=cofdat(rec.date);
          today_cof=cofdat(today());
          days=14-(today_cof-firstday);
          if (days <= 0) {
               days=0;
          }
     }
     else {
          /* first run ever: store today as the start of the demo */
          key.date=today();
#ifdef GCWINNT
          dfaInsertV(&key,sizeof(struct demorec));
#else
          invbtv(&key,sizeof(struct demorec));
#endif
          days=14;
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /* tell the sysop on the console how long the demo still runs */
     if (days) {
          shocst("MajorMUD - Notice","%d Demo days left",days);
     }
     else {
          shocst("MajorMUD - Notice","Demo Expired");
     }
     /* 1 = the demo may go on, 0 = it has expired */
     if (days) {
          return(1);
     }
     return(0);
}

/*
DEMO CHECK, first kind.  check_activation_code() (LJNMISC1) asks this
function whether the "DEMO" code selects the demo that ends on a fixed
date (demodated; the start-up screen then shows "Expires on ...").  In
this build it is a stub that always answers 0, so that kind of demo is
never selected and the 14-day demo of check_demo_days_left() applies.
*/
char
check_demo_variant(void)           /* always 0: no demo variant            */
{
     return(0);
}

/*
Tells whether this copy of the BBS software has a registration number that
is on the module's fixed list.  bturno is the eight-digit registration
number of the BBS, kept as ASCII text by the kernel's GSBL library.  The
function walks through its digits with nested switch statements, one
switch per digit, and returns 1 when the eight digits spell a number on
the list and 0 otherwise.  It reads bturno and changes nothing.

Called only by check_activation_code() (LJNMISC1), once at start-up.  For
a listed number that function sets both player limits to 0, whatever
activation code was entered, so nobody can enter the game.

This is registration code and is reproduced exactly as the original has
it, quirks included.  What the tree of switches contains:

  * Numbers whose first digit is 0 are handed to
    is_bturno_listed_lead0(), which holds the second half of the list.
  * 60 numbers are spelled out below and end in return(1): listed.
  * 8 numbers are spelled out but end in return(0), which is the same as
    not being listed.  The author evidently switched these entries off;
    the reason is not known.
  * 94675841 is listed only while the file WCCKNOWS.SYS does not exist
    (check_wccknows_file()).  Why is not known.
  * 9933280x stops one digit short: the eighth digit is evaluated but
    never compared, so no number can match this entry.
  * (sic) The case for numbers starting 50 has no break, so it runs on
    into the tests for numbers starting 54.  The two numbers listed
    under 54 (54059713 and 54473217) are therefore also accepted with
    the prefix 50 (50059713 and 50473217).  The reason is not known.

Every level has the same form: switch (bturno[i]-'0') with one case per
listed digit and "default: break;".  The compiler turns the levels with
many cases into jump tables (placed after the function) and the others
into compare chains.

Returns 1 when the registration number is on the list, 0 when it is not.
*/
char
is_bturno_listed(void)             /* is this BBS number on the list?      */
{
     /*
     digit 1 of the number: 0 goes to is_bturno_listed_lead0(), every
     other digit (1 to 9) selects a group of numbers checked below
     */
     switch (bturno[0]-'0') {
     case 0:
          /*
          numbers starting with 0 are checked by the second half of the
          list
          */
          return(is_bturno_listed_lead0());
     case 1:
          /*
          digit 2 after 1: the listed numbers continue with 1, 3, 4, 5,
          6, 7, 8, 9
          */
          switch (bturno[1]-'0') {
          case 1:
               /* digit 3 must be 9 */
               switch (bturno[2]-'0') {
               case 9:
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 4 */
                         switch (bturno[4]-'0') {
                         case 4:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 11954817 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 3:
               /* digit 3 must be 8 */
               switch (bturno[2]-'0') {
               case 8:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 2 */
                              switch (bturno[5]-'0') {
                              case 2:
                                   /* digit 7 must be 3 */
                                   switch (bturno[6]-'0') {
                                   case 3:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 13831233 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 4:
               /* digit 3 after 14: the listed numbers continue with 4, 5 */
               switch (bturno[2]-'0') {
               case 4:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 14466561 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 5:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 14571521 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* digit 3 after 15: the listed numbers continue with 4, 8 */
               switch (bturno[2]-'0') {
               case 4:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 15432129 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 8:
                    /* digit 4 must be 8 */
                    switch (bturno[3]-'0') {
                    case 8:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 4 */
                                        switch (bturno[7]-'0') {
                                        case 4:
                                             /* 15886914 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 6:
               /* digit 3 must be 8 */
               switch (bturno[2]-'0') {
               case 8:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 16876621 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 9 */
               switch (bturno[2]-'0') {
               case 9:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 4 */
                         switch (bturno[4]-'0') {
                         case 4:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 17964417 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 8:
               /* digit 3 must be 3 */
               switch (bturno[2]-'0') {
               case 3:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 18377921 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 6 */
               switch (bturno[2]-'0') {
               case 6:
                    /*
                    digit 4 after 196: the listed numbers continue with
                    3, 5
                    */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 19636161 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    case 5:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 19653825 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 2:
          /*
          digit 2 after 2: the listed numbers continue with 0, 4, 5, 6,
          7, 8, 9
          */
          switch (bturno[1]-'0') {
          case 0:
               /* digit 3 must be 5 */
               switch (bturno[2]-'0') {
               case 5:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 4 */
                         switch (bturno[4]-'0') {
                         case 4:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 3 */
                                   switch (bturno[6]-'0') {
                                   case 3:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 20514433 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 4:
               /* digit 3 must be 1 */
               switch (bturno[2]-'0') {
               case 1:
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 24143361 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* digit 3 must be 5 */
               switch (bturno[2]-'0') {
               case 5:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 25539521 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 6:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 9 */
                    switch (bturno[3]-'0') {
                    case 9:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /*
                                             26797761: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 0 */
               switch (bturno[2]-'0') {
               case 0:
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 27047809 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 8:
               /* digit 3 after 28: the listed numbers continue with 6, 7 */
               switch (bturno[2]-'0') {
               case 6:
                    /* digit 4 must be 2 */
                    switch (bturno[3]-'0') {
                    case 2:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 28626945 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 7:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 28713601 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 8 */
               switch (bturno[2]-'0') {
               case 8:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 29873349 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 3:
          /* digit 2 after 3: the listed numbers continue with 1, 5, 6, 7, 9 */
          switch (bturno[1]-'0') {
          case 1:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 31759745 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* digit 3 after 35: the listed numbers continue with 4, 7 */
               switch (bturno[2]-'0') {
               case 4:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /*
                                             35416321: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 7:
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 2 */
                              switch (bturno[5]-'0') {
                              case 2:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /*
                                             35747201: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 6:
               /* digit 3 must be 4 */
               switch (bturno[2]-'0') {
               case 4:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 36412609 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 37773441 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 6 */
               switch (bturno[2]-'0') {
               case 6:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 39665729 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 4:
          /* digit 2 after 4: the listed numbers continue with 1, 2, 7, 9 */
          switch (bturno[1]-'0') {
          case 1:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 0 */
                         switch (bturno[4]-'0') {
                         case 0:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 41750913 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 2:
               /* digit 3 must be 2 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 42209857 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 3 */
               switch (bturno[2]-'0') {
               case 3:
                    /*
                    digit 4 after 473: the listed numbers continue with
                    2, 4
                    */
                    switch (bturno[3]-'0') {
                    case 2:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 47323457 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    case 4:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 47341121 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 after 49: the listed numbers continue with 0, 6 */
               switch (bturno[2]-'0') {
               case 0:
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 49005121 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 6:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 49611521 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 5:
          /*
          digit 2 after 5: the listed numbers continue with 0, 4, 5, 7,
          8, 9
          */
          switch (bturno[1]-'0') {
          case 0:
               /* digit 3 must be 1 */
               switch (bturno[2]-'0') {
               case 1:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 50132153 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               /*
               (sic) no break here: a number starting 50 that gets past
               the tests above falls into the tests for numbers starting
               54, so the 54 numbers below are accepted with the 50
               prefix too
               */
          case 4:
               /* digit 3 after 54: the listed numbers continue with 0, 4 */
               switch (bturno[2]-'0') {
               case 0:
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 54059713 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 4:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 2 */
                              switch (bturno[5]-'0') {
                              case 2:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 54473217 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /*
                                             55701953: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 after 57: the listed numbers continue with 2, 6 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /*
                                             57216129: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 6:
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 0 */
                         switch (bturno[4]-'0') {
                         case 0:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /*
                                             57600129: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 8:
               /* digit 3 must be 9 */
               switch (bturno[2]-'0') {
               case 9:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 8 */
                         switch (bturno[4]-'0') {
                         case 8:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 58968513 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 59777921 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 6:
          /* digit 2 after 6: the listed numbers continue with 4, 5, 7, 8, 9 */
          switch (bturno[1]-'0') {
          case 4:
               /* digit 3 after 64: the listed numbers continue with 2, 9 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 0 */
                              switch (bturno[5]-'0') {
                              case 0:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 64232001 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 9:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 8 */
                         switch (bturno[4]-'0') {
                         case 8:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 64938753 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* digit 3 must be 4 */
               switch (bturno[2]-'0') {
               case 4:
                    /*
                    digit 4 after 654: the listed numbers continue with
                    1, 9
                    */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 65419457 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    case 9:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 65493521 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 8 */
               switch (bturno[2]-'0') {
               case 8:
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 3 */
                                   switch (bturno[6]-'0') {
                                   case 3:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 67859137 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 8:
               /* digit 3 must be 2 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 9 */
                    switch (bturno[3]-'0') {
                    case 9:
                         /* digit 5 must be 0 */
                         switch (bturno[4]-'0') {
                         case 0:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 68290303 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /*
                    digit 4 after 697: the listed numbers continue with
                    4, 9
                    */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 69741761 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    case 9:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 69792705 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 7:
          /*
          digit 2 after 7: the listed numbers continue with 0, 2, 4, 5,
          6, 7, 9
          */
          switch (bturno[1]-'0') {
          case 0:
               /* digit 3 must be 1 */
               switch (bturno[2]-'0') {
               case 1:
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* 70107713 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 2:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 2 */
                    switch (bturno[3]-'0') {
                    case 2:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 72722625 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 4:
               /* digit 3 after 74: the listed numbers continue with 1, 6 */
               switch (bturno[2]-'0') {
               case 1:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 0 */
                         switch (bturno[4]-'0') {
                         case 0:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 74160129 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 6:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 2 */
                              switch (bturno[5]-'0') {
                              case 2:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 74666241 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* digit 3 after 75: the listed numbers continue with 2, 4 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 8 */
                         switch (bturno[4]-'0') {
                         case 8:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 75278529 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 4:
                    /* digit 4 must be 8 */
                    switch (bturno[3]-'0') {
                    case 8:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 75487361 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 6:
               /* digit 3 must be 1 */
               switch (bturno[2]-'0') {
               case 1:
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 3 */
                                   switch (bturno[6]-'0') {
                                   case 3:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 76105537 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 2 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 2 */
                                        switch (bturno[7]-'0') {
                                        case 2:
                                             /* 77251642 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 0 */
               switch (bturno[2]-'0') {
               case 0:
                    /* digit 4 must be 9 */
                    switch (bturno[3]-'0') {
                    case 9:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 79092609 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 8:
          /* digit 2 after 8: the listed numbers continue with 1, 3, 4, 7, 9 */
          switch (bturno[1]-'0') {
          case 1:
               /* digit 3 must be 7 */
               switch (bturno[2]-'0') {
               case 7:
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 81741121 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 3:
               /* digit 3 must be 2 */
               switch (bturno[2]-'0') {
               case 2:
                    /* digit 4 must be 1 */
                    switch (bturno[3]-'0') {
                    case 1:
                         /* digit 5 must be 7 */
                         switch (bturno[4]-'0') {
                         case 7:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 83217361 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 4:
               /* digit 3 after 84: the listed numbers continue with 0, 2, 7 */
               switch (bturno[2]-'0') {
               case 0:
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 0 */
                              switch (bturno[5]-'0') {
                              case 0:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 84041025 is listed */
#ifdef GCWINNT
                                             return(0);
#else
                                             return(1);
#endif
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 2:
                    /* digit 4 must be 2 */
                    switch (bturno[3]-'0') {
                    case 2:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /*
                                             84229825: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 7:
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 3 */
                                   switch (bturno[6]-'0') {
                                   case 3:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 84769531 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* digit 3 must be 1 */
               switch (bturno[2]-'0') {
               case 1:
                    /* digit 4 must be 8 */
                    switch (bturno[3]-'0') {
                    case 8:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 6 */
                              switch (bturno[5]-'0') {
                              case 6:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 87185601 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 must be 8 */
               switch (bturno[2]-'0') {
               case 8:
                    /* digit 4 must be 8 */
                    switch (bturno[3]-'0') {
                    case 8:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 3 */
                              switch (bturno[5]-'0') {
                              case 3:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /*
                                             89881345: entry returns 0,
                                             so not listed (switched off,
                                             inferred)
                                             */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     case 9:
          /* digit 2 after 9: the listed numbers continue with 0, 2, 4, 9 */
          switch (bturno[1]-'0') {
          case 0:
               /* digit 3 must be 6 */
               switch (bturno[2]-'0') {
               case 6:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* 90672961 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 2:
               /* digit 3 must be 8 */
               switch (bturno[2]-'0') {
               case 8:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 4 */
                         switch (bturno[4]-'0') {
                         case 4:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 92834817 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 4:
               /* digit 3 after 94: the listed numbers continue with 3, 6, 7 */
               switch (bturno[2]-'0') {
               case 3:
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* 94343105 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 6:
                    /* digit 4 must be 7 */
                    switch (bturno[3]-'0') {
                    case 7:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /*
                                             94675841 is listed unless
                                             the file WCCKNOWS.SYS exists
                                             */
                                             if (check_wccknows_file()) {
                                                  return(0);
                                             }
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 7:
                    /* digit 4 must be 9 */
                    switch (bturno[3]-'0') {
                    case 9:
                         /* digit 5 must be 0 */
                         switch (bturno[4]-'0') {
                         case 0:
                              /* digit 6 must be 2 */
                              switch (bturno[5]-'0') {
                              case 2:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* 94790209 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* digit 3 after 99: the listed numbers continue with 3, 5 */
               switch (bturno[2]-'0') {
               case 3:
                    /* digit 4 must be 3 */
                    switch (bturno[3]-'0') {
                    case 3:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /*
                                        (sic) digit 8 of 9933280x is
                                        evaluated but never compared with
                                        any digit, so no number can match
                                        this entry; it looks switched
                                        off, reason not known (inferred)
                                        */
                                        switch (bturno[7]-'0') {
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 5:
                    /* digit 4 must be 2 */
                    switch (bturno[3]-'0') {
                    case 2:
                         /* digit 5 must be 9 */
                         switch (bturno[4]-'0') {
                         case 9:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 7 */
                                        switch (bturno[7]-'0') {
                                        case 7:
                                             /* 99529857 is listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     default:
          break;
     }
     /* no listed number matched */
     return(0);
}

/*
Second half of the BBS registration-number check, for numbers that start
with the digit 0.  is_bturno_listed() (3:AC12) looks at the first digit of
bturno (the eight ASCII digits of this copy's BBS registration number,
kept by the kernel) and, for a leading '0', hands the rest of the work to
this function.  It walks through the remaining seven digits with nested
switch statements, one switch per digit, and returns 1 only when all eight
digits spell one of the numbers on the fixed list below.  A number on the
list is one for which check_activation_code() (LJNMISC1) sets the licensed
player limit to 0, whatever activation code was entered.  This function
changes nothing: it only reads bturno.

The numbers with a leading 0 that the code spells out, in code order:

     02341716  02761153  03208549  04256449  05952961
     06065025  0735680?  08455745  08595521  09743425

Two of them do not behave like the others, and both are kept exactly as
the original code has them:

  * 08455745 is spelled out digit by digit like the rest, but its last
    step is return(0) instead of return(1), so the number is treated as
    not listed.  The original author evidently switched this entry off;
    the reason is not known.
  * 0735680? stops one digit short: the eighth digit is evaluated but
    never compared with anything, so no number can ever match this entry.
    Its first seven digits equal the first number of the list tested in
    init__wccmmud() (07356801), so the entry may have been disabled on
    purpose *(inferred)*.

Shape of the code: every level is written
switch (bturno[i]-'0') { case d: <next digit>; break; default: break; }.
That is how the original is built (the compiled bytes show a compare, a
break and a default at every level), and it is reproduced exactly.

Returns 1 when the registration number is on the list, 0 when it is not.
Called only from is_bturno_listed().
*/
STATIC char                        /*   returns 1 if listed                */
is_bturno_listed_lead0(void)       /* is this 0xxxxxxx number listed?      */
{
     /* first digit: only numbers starting with 0 are checked here */
     switch (bturno[0]-'0') {
     case 0:
          /* second digit selects the group of numbers; it can be 2 to 9 */
          switch (bturno[1]-'0') {
          case 2:
               /* third digit: 023... and 027... */
               switch (bturno[2]-'0') {
               case 3:
                    /* digits 4 to 8 of 02341716 */
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 1 */
                                   switch (bturno[6]-'0') {
                                   case 1:
                                        /* digit 8 must be 6 */
                                        switch (bturno[7]-'0') {
                                        case 6:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 7:
                    /* digits 4 to 8 of 02761153 */
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 1 */
                         switch (bturno[4]-'0') {
                         case 1:
                              /* digit 6 must be 1 */
                              switch (bturno[5]-'0') {
                              case 1:
                                   /* digit 7 must be 5 */
                                   switch (bturno[6]-'0') {
                                   case 5:
                                        /* digit 8 must be 3 */
                                        switch (bturno[7]-'0') {
                                        case 3:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 3:
               /* third digit: 033... */
               switch (bturno[2]-'0') {
               case 3:
                    /* digits 4 to 8 of 03308549 */
                    /* digit 4 must be 0 */
                    switch (bturno[3]-'0') {
                    case 0:
                         /* digit 5 must be 8 */
                         switch (bturno[4]-'0') {
                         case 8:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 4:
               /* third digit: 044... */
               switch (bturno[2]-'0') {
               case 4:
                    /* digits 4 to 8 of 04456449 */
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 9 */
                                        switch (bturno[7]-'0') {
                                        case 9:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 5:
               /* third digit: 059... */
               switch (bturno[2]-'0') {
               case 9:
                    /* digits 4 to 8 of 05952961 */
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 2 */
                         switch (bturno[4]-'0') {
                         case 2:
                              /* digit 6 must be 9 */
                              switch (bturno[5]-'0') {
                              case 9:
                                   /* digit 7 must be 6 */
                                   switch (bturno[6]-'0') {
                                   case 6:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 6:
               /* third digit: 060... */
               switch (bturno[2]-'0') {
               case 0:
                    /* digits 4 to 8 of 06065025 */
                    /* digit 4 must be 6 */
                    switch (bturno[3]-'0') {
                    case 6:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 0 */
                              switch (bturno[5]-'0') {
                              case 0:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 7:
               /* third digit: 073... */
               switch (bturno[2]-'0') {
               case 3:
                    /* digits 4 to 8 of 0735680?  (never matches, see above) */
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 6 */
                         switch (bturno[4]-'0') {
                         case 6:
                              /* digit 6 must be 8 */
                              switch (bturno[5]-'0') {
                              case 8:
                                   /* digit 7 must be 0 */
                                   switch (bturno[6]-'0') {
                                   case 0:
                                        /* (sic) digit 8 never compared */
                                        switch (bturno[7]-'0') {
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 8:
               /* third digit: 084... and 085... */
               switch (bturno[2]-'0') {
               case 4:
                    /* digits 4 to 8 of 08455745  (return 0, see above) */
                    /* digit 4 must be 5 */
                    switch (bturno[3]-'0') {
                    case 5:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 7 */
                              switch (bturno[5]-'0') {
                              case 7:
                                   /* digit 7 must be 4 */
                                   switch (bturno[6]-'0') {
                                   case 4:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* all digits match: (sic) off */
                                             return(0);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               case 5:
                    /* digits 4 to 8 of 08595521 */
                    /* digit 4 must be 9 */
                    switch (bturno[3]-'0') {
                    case 9:
                         /* digit 5 must be 5 */
                         switch (bturno[4]-'0') {
                         case 5:
                              /* digit 6 must be 5 */
                              switch (bturno[5]-'0') {
                              case 5:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 1 */
                                        switch (bturno[7]-'0') {
                                        case 1:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          case 9:
               /* third digit: 097... */
               switch (bturno[2]-'0') {
               case 7:
                    /* digits 4 to 8 of 09743425 */
                    /* digit 4 must be 4 */
                    switch (bturno[3]-'0') {
                    case 4:
                         /* digit 5 must be 3 */
                         switch (bturno[4]-'0') {
                         case 3:
                              /* digit 6 must be 4 */
                              switch (bturno[5]-'0') {
                              case 4:
                                   /* digit 7 must be 2 */
                                   switch (bturno[6]-'0') {
                                   case 2:
                                        /* digit 8 must be 5 */
                                        switch (bturno[7]-'0') {
                                        case 5:
                                             /* all digits match: listed */
                                             return(1);
                                        default:
                                             break;
                                        }
                                        break;
                                   default:
                                        break;
                                   }
                                   break;
                              default:
                                   break;
                              }
                              break;
                         default:
                              break;
                         }
                         break;
                    default:
                         break;
                    }
                    break;
               default:
                    break;
               }
               break;
          default:
               break;
          }
          break;
     }
     /* no entry matched */
     return(0);
}
