/***************************************************************************
 *                                                                         *
 *   LJNMISC1.C                                                            *
 *                                                                         *
 *   Two services used by other parts of MajorMUD.  First, the player-     *
 *   limit activation check that init__wccmmud() (LJNGAME) runs at         *
 *   start-up on the sysop's ACTIVATE option: it sets the licensed and     *
 *   maximum number of players in the game, or switches the game to demo   *
 *   mode.  Second, the add-on activation codes listed in the text file    *
 *   WCCADDON.SYS, which are read into a linked list on first use and      *
 *   compared with the codes generated for each add-on by                  *
 *   is_addon_activated() (LJNUTIL).                                       *
 *                                                                         *
 *   The WCCTEXT text-block codec (16:1994-1A0D) lies just before this     *
 *   file's first function in the DLL but is part of LJNMAP.C, where it    *
 *   is described.                                                         *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/* product numbers known to check_activation_code() */
#define PROD_MAJORMUD  0x154E      /* MajorMUD's own (init__wccmmud)       */
                                   /*   (5454 decimal)                     */
#define PROD_OTHER_A   0xEA        /* never accepted; product unknown      */
#define PROD_OTHER_B   0x285       /* never accepted; product unknown      */

/* player limits set by the demo code "DEMO" */
#define DEMODATEDUSERS 16          /* demo with an expiry date             */
#define DEMOUSERS      256         /* demo with days left to run           */
                                   /*   (same as the start-up licusers)    */

#define ADDONLINESIZ   100         /* WCCADDON.SYS line buffer size, in    */
                                   /*   bytes, with the terminating zero   */

STATIC void load_addon_sys(void);
STATIC char *find_addon_sys_text(long key);

/*
The file's own data (data segment seg51) holds one variable, the head
of the WCCADDON.SYS code list (ds51:0000-0003), followed by the two
string literals "WCCADDON.SYS" (0004) and "rt" (0011).  No other object
refers to seg51.
*/
#ifdef GCWINNT
static struct actcode *addoncodes=NULL; /* codes read from WCCADDON.SYS, or     */
#else
static struct actcode *addoncodes; /* codes read from WCCADDON.SYS, or     */
#endif
                                   /*   NULL before the file is read       */

/*
Checks the activation code that the sysop entered in the ACTIVATE option
and sets the number of players the game accepts.  Called once, at
start-up, by init__wccmmud() (LJNGAME), which passes the option text and
the product number PROD_MAJORMUD; when this function returns 0, the
caller stops the BBS with "Invalid Activation code entered!".

This is registration code and is reproduced exactly:

  * A missing code, the product numbers PROD_OTHER_A and PROD_OTHER_B,
    and any other unknown product number return 0 (code refused).
  * For PROD_MAJORMUD the function always returns 1, and the outcome is
    expressed through the two limits licusers (licensed players) and
    maxingame (maximum players in the game):
      - when the BBS registration number (bturno) is on the fixed list
        tested by is_bturno_listed() (LJNGAME), both limits become 0,
        so nobody can enter the game;
      - the code "DEMO" (exactly these four capital letters) selects a
        demo: DEMODATEDUSERS players and the flag demodated when
        check_demo_variant() agrees (in this build a stub that always
        says no), otherwise DEMOUSERS players and the flag demomode
        when check_demo_days_left() says the demo has days left, and
        otherwise 0 players;
      - any other code is compared with make_activation_code()
        (LJNMISC2) for the registration number and a player count n,
        starting from the current licusers (256 at start-up) and
        counting down to 0.  The first n whose generated code matches
        the entered code becomes both limits; when none matches, the
        limits end at 0.

Quirk worth knowing (the original's behaviour, kept): a wrong code is
not refused.  For MajorMUD's own product number the function returns 1
whatever the code is, so the caller's "Invalid Activation code entered!"
stop can only happen for a missing code (NULL) or another product number,
and init__wccmmud() passes neither *(inferred from its call at 3:1777)*.
A wrong code simply leaves licusers and maxingame at 0, which means that
nobody is admitted to the game *(inferred from the names)*.

Side effects: licusers and maxingame (LJNGLOBL) and, for the demo codes,
demomode or demodated (LJNGAME) are changed; nothing is printed here
(the demo helper and the caller do the talking).
*/
char
check_activation_code(             /* check the ACTIVATE option's code     */
char *code,                        /*   the code the sysop entered         */
int product)                       /*   product number (PROD_xxx)          */
{
     char rc;

     /* assume the code is refused until a case below says otherwise */
     rc=0;
     /* no code at all: refused */
     if (code == NULL) {
          return(0);
     }
     /* each product number has its own rule; only MajorMUD's is accepted */
     switch (product) {
#ifndef GCWINNT
     case PROD_OTHER_A:
          /* never accepted */
          break;
     case PROD_OTHER_B:
          /* never accepted */
          break;
#endif
     case PROD_MAJORMUD:
          /* a listed registration number gets no players at all */
          if (is_bturno_listed()) {
               licusers=0;
               maxingame=0;
               return(1);
          }
          /*
          The demo code "DEMO": exactly the four capital letters D, E, M, O
          (compared one character at a time, so "demo" in lower case is
          not a demo code and falls through to the normal check below).
          */
          if (strlen(code) == 4 && code[0] == 'D' && code[1] == 'E'
           && code[2] == 'M' && code[3] == 'O') {
               /*
               First kind of demo: one that ends on a fixed date (the
               start-up screen then shows "Expires on ...", inferred).
               check_demo_variant() is a stub that always answers no in
               this build, so this branch never runs *(inferred)*.
               */
               if (check_demo_variant()) {
                    /* demo with an expiry date */
                    demodated=1;
                    licusers=DEMODATEDUSERS;
                    maxingame=DEMODATEDUSERS;
                    return(1);
               }
               /*
               Second kind of demo: a trial counted in days.  The helper
               (LJNGAME) compares today's date with a start date it keeps
               in a Btrieve record, allows 14 days, tells the sysop
               "%d Demo days left" or "Demo Expired", and answers yes
               while days remain.
               */
               if (check_demo_days_left()) {
                    /* demo that still has days left to run */
                    demomode=1;
                    licusers=DEMOUSERS;
                    maxingame=DEMOUSERS;
                    return(1);
               }
               /* the demo has run out: no players */
               licusers=0;
               maxingame=0;
               return(1);
          }
          /*
          A real activation code: find the largest player count, from the
          current licusers down to 0, whose generated code is the code
          entered.  make_activation_code() builds, from this BBS's
          registration number and a player count, the code that a vendor
          would have sold for that many players, so a match tells us how
          many players the sysop paid for.  The loop stops at 0 when
          nothing matches.  Case matters (strcmp, not sameas).
          */
#ifdef GCWINNT
          if (strcmp(code,make_counted_code(bturno,4)) == 0) {
               licusers=4;
          }
          else if (strcmp(code,make_counted_code(bturno,16)) == 0) {
               licusers=16;
          }
          else if (strcmp(code,make_counted_code(bturno,256)) == 0) {
               licusers=256;
          }
          else {
               while (strcmp(code,make_counted_code(bturno,licusers)) != 0
                   && licusers > 0) {
                    licusers--;
               }
#else
          while (strcmp(code,make_activation_code(bturno,licusers)) != 0
              && licusers > 0) {
               licusers--;
#endif
          }
          /* the code was processed: accept it and allow that many players */
          rc=1;
          maxingame=licusers;
#ifdef GCWINNT
          break;
     case PROD_OTHER_A:
          /* never accepted */
          break;
     case PROD_OTHER_B:
          /* never accepted */
#endif
          break;
     default:
          /* unknown product: refused */
          rc=0;
          break;
     }
     return(rc);
}

/*
Reads the add-on activation codes from the text file WCCADDON.SYS into
the list addoncodes.  Each line has the form "number: code", for
example "2: ABCDEFGHIJ" *(example inferred from the parsing)*: the
add-on number is read with atoi() (Borland's stdlib.h defines it as
(int)atol(), so the number is cut to an int before it is stored in the
long field: the cwd at 16:1BEF), and the text after the colon, with all
its white space removed, is kept in a block of its own.
Lines without a colon, and lines for which no memory is left, are
skipped.  New entries are put at the front of the list, so the list
ends up in the reverse order of the file.  A missing file leaves the
list empty.  Called by find_addon_sys_text() whenever the list is empty.

Three original quirks are kept (see the (sic) notes in the code): the
number is cut to an int, a line too long for the buffer is read as two
lines, and a read error that is not the end of the file would make the
loop spin (inferred, not tested).
*/
STATIC void
load_addon_sys(void)               /* read WCCADDON.SYS into addoncodes    */
{
     FILE *fp;
     struct actcode *node;
     char *cp;
     char buf[ADDONLINESIZ];
#ifndef GCWINNT

#endif
     /* open the add-on code file for reading as text */
     fp=fopen("WCCADDON.SYS","rt");
     /* a missing file leaves the list empty */
     if (fp != NULL) {
          /* one list entry per line of the file */
          while (!feof(fp)) {
               /*
               Read the next line.  (sic) A line that does not fit in the
               buffer (99 characters, line end included) is cut: the first
               99 are one "line" and the rest comes back as the next one.
               Nothing read means the end of the file (or, not tested, a
               read error, after which feof() stays false and this loop
               would repeat).
               */
               cp=fgets(buf,ADDONLINESIZ,fp);
               if (cp == NULL) {
                    continue;
               }
               /* a zeroed entry for this line; no memory: skip the line */
               node=(struct actcode *)alczer(sizeof(struct actcode));
               if (node == NULL) {
                    continue;
               }
               /*
               The add-on number in front of the colon.  (sic) atoi() is
               really (int)atol(), so a number above 32767 is cut to an
               int before it is stored in the long field.
               */
               node->addon=atoi(cp);
               cp=strchr(cp,':');
               if (cp != NULL) {
                    /* the code after the colon, without white space */
                    cp++;
                    rmvwht(cp);
                    /* keep a private copy of the code (text plus the zero) */
                    node->code=(char *)alczer(strlen(cp)+1);
                    if (node->code != NULL) {
                         strcpy(node->code,cp);
                         /*
                         Cut the code at the line end (CR or LF).  The
                         rmvwht() above has already removed every white
                         space character, these included, so this loop
                         finds nothing to cut; it is only a safeguard.
                         */
                         for (cp=node->code ; *cp != '\0' ; ) {
                              if (*cp == '\r' || *cp == '\n') {
                                   *cp='\0';
                              }
                              else {
                                   cp++;
                              }
                         }
                         /* put the entry at the front of the list */
                         node->next=addoncodes;
                         addoncodes=node;
                         continue;
                    }
#ifdef GCWINNT
                    /* no colon, or no memory for the code: drop the entry */
                    galfree(node);
#endif
               }
#ifdef GCWINNT
               else {
                    galfree(node);
               }
#else
               /* no colon, or no memory for the code: drop the entry */
               galfree(node);
#endif
          }
          fclose(fp);
     }
}

/*
Frees the add-on code list read from WCCADDON.SYS, codes and entries
alike, and empties it, so that the next lookup reads the file again.
Called from ljngame_sttrou() (LJNGAME).
*/
void
free_addon_sys(void)               /* free the WCCADDON.SYS code list      */
{
     struct actcode *node,*next;

     /* walk the whole list, freeing each entry and the code it owns */
     for (node=addoncodes ; node != NULL ; node=next) {
          /* remember the next entry before this one is freed */
          next=node->next;
          if (node->code != NULL) {
               galfree(node->code);
          }
          galfree(node);
     }
     /* empty list: find_addon_sys_text() will read the file again */
     addoncodes=NULL;
}

/*
Looks up the code that WCCADDON.SYS gives for an add-on number.  The
file is read (load_addon_sys()) whenever the list is empty: on first
use, and again at every lookup while the file is missing or has no
usable line, since an empty list cannot be told from an unread one.
Returns the code text, or NULL when the file holds no code for that
add-on (or does not exist).  Called only by match_addon_sys_text().
*/
STATIC char *                      /*   returns the code, or NULL          */
find_addon_sys_text(               /* WCCADDON.SYS code for an add-on      */
long key)                          /*   add-on number                      */
{
     struct actcode *node;

     /* read the file when no list exists yet (first use, or after a free) */
     if (addoncodes == NULL) {
          load_addon_sys();
     }
     /* still empty means the file is missing or has no usable line */
#ifdef GCWINNT
     if (addoncodes == NULL) {
          return(NULL);
     }
     /* newest entry first, so the last line of the file wins */
     for (node=addoncodes ; node != NULL ; node=node->next) {
          if (node->addon == key) {
               return(node->code);
#else
     if (addoncodes != NULL) {
          /* newest entry first, so the last line of the file wins */
          for (node=addoncodes ; node != NULL ; node=node->next) {
               if (node->addon == key) {
                    return(node->code);
               }
#endif
          }
     }
     return(NULL);
}

/*
Tells whether WCCADDON.SYS holds, for an add-on number, exactly the code
given (compared with sameas(), so without regard to case).  Called by
the LJNUTIL function is_addon_activated(), which passes the code it
generates for the BBS registration number with make_addon_code()
(LJNMISC2).  Returns 1 when the code is listed for that add-on, 0
otherwise (also when the file is missing).  Nothing is changed.
*/
char                               /*   returns 1 if the code is listed    */
match_addon_sys_text(              /* is this the add-on's listed code?    */
char *str,                         /*   the code to look for               */
long key)                          /*   add-on number                      */
{
     char *text;

     /* the code the file lists for this add-on, if any */
     text=find_addon_sys_text(key);
     /* a listed code that equals the given one (any case) is a match */
#ifdef GCWINNT
     if (text == NULL) {
          return(0);
     }
     if (sameas(text,str)) {
#else
     if (text != NULL && sameas(text,str)) {
#endif
          return(1);
     }
     return(0);
}
