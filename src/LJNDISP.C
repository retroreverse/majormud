/***************************************************************************
 *                                                                         *
 *   LJNDISP.C                                                             *
 *                                                                         *
 *   Display routines: almost everything MajorMUD shows a player is        *
 *   formatted here with prf() and sent with tell_user().  The file        *
 *   holds the top-ten lists of heroes and gangs and their paging steps,   *
 *   the character sheet (status, health, profile, the description of a    *
 *   character seen with LOOK), the class, race, item, monster and spell   *
 *   lists, the room display (description, visible exits, items on the     *
 *   floor, hidden players, arrival and departure lines), item, monster    *
 *   and spell descriptions, inventory, shop and bank displays, party      *
 *   and gang member lists, the long text records of WCCTEXT, the sysop's  *
 *   debug and report screens, and a few helpers (the "please wait"        *
 *   spinner, number formatting with commas, the nrddebug.out debug        *
 *   file).  Commands (LJNCMDA and the other command files), the user      *
 *   polling routine in LJNGAME and the background cycle call into it.     *
 *   The per-user paging state it continues (ustate[]) and the top list    *
 *   (topten[]) live in LJNGAME's data.                                    *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"
#include "wccmmud.h"

/*
Screen-control strings this file uses that MAJORMUD.H does not name (the
others are its ANSI_ macros).  Like those, each is MajorMUD's own wrapper
"ESC[[ <ANSI sequence> | \b \b ... ]": the client-side filter strips the
wrapper, and the backspaces erase the "|" and padding on a plain terminal.
*/
#define ANSI_FGMAGENTA "\x1B[[\x1B[35m| \b \b \b]"   /* magenta text       */
#define ANSI_DKGREY    "\x1B[[\x1B[1;30m| \b \b \b \b]" /* dark grey text   */
#define ANSI_RESET     "\x1B[[\x1B[0m| \b \b \b]"    /* all attributes off */
#define ANSI_BGRED     "\x1B[[\x1B[41m| \b \b \b]"   /* red background     */
#define ANSI_BGBLACK   "\x1B[[\x1B[40m| \b \b \b]"   /* black background   */

#define EVIL_OUTLAW    40          /* evil points from which a character   */
                                   /*   counts as an Outlaw or worse       */
                                   /*   (get_legal_level() in LJNEVIL)     */
#define FORCEDLAWFUL   (-10)       /* player.lawful of a character the     */
                                   /*   sysop made lawful (LAWFUL command) */
#define WRAPCOLS       79          /* column where descriptions and lists  */
                                   /*   are word-wrapped (btutsw())        */

/*
A scratch table for counting items, laid over the kernel's shared record
buffer recbuf: display_items_in_room() (11:2C3D) and
display_inventory_items() (11:5E36) use it to group identical items, so
that "3 torches" is shown once instead of "torch, torch, torch".  Both
reach the counts at +0x190 (11:2C87, 11:5E99), right after 100 item
numbers.
*/
struct itemtally {                 /* item counting table (in recbuf)      */
     long itemnums[NINVITEMS];     /*   +0x000  item numbers, 0 = free     */
#ifdef GCWINNT
     SHORT counts[NINVITEMS];        /*   +0x190  how many of each           */
#else
     int counts[NINVITEMS];        /*   +0x190  how many of each           */
#endif
};

/*
One entry of the list of keys that display_users_keys() builds: every
distinct key a character carries, with how many of it (11:723B-75BF).
*/
struct keynode {                   /* keys-held list node, 60 bytes        */
     long itemnum;                 /*   +0x00  key item number             */
     char name[50];                /*   +0x04  key item name               */
     unsigned count;               /*   +0x36  how many of this key        */
     struct keynode *next;         /*   +0x38  next entry                  */
};

/* allocate one zeroed list entry (60 bytes) for display_users_keys() */
#define NEW_KEYNODE()  ((struct keynode *)alczer(sizeof(struct keynode)))
#define KEYNODE_NOMEM  "Unable to create Key Node (Out of memory)"

STATIC void send_line_to_user(char *text);

STATIC char *reverse_string(char *str);
STATIC char *format_number_with_commas(unsigned long number);
STATIC void write_debug_file(char *text);

/*
The file's own variables (data segment seg44).  The file has no
initialised variables: everything below is uninitialised (all zero in
the DLL), and the string literals follow at seg44:0221.  No other object
refers to seg44, so every variable is file-local.

Each variable below is used by exactly one function, and they lie in the
order of those functions in the code (prf_wait_cycle 11:0000,
display_user_desc 11:48F7, reverse_string 11:7DCC,
format_number_with_commas 11:7E32).  So they were probably function
statics in the original source *(inferred)*.  They are declared here at
file scope.  Moving each into its function would not change the bytes
as long as their order stays the same.
*/

/* ds44:0000 is a static of prf_wait_cycle() (only user; inferred) */
#ifdef GCWINNT
static char spinpos=0;             /* spinner frame shown next, 0..3       */
#else
static char spinpos;               /* spinner frame shown next, 0..3       */
#endif

/*
ds44:0001-0158 are statics of display_user_desc() (its only user;
inferred): the phrases that describe a character seen with LOOK.  The
function picks each phrase by the character's stat (or hair and eye
look) and copies it into its buffer before printing the description.
The sizes are the distances between the buffers in seg44.  The last
buffer's size is the room left before revbuf, which the longest phrase
copied into it fills exactly.
*/
static char strdesc[25];           /* strength: "puny".."Herculean"..      */
static char agidesc[21];           /* agility: "slowly".."blindingly fast" */
static char headesc[10];           /* health: "sickly".."colossal"         */
static char chadesc[125];          /* charm: a sentence, may name him/her  */
static char intdesc[17];           /* intellect: "utterly moronic"..       */
static char wildesc[50];           /* willpower: "seems a little naive"..  */
static char hairlendesc[18];       /* hair length: "no", "short ", ...     */
static char haircoldesc[12];       /* hair colour: "black".."grey"         */
static char eyecoldesc[15];        /* eye colour: "black".."golden"        */
static char wounddesc[25];         /* hit points: "unwounded" .. "mortally"*/
static char bleeddesc[26];         /* "" or " and is bleeding heavily!"    */

/* ds44:0159 is a static of reverse_string() (only user; inferred) */
static char revbuf[100];           /* the reversed copy it returns         */

/* ds44:01BD is a static of format_number_with_commas() (inferred) */
static char commabuf[100];         /* the formatted number it returns      */

/*
Shows the next frame of the "please wait" spinner: a backspace and one
of the characters - \ | / in turn, so that the character in front of
the cursor seems to turn while a long job runs.  The database update
routines (LJNUPDT), the evil-point clearing (LJNEVIL) and the name
check (LJNGAME) call it once per step; the caller sends the prf buffer
*(inferred)*.  spinpos counts 0, 1, 2, 3 and starts again at 0.
*/
void EXPORT
prf_wait_cycle(void)               /* next frame of the wait spinner       */
{
     /* pick the frame for the current position */
     switch (spinpos) {
     case 0:
          prf("\b-");
          break;
     case 1:
          prf("\b\\");
          break;
     case 2:
          prf("\b|");
          break;
     case 3:
          prf("\b/");
          break;
     }
     /* move on to the next frame, after the fourth back to the first */
     spinpos++;
     if (spinpos > 3) {
          spinpos=0;
     }
}

/*
Shows the short "Heroes of The Realm" list: a heading and the first ten
entries of the top-list topten[] (rank, name, class, gang, and "EDITED"
when a sysop has changed the character).  LJNGAME calls it from its
input state machine (ljngame_sttrou) when a player asks for the list
from the main menu (the exact menu is *(inferred)*).  Unlike
display_topten() it does not page: all lines are
sent at once, one tell_user() per line.  topten[0].nrecs holds how many
entries the list has, so a list shorter than ten stops early.  Empty
entries (class number 0) print nothing (tell_user() is still called).
Returns nothing; uses the current channel (usrnum).
*/
void EXPORT
display_only_topten(void)          /* main-menu list of the top ten heroes */
{
     int nrecs;
     int i=0;
     int max=10;                   /* a "top ten": at most ten lines       */

     /* the heading and the column titles */
     prf(ANSI_CLRLINE ANSI_BROWN);
     prf("Heroes of The Realm\r%s=-=-=-=-=-=-=-=-=-=\r\r",ANSI_FGGREY);
     prf("%s%-3.3s %s%-21.21s %s%-10.10s %s%-19.19s %s%-6.6s\r",
         ANSI_FGRED,"Rank",ANSI_FGGREEN,"Name",ANSI_FGMAGENTA,"Class",
         ANSI_FGBROWN,"Gang/Guild",ANSI_FGGREEN,"");
     prf("%s=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-\r",
         ANSI_DKGREY);
     prf(ANSI_RESET);
     tell_user(usrnum);
     clrprf();
     /* one line per entry, at most ten and no more than the list holds */
     nrecs=topten[0].nrecs;
     for ( ; i < max && i < nrecs ; i++) {
          if (topten[i].classnum != 0) {
               prf("%s%3.3s. %s%-21.21s %s%-10.10s %s%-19.19s %s%-6.6s\r",
                   ANSI_FGRED,spr("%d",i+1),
                   ANSI_FGGREEN,spr("%s %s",topten[i].name,
                                    topten[i].lastname),
                   ANSI_FGMAGENTA,get_class_name(topten[i].classnum),
                   ANSI_FGBROWN,topten[i].gang[0] != '\0'
                                ? topten[i].gang : "None",
                   ANSI_FGGREEN,topten[i].edited);
          }
          tell_user(usrnum);
          clrprf();
     }
}

/*
Shows the next line of a paged TOPTEN list and moves the player's list
position on.  display_topten() starts the list; after that the polling
routine of LJNGAME calls this once per cycle while USF_TOPTEN is set in
the player's ustate[] entry, so a long list does not flood the channel.

ustate[].listidx is the entry shown next and ustate[].listmax the end
of the list.  When the player asked for one class only
(ustate[].topclass), entries of other classes are skipped and
ustate[].toprank numbers the lines that are shown; otherwise the rank
is the entry's place in the list.  With the EXPINTEN option the line
also shows the experience (two 32-bit halves: billions and the rest)
and the "EDITED" mark.  At the end of the list the paging flag is
cleared, the player is put back to normal command input and gets the
prompt again.
*/
void EXPORT
display_next_topten(               /* next line of a paged TOPTEN list     */
struct topentry *top)              /*   the list being shown               */
{
     int idx;
#ifndef GCWINNT

#endif
     /* the entry to show this time */
     idx=ustate[usrnum].listidx;
     /*
     Show the entry if it is in use and either no class filter is set
     or the entry is of the class asked for.  (The second topclass test
     is redundant: a filter that is set is simply compared.)
     */
     if (top[idx].classnum != 0
      && (ustate[usrnum].topclass == 0
       || (ustate[usrnum].topclass != 0
        && ustate[usrnum].topclass == top[idx].classnum))) {
          if (expinten) {
               /* long form: with experience and the "EDITED" mark */
#ifdef GCWINNT
               prf("%s%3.3s. %s%-21.21s %s%-10.10s %s%-19.19s %s%-12.12s "
                   "%s%-6.6s\r",
                   /* rank: counted per class when filtered, else place */
                   ANSI_FGRED,ustate[usrnum].topclass != 0
                                                 ? spr("%d",ustate[usrnum].toprank++) : spr("%d",idx+1),
                   /* "first last", the class name and the gang ("None") */
                   ANSI_FGGREEN,spr("%s %s",top[idx].name,
                                    top[idx].lastname),
                   ANSI_FGMAGENTA,get_class_name(top[idx].classnum),
                   ANSI_FGBROWN,top[idx].gang[0] != '\0'
                                ? top[idx].gang : "None",
                   /* experience: billions, then the rest in nine digits */
                   ANSI_FGGREEN,top[idx].exphi != 0
                                ? spr("%lu%09lu",top[idx].exphi,
                                      top[idx].explo)
                                : spr("%lu",top[idx].explo),
                   ANSI_FGMAGENTA,spr("%s",top[idx].edited));
#else
               prf("%s%3.3s. %s%-21.21s %s%-10.10s %s%-19.19s %s%-12.12s "
                   "%s%-6.6s\r",
                   /* rank: counted per class when filtered, else place */
                   ANSI_FGRED,spr("%d",ustate[usrnum].topclass != 0
                                  ? ustate[usrnum].toprank++ : idx+1),
                   /* "first last", the class name and the gang ("None") */
                   ANSI_FGGREEN,spr("%s %s",top[idx].name,
                                    top[idx].lastname),
                   ANSI_FGMAGENTA,get_class_name(top[idx].classnum),
                   ANSI_FGBROWN,top[idx].gang[0] != '\0'
                                ? top[idx].gang : "None",
                   /* experience: billions, then the rest in nine digits */
                   ANSI_FGGREEN,top[idx].exphi != 0
                                ? spr("%lu%09lu",top[idx].exphi,
                                      top[idx].explo)
                                : spr("%lu",top[idx].explo),
                   ANSI_FGMAGENTA,spr("%s",top[idx].edited));
#endif
          }
          else {
               /* short form: rank, name, class and gang only */
#ifdef GCWINNT
               prf("%s%3.3s. %s%-21.21s %s%-10.10s %s%-19.19s\r",
                   ANSI_FGRED,ustate[usrnum].topclass != 0
                                                 ? spr("%d",ustate[usrnum].toprank++) : spr("%d",idx+1),
                   ANSI_FGGREEN,spr("%s %s",top[idx].name,
                                    top[idx].lastname),
                   ANSI_FGMAGENTA,get_class_name(top[idx].classnum),
                   ANSI_FGBROWN,top[idx].gang[0] != '\0'
                                ? top[idx].gang : "None");
#else
               prf("%s%3.3s. %s%-21.21s %s%-10.10s %s%-19.19s\r",
                   ANSI_FGRED,spr("%d",ustate[usrnum].topclass != 0
                                  ? ustate[usrnum].toprank++ : idx+1),
                   ANSI_FGGREEN,spr("%s %s",top[idx].name,
                                    top[idx].lastname),
                   ANSI_FGMAGENTA,get_class_name(top[idx].classnum),
                   ANSI_FGBROWN,top[idx].gang[0] != '\0'
                                ? top[idx].gang : "None");
#endif
          }
     }
     /* send the line (nothing for a skipped entry) */
     tell_user(usrnum);
     clrprf();
     /* on to the next entry; at the end stop paging and prompt again */
     ustate[usrnum].listidx++;
     if (ustate[usrnum].listidx >= ustate[usrnum].listmax) {
          ustate[usrnum].flags&=~USF_TOPTEN;
          usrptr->substt=SUBST_PLAYING;
          prf_prompt(usrnum);
          tell_user(usrnum);
     }
}

/*
Starts a paged TOPTEN list for the current player (the TOPTEN command,
cmd_topten in LJNCMDA).  Shows the heading and the column titles (with
an Experience column when the EXPINTEN option is on), then sets up the
paging state in the player's ustate[] entry: at most count lines (fewer
if the list is shorter), starting at the first entry.  The player's
input state becomes SUBST_LISTING, so that a key press ends the list,
and the first line is shown at once; display_next_topten() shows the
rest, one per polling cycle.
*/
void EXPORT
display_topten(                    /* start a paged TOPTEN list            */
int count,                         /*   lines to show at most              */
struct topentry *top)              /*   the list to show                   */
{
     /* the heading; "Class" is added when one class was asked for */
     prf(ANSI_CLRLINE ANSI_BROWN);
     prf("Top Heroes of the Realm\r%s-=-=-=-=-=-=-=-=-=-=-=-\r\r",
         ANSI_FGGREY);
     if (ustate[usrnum].topclass != 0) {
          prf("%sClass",ANSI_FGRED);
     }
     /* the column titles, with or without the Experience column */
     if (expinten) {
          prf("%s%-4.4s %s%-21.21s %s%-10.10s %s%-19.19s %s%-12.12s "
              "%s%6.6s\r",
              ANSI_FGRED,"Rank",ANSI_FGGREEN,"Name",ANSI_FGMAGENTA,"Class",
              ANSI_FGBROWN,"Gang/Guild",ANSI_FGGREEN,"Experience",
              ANSI_FGMAGENTA,"");
          prf("%s=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-"
              "=-=-=-=-=-=-=-=-=-=-=\r",ANSI_DKGREY);
     }
     else {
          prf("%s%-4.4s %s%-21.21s %s%-10.10s %s%-19.19s %s%-6.6s\r",
              ANSI_FGRED,"Rank",ANSI_FGGREEN,"Name",ANSI_FGMAGENTA,"Class",
              ANSI_FGBROWN,"Gang/Guild",ANSI_FGGREEN,"");
          prf("%s=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-"
              "=-=-=-=-=-=-=-=-=-=\r",ANSI_DKGREY);
     }
     prf(ANSI_RESET);
     tell_user(usrnum);
     clrprf();
     /* set up the paging state: count lines, or fewer if the list is short */
     if (top->nrecs < count) {
          ustate[usrnum].listmax=top->nrecs;
     }
     else {
          ustate[usrnum].listmax=count;
     }
     ustate[usrnum].listidx=0;
     ustate[usrnum].flags|=USF_TOPTEN;
     ustate[usrnum].listkey=0L;
     /* a key press now ends the list; show the first line straight away */
     usrptr->substt=SUBST_LISTING;
     display_next_topten(top);
}

/*
Shows the heading of the "Top Gangs of the Realm" list.  It is called
by display_top_gangs() (LJNBUFF), which then calls display_a_top_gang()
for each gang.  A sysop in debug mode, or every player when the
EXPTOPGANG option is on, also gets the gang experience column.
*/
void EXPORT
display_top_gang_header(void)      /* heading of the top gangs list        */
{
     prf(ANSI_CLRLINE ANSI_BROWN);
     prf("Top Gangs of the Realm\r%s-=-==-=-=-=-=-=-=-=-=-\r\r",ANSI_FGGREY);
     prf("%sRank %s%-19.19s %s%-11.11s %s%7.7s %s%s",ANSI_FGRED,
         ANSI_FGGREEN,"Gangname",ANSI_FGMAGENTA,"Leader",ANSI_FGBROWN,
         "Members",ANSI_FGGREEN,"Created");
     /* the experience column, for debugging sysops or when EXPTOPGANG */
     if (uflags[usrnum].debug || exptopgang) {
          prf("      %sExp",ANSI_FGBROWN);
     }
     prf("\r");
     prf(ANSI_DKGREY);
     prf("=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-"
         "=-=-=-\r");
     prf(ANSI_RESET);
}

/*
Shows one line of the top gangs list (called by display_top_gangs() in
LJNBUFF after display_top_gang_header()): the rank, the gang's name,
its leader, the number of members and the date it was founded.  When
the experience column is shown (a sysop in debug mode, or the
EXPTOPGANG option), the gang's experience follows.  A gang whose
experience has passed the 32-bit counter (GF_OVERFLOW) gets a second
line with the overflow: how many times it wrapped (when more than
once) and the experience past the cap.  A NULL gang shows nothing.
*/
void EXPORT
display_a_top_gang(                /* one line of the top gangs list       */
struct gang *gng,                  /*   the gang, NULL = none              */
int rank)                          /*   its place in the list              */
{
#ifdef GCWINNT
     if (gng == NULL) {
          return;
     }
     /* rank, name, leader, members and founding date */
     prf("%s%3.3s. %s%-19.19s %s%-11.11s %s%4.4s    %s%s",
         ANSI_FGRED,spr("%d",rank),ANSI_FGGREEN,gng->name,
         ANSI_FGMAGENTA,gng->leader,ANSI_FGBROWN,
         spr("%d",gng->members),ANSI_FGGREEN,ncedat(gng->created));
     /* the experience, for debugging sysops or when EXPTOPGANG */
     if (uflags[usrnum].debug || exptopgang) {
          prf("    %s%s",ANSI_FGBROWN,spr("%lu",gng->exp));
          /* a gang past the experience cap: show the overflow too */
          if (gng->flags&GF_OVERFLOW) {
               if (gng->overflows != 0) {
                    prf("\r%58.58s(%d times)","",gng->overflows+1);
#else
     if (gng != NULL) {
          /* rank, name, leader, members and founding date */
          prf("%s%3.3s. %s%-19.19s %s%-11.11s %s%4.4s    %s%s",
              ANSI_FGRED,spr("%d",rank),ANSI_FGGREEN,gng->name,
              ANSI_FGMAGENTA,gng->leader,ANSI_FGBROWN,
              spr("%d",gng->members),ANSI_FGGREEN,ncedat(gng->created));
          /* the experience, for debugging sysops or when EXPTOPGANG */
          if (uflags[usrnum].debug || exptopgang) {
               prf("    %s%s",ANSI_FGBROWN,spr("%lu",gng->exp));
               /* a gang past the experience cap: show the overflow too */
               if (gng->flags&GF_OVERFLOW) {
                    if (gng->overflows != 0) {
                         prf("\r%58.58s(%d times)","",gng->overflows+1);
                    }
                    prf("\r%58.58s+%s","",spr("%lu",gng->overexp));
#endif
               }
#ifdef GCWINNT
               prf("\r%58.58s+%s","",spr("%lu",gng->overexp));
#endif
          }
#ifndef GCWINNT
          prf("\r");
          tell_user(usrnum);
#endif
     }
#ifdef GCWINNT
     prf("\r");
     tell_user(usrnum);
#endif
}

/*
Meant to show the next line of a paged gang TOPTEN list.  It is empty
in 1.11p: USF_GANGTOP, the flag that would make the user polling
routine of LJNGAME call it, is never set, and the top gangs list is
shown in one go by display_top_gangs() (LJNBUFF) instead.
*/
void EXPORT
display_next_topten_gang(void)     /* gang list paging (empty in 1.11p)    */
{
}

/*
Shows a character's statistics sheet.  Called by the STATUS command
(handle_commands in LJNCMDS), by the SYSOP command (cmd_sysop in
LJNCMDB) and by LJNGAME while a new character is being named and
when a character enters the dungeon (ljngame_validate_name_polling,
ljndun; the occasions are *(inferred)* from the caller names).
usernum is the channel whose character is shown; the sheet goes to
the current channel (usrnum), so a sysop sees another player's sheet.
Returns nothing.

The lines are: name, lives and unspent character points; race,
experience and perception; class, level and stealth; hit points,
armour class (AC/DR, stored in tenths) and thievery; mana or kai
(depending on the class's magery) with spellcasting and traps;
picklocks; the six stats with tracking, martial arts and magic
resistance.  A red "*" marks a stat that is not at its base value, and
the mana value when the character has the Mana ability.  Then come the
poison warning, the character's rank in its group and the spells cast
on it: when the character shown is a sysop with debug on (the test is
uflags[usernum].debug, the channel shown, not the viewer's) the list of
their names with value and rounds, otherwise the "Descriptive Message"
of each spell that has one.  A character still on the old experience
system is converted first (restructure_experience()).
*/
void EXPORT
show_status(                       /* show a character's statistics sheet  */
int usernum)                       /*   channel of the character to show   */
{
     struct player *plr;
     struct class *cls;
     struct spell *spl;
     int i;
     int first;
     int ac;
     int absorb;
     long msgnum;
     struct mudmsg *msg;

     /* the character and its class must both be known */
     plr=get_player(usernum);
     if (plr == NULL) {
          return;
     }
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
     /* move a character from before 1.11 to the new experience system */
     if (!(plr->flags&PF_NEWEXP)) {
          restructure_experience(plr);
     }
     /* name, lives and unspent character points */
     prf(ANSI_CLRLINE ANSI_RESET);
     prf("%sName: %s%-29.29s    %sLives/CP:  %s%5d/%-5d\r",
         ANSI_FGGREEN,ANSI_FGCYAN,spr("%s %s",plr->firstname,plr->lastname),
         ANSI_FGGREEN,ANSI_FGCYAN,plr->lives,plr->cp);
     /* race, experience (billions and the rest) and perception */
     prf("%sRace: %s%-11.11s %sExp: %s%-15.15s %sPerception:  %s%5d\r",
         ANSI_FGGREEN,ANSI_FGCYAN,get_race_name(plr->race),
         ANSI_FGGREEN,ANSI_FGCYAN,plr->expbil != 0
                                  ? spr("%lu%09lu",plr->expbil,plr->exprem)
                                  : spr("%lu",plr->exprem),
         ANSI_FGGREEN,ANSI_FGCYAN,plr->perception);
     /* class, level and stealth */
     prf("%sClass: %s%-10.10s %sLevel: %s%-5d         %sStealth:     %s%5d\r",
         ANSI_FGGREEN,ANSI_FGCYAN,get_class_name(plr->class),
         ANSI_FGGREEN,ANSI_FGCYAN,plr->level,
         ANSI_FGGREEN,ANSI_FGCYAN,plr->stealth);
     /* hit points, armour class and damage resistance (tenths), thievery */
     ac=get_armour_rating(plr,&absorb);
     prf("%sHits: %s%5d/%-5d %sArmour Class: %s%3d/%-2d %sThievery:    "
         "%s%5d\r",
         ANSI_FGGREEN,ANSI_FGCYAN,plr->hp,plr->maxhp,
         ANSI_FGGREEN,ANSI_FGCYAN,ac/10,absorb/10,
         ANSI_FGGREEN,ANSI_FGCYAN,plr->thievery);
     /*
     The next line depends on the class's magic: none shows traps only,
     the four spellcasting kinds show mana and spellcasting, Kai shows
     kai.  A red "*" before the value marks the Mana ability.
     */
     switch (cls->magery) {
     case MAGERY_NONE:             /* no magic (and anything unknown):     */
     default:                      /*   traps only, in the right column    */
          prf("                                       %sTraps:       %s%5d\r",
              ANSI_FGGREEN,ANSI_FGCYAN,plr->traps);
          break;
     case MAGERY_MAGE:             /* the spellcasting classes: mana and   */
     case MAGERY_PRIEST:           /*   spellcasting                       */
     case MAGERY_DRUID:
     case MAGERY_BARD:
          prf("%sMana: %s%4d/%-5d %sSpellcasting: %s%-5d  %sTraps:       "
              "%s%5d\r",
              ANSI_FGGREEN,user_has_ability(ABL_MANA,-1,plr)
                           ? ANSI_LTRED "*" ANSI_CYAN : ANSI_FGCYAN " ",
              plr->mana,plr->maxmana,
              ANSI_FGGREEN,ANSI_FGCYAN,plr->spellcast,
              ANSI_FGGREEN,ANSI_FGCYAN,plr->traps);
          break;
     case MAGERY_KAI:              /* Kai: kai points, no spellcasting     */
          prf("%sKai:  %s%4d/%-5d                      %sTraps:       "
              "%s%5d\r",
              ANSI_FGGREEN,user_has_ability(ABL_MANA,-1,plr)
                           ? ANSI_LTRED "*" ANSI_CYAN : ANSI_FGCYAN " ",
              plr->mana,plr->maxmana,
              ANSI_FGGREEN,ANSI_FGCYAN,plr->traps);
          break;
     }
     /* picklocks, in the right column */
     prf("%s                                       Picklocks:   %s%5d\r",
         ANSI_FGGREEN,ANSI_FGCYAN,plr->picklocks);
     /*
     The six stats, two per line.  A stat that differs from its base
     value (raised or lowered by spells, items or abilities) gets a red
     "*" in front of it, the others a blank.
     */
     prf("%sStrength: %s%-5d  %sAgility:%s%-5d       %sTracking:    %s%5d\r",
         ANSI_FGGREEN,plr->str == plr->basstr
                      ? ANSI_FGCYAN " " : ANSI_LTRED "*",plr->str,
         ANSI_GREEN,plr->agi == plr->basagi
                    ? ANSI_FGCYAN " " : ANSI_LTRED "*",plr->agi,
         ANSI_GREEN,ANSI_FGCYAN,plr->tracking);
     prf("%sIntellect:%s%-5d  %sHealth: %s%-5d       %sMartial Arts:%s%5d\r",
         ANSI_FGGREEN,plr->intel == plr->basint
                      ? ANSI_FGCYAN " " : ANSI_LTRED "*",plr->intel,
         ANSI_GREEN,plr->hea == plr->bashea
                    ? ANSI_FGCYAN " " : ANSI_LTRED "*",plr->hea,
         ANSI_GREEN,ANSI_FGCYAN,plr->martial);
     prf("%sWillpower:%s%-5d  %sCharm:  %s%-5d       %sMagicRes:    %s%5d\r",
         ANSI_FGGREEN,plr->wil == plr->baswil
                      ? ANSI_FGCYAN " " : ANSI_LTRED "*",plr->wil,
         ANSI_GREEN,plr->cha == plr->bascha
                    ? ANSI_FGCYAN " " : ANSI_LTRED "*",plr->cha,
         ANSI_GREEN,ANSI_FGCYAN,plr->mr);
     /* poison warning */
     if (plr->poison > 0) {
          prf("%sYou are Poisoned!\r",ANSI_LTRED);
     }
     /* back to normal colours for the rest of the sheet */
     prf(ANSI_NORMAL);
     /* the character's rank in its group (1 front, 2 back) */
     if (plr->rank == 1) {
          prf("You are in the front rank of your group.\r");
     }
     else if (plr->rank == 2) {
          prf("You are in the back rank of your group.\r");
     }
     if (uflags[usernum].debug) {
          /*
          Debug mode of the shown character: list the spells cast on it
          on one line, with the value rolled and the rounds left of
          each, separated by commas and ended with a full stop.
          */
          first=1;
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    spl=get_spell_data(plr->spells[i]);
                    if (spl != NULL) {
                         if (first) {
                              /* the first spell starts the list */
                              first=0;
                              prf("You have the following spell cast upon "
                                  "you:\r");
                              /*
                              (sic) debug is always set here, so the plain
                              "else" forms below can never run.
                              */
                              if (uflags[usernum].debug) {
                                   prf("  %s (%d,%d)",spl->name,
                                       plr->spellvals[i],plr->spellrnds[i]);
                              }
                              else {
                                   prf("  %s",spl->name);
                              }
                         }
                         /* each later spell follows after a comma */
                         else if (uflags[usernum].debug) {
                              prf(", %s (%d,%d)",spl->name,
                                  plr->spellvals[i],plr->spellrnds[i]);
                         }
                         else {
                              prf(", %s",spl->name);
                         }
                    }
               }
          }
          /* end the list with a full stop, if any, and a blank line */
          if (!first) {
               prf(".\r");
          }
          prf("\r");
     }
     else {
          /*
          Everybody else: for each spell cast on the character that has
          a "Descriptive Message" ability, show the third text of that
          message (WCCMSG msgs[2]), presumably a line on how the
          character looks under the spell *(inferred)*.
          */
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    spl=get_spell_data(plr->spells[i]);
                    if (spl != NULL) {
                         /* the spell's "Descriptive Message" number */
                         msgnum=get_spell_ability_value(ABL_DESCMSG,0,spl);
                         if (msgnum != 0) {
                              msg=get_message_data(msgnum);
                              if (msg != NULL && msg->msgs[2][0] != '\0') {
                                   prf("%s\r",msg->msgs[2]);
                              }
                         }
                    }
               }
          }
     }
     /* send the whole sheet to the current channel */
     tell_user(usrnum);
}

/*
Shows a character's hit points, and its mana or kai if it has any, as
"current/maximum [percent]" on one line (the HEALTH command).  usernum
is the channel whose character is shown; the line is sent to that
channel.  A character with no maximum hit points yet, or with an
unknown class, gets nothing.
*/
void EXPORT
show_health(                       /* show hit points and mana or kai      */
int usernum)                       /*   channel of the character           */
{
     struct player *plr;
     struct class *cls;
     int hppct;
     int manapct;

     /* the character, with hit points set up, and its class */
     plr=get_player(usernum);
     if (plr == NULL) {
          return;
     }
     if (plr->maxhp == 0) {
          return;
     }
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
     prf(ANSI_CLRLINE ANSI_NORMAL);
     /* hit points as a percentage of the maximum (long, so *100 fits) */
     hppct=(int)(plr->hp*100L/plr->maxhp);
     if (plr->maxmana > 0) {
          /* a caster: hit points and mana (or kai for a Kai class) */
          manapct=(int)(plr->mana*100L/plr->maxmana);
          prf("Health: %5d/%-5d [%d%%]  %s: %3d/%-3d [%d%%]\r",
              plr->hp,plr->maxhp,hppct,
              cls->magery == MAGERY_KAI ? "Kai" : "Mana",
              plr->mana,plr->maxmana,manapct);
     }
     else {
          /* no mana: hit points only */
          prf("Health: %5d/%-5d [%d%%]\r",plr->hp,plr->maxhp,hppct);
     }
     tell_user(usernum);
}

/*
Lists the classes of WCCCLASS to the current player: with brief set,
the names only (one per line); otherwise each name with its class
number in brackets, which is what the player types to choose a class
when creating or changing a character.  Called from the new-character
and race-change menus of LJNGAME (ljngame_sttrou; the menus are
*(inferred)*) and from the help text (help_text in LJNHELP).  The list
stops after 100 classes.  Uses the current channel (usrnum).
*/
void EXPORT
display_class_list(                /* list the classes                     */
char brief)                        /*   1 = names only                     */
{
     int cnt=0;
     struct class cls;

#ifdef GCWINNT
     dfaSetBlk(classbb);
#else
     setbtv(classbb);
#endif
     prf(ANSI_NORMAL);
     /* walk the class file in key order (class number) */
#ifdef GCWINNT
     if (dfaQueryLO(0)) {
#else
     if (qlobtv(0)) {
#endif
          do {
               cnt++;
#ifdef GCWINNT
               dfaAbsRec(&cls,0);
#else
               gcrbtv(&cls,0);
#endif
               if (brief) {
                    prf(ANSI_GREY);
                    prf("%s\r",cls.name);
               }
               /* "[n]  name": one more blank after a one-digit number */
               else if (cls.number < 10) {
                    prf("%s[%s%d%s]%s  %s\r",ANSI_DKGREY,ANSI_WHITE,
                        cls.number,ANSI_DKGREY,ANSI_GREY,cls.name);
               }
               else {
                    prf("%s[%s%d%s]%s %s\r",ANSI_DKGREY,ANSI_WHITE,
                        cls.number,ANSI_DKGREY,ANSI_GREY,cls.name);
               }
               tell_user(usrnum);
#ifdef GCWINNT
          } while (dfaQueryNX() && cnt < 100);
#else
          } while (qnxbtv() && cnt < 100);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Lists the races of WCCRACE to the current player, exactly as the
class list (display_class_list()) does for the classes: names only
with brief set, otherwise "[number] name".  The list stops after 200 races.
*/
void EXPORT
display_race_list(                 /* list the races                       */
char brief)                        /*   1 = names only                     */
{
     int cnt=0;
     struct race rac;

#ifdef GCWINNT
     dfaSetBlk(racebb);
#else
     setbtv(racebb);
#endif
     prf(ANSI_NORMAL);
     /* walk the race file in key order (race number) */
#ifdef GCWINNT
     if (dfaQueryLO(0)) {
#else
     if (qlobtv(0)) {
#endif
          do {
               cnt++;
#ifdef GCWINNT
               dfaAbsRec(&rac,0);
#else
               gcrbtv(&rac,0);
#endif
               if (brief) {
                    prf(ANSI_GREY);
                    prf("%s\r",rac.name);
               }
               /* "[n]  name": one more blank after a one-digit number */
               else if (rac.number < 10) {
                    prf("%s[%s%d%s]%s  %s\r",ANSI_DKGREY,ANSI_WHITE,
                        rac.number,ANSI_DKGREY,ANSI_GREY,rac.name);
               }
               else {
                    prf("%s[%s%d%s]%s %s\r",ANSI_DKGREY,ANSI_WHITE,
                        rac.number,ANSI_DKGREY,ANSI_GREY,rac.name);
               }
               tell_user(usrnum);
#ifdef GCWINNT
          } while (dfaQueryNX() && cnt < 200);
#else
          } while (qnxbtv() && cnt < 200);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Sysop report: lists every record of the limited-item ownership file
WCCITOWN with the item's name and where the copy is (a map and room,
a player, or an active monster).  Called from the SYSOP command
(LJNCMDB).  The output is sent every 50 records and at the end, and
the list stops after 1000 records.  The map, room and monster numbers
are long in the record, but only their low 16 bits are passed to the
"%d" formats (one-word pushes at 11:13AC, 11:13AF and 11:13DF), so the
source cast them to int.
*/
void EXPORT
display_list_of_limited_items(void) /* sysop: list WCCITOWN records        */
{
     struct item *itm;
     int cnt=0;
     struct itemown own;

     /* work on the ownership file WCCITOWN */
#ifdef GCWINNT
     dfaSetBlk(itownbb);
#else
     setbtv(itownbb);
#endif
     /* walk the ownership file in physical order */
#ifdef GCWINNT
     if (dfaStepLO(&own)) {
#else
     if (slobtv(&own)) {
#endif
          do {
               /* look up the item this record is a copy of */
               cnt++;
               itm=get_item_data(own.itemnum);
               if (itm != NULL) {
                    /* where the copy is depends on the owner type */
                    switch (own.owntype) {
                    case OWN_ROOM:
                         prf("Item %s Map %d Room %d\r",itm->name,
                             (int)own.mapnum,(int)own.roomnum);
                         break;
                    case OWN_USER:
                         prf("Item %s User %s\r",itm->name,own.userid);
                         break;
                    case OWN_MONSTER:
                         prf("Item %s Monster %d\r",itm->name,
                             (int)own.monnum);
                         break;
                    default:
                         prf("Error\r");
                         break;
                    }
                    /* send the output every 50 records */
                    if (cnt%50 == 0) {
                         tell_user(usrnum);
                    }
               }
               /* the record names an item that does not exist */
               else {
                    prf("No item error\r");
               }
#ifdef GCWINNT
          } while (dfaStepNX(&own) && cnt < 1000);
#else
          } while (snxbtv(&own) && cnt < 1000);
#endif
     }
     /* send what is left and give the file back */
     tell_user(usrnum);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

#ifdef GCWINNT
/*
Adds a carriage return to a line of text, sends it to the current
player and empties the prf buffer.  Only the report of the limited
items, display_new_list_of_limited_items(), uses it (11:1BFF).
*/
#else
/*
Adds a carriage return to a line of text, sends it to the current
player and empties the prf buffer.  Only the report of the limited
items, display_new_list_of_limited_item(), uses it (11:1BFF).
*/
#endif
STATIC void
send_line_to_user(                 /* send one line to the current player  */
char *text)                        /*   the line, without the return       */
{
     prf("%s\r",text);
     tell_user(usrnum);
     clrprf();
}

/*
The sysop's report of the limited items and where every copy of them is:
the NEWLIMITED word of the sysop command (cmd_sysop() in LJNCMDB.C,
23:51D9-5217, which also checks the sysop's key first).  Every record of
the limited-item ownership file WCCITOWN says where one copy of a limited
item is: lying in a room (map and room), carried by a player (user-id) or
carried by an active monster (monster number).

The function reads the whole file into a linked list sorted by item name
(an insertion sort), then prints one line per copy, filtered by the words
the sysop typed after NEWLIMITED (margv[3] and margv[4]; the command
itself takes three words, so margc is 3 when there is no filter):
  * no filter: every copy;
  * MAP: copies lying in rooms; MAP n: those in rooms of map n;
  * GANG: copies lying in gang houses; GANG name: those in that house;
  * USER: copies carried by players; MONSTER: copies carried by monsters;
  * NAME item: copies of that item.
The filter words may be abbreviated (sameto()).  At the end the list is
freed again.

Original quirks the bytes keep (marked (sic) in the code):
  * the item name is looked up in WCCITEMS with the ownership record's
    own record id, not with the item number the record holds;
  * USER id lists every copy carried by any player (the test without the
    id already lets them all through), and MONSTER takes no argument;
  * NAME item never shows copies lying in rooms, because room copies are
    tested a second time against the MAP and GANG filters only;
  * MAP n compares only the low 16 bits of the map number.
*/
void EXPORT
#ifdef GCWINNT
display_new_list_of_limited_items(void) /* sysop: limited item report */
#else
display_new_list_of_limited_item(void) /* sysop: limited item report */
#endif
{
     struct room *rm;              /* room of a copy lying on the floor    */
     struct itownnode *head;       /* first entry of the sorted list       */
     struct itownnode *cur;        /* list tail while building; then the   */
                                   /*   entry being shown                  */
     struct itownnode *prev;       /* insertion point: entry before        */
     struct itownnode *walk;       /*   and entry after                    */
     struct itownnode *node;       /* entry for the record just read       */
     int rc;                       /* a WCCITOWN record was read           */
     struct item itm;              /* WCCITEMS record of the copy          */
     struct itemown own;           /* WCCITOWN record being read           */
     struct actmon mon;            /* WCCACMSR record of a carrier         */
     char buf[100];                /* the line being shown                 */

     /*
     The first list entry.  (sic) When the allocation fails the sysop's
     console gets a warning, but the code then writes through the NULL
     pointer anyway.
     */
     if ((node=(struct itownnode *)alczer(sizeof(struct itownnode))) == NULL) {
          shocst("MajorMud - Warning","Unable to create Item Owner Node");
     }
     node->next=NULL;
     head=node;
     cur=node;
     /* read the ownership file from its first record (Btrieve step) */
#ifdef GCWINNT
     dfaSetBlk(itownbb);
     rc=dfaStepLO(&own);
#else
     setbtv(itownbb);
     rc=slobtv(&own);
#endif
     while (rc != 0) {
          /* copy where this copy is into the list entry */
          node->ownid=own.id;
          node->owntype=own.owntype;
          node->mapnum=own.mapnum;
          node->roomnum=own.roomnum;
          node->monnum=own.monnum;
          strcpy(node->userid,own.userid);
          /*
          Look up the item's name.  (sic) The key used is node->ownid, the
          ownership record's own record id (itemown.id), not
          itemown.itemnum, which is never copied; so the name shown is that
          of the item whose number equals the record id (11:1525-15C1).
          When no such item exists the entry is dropped.
          */
#ifdef GCWINNT
          dfaSetBlk(itembb);
          if (dfaAcqEQ(&itm,&node->ownid,0)) {
#else
          setbtv(itembb);
          if (acqbtv(&itm,&node->ownid,0)) {
#endif
               strcpy(node->itemname,itm.name);
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               /* a copy carried by a monster: also note the monster's name */
               if (node->owntype == OWN_MONSTER && node->monnum != 0L) {
#ifdef GCWINNT
                    dfaSetBlk(acmonbb);
                    if (dfaAcqEQ(&mon,&node->monnum,0)) {
#else
                    setbtv(acmonbb);
                    if (acqbtv(&mon,&node->monnum,0)) {
#endif
                         strcpy(node->monname,mon.name);
                    }
                    else {
                         strcpy(node->monname,"Unknown Monster");
                    }
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
               }
               /*
               Insert the entry in name order: in front of the list, at
               its end, or in front of the first entry whose name sorts
               after it.
               */
               if (strcmp(node->itemname,head->itemname) <= 0) {
                    node->next=head;
                    head=node;
               }
               else if (strcmp(node->itemname,cur->itemname) >= 0) {
                    cur->next=node;
                    cur=cur->next;
               }
               else {
                    prev=head;
                    walk=prev->next;
                    while (strcmp(node->itemname,walk->itemname) >= 0
                        && walk->next != NULL) {
                         prev=prev->next;
                         walk=walk->next;
                    }
                    node->next=walk;
                    prev->next=node;
               }
          }
          else {
               /* item not found: drop the entry */
               galfree(node);
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
          }
          /* next ownership record, and a fresh entry for it */
#ifdef GCWINNT
          rc=dfaStepNX(&own);
#else
          rc=snxbtv(&own);
#endif
          if (rc != 0) {
               if ((node=(struct itownnode *)alczer(sizeof(struct itownnode)))
                   == NULL) {
                    shocst("MajorMud - Warning",
                           "Unable to create Item Owner Node");
               }
               node->next=NULL;
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /*
     Show the entries that pass the sysop's filter.  margv[3] is the
     filter word, margv[4] its argument; margc counts the command words.
     (sic) The plain USER and MONSTER tests do not look at margc, so they
     also pass every player or monster copy when an argument was typed;
     the USER id test after them is never the deciding one.
     */
     for (cur=head ; cur != NULL ; cur=cur->next) {
          if (margc == 3
           || (margc == 4 && cur->owntype == OWN_ROOM
            && (sameto(margv[3],"map") || sameto(margv[3],"gang")))
           || (cur->owntype == OWN_USER && sameto(margv[3],"user"))
           || (cur->owntype == OWN_MONSTER && sameto(margv[3],"monster"))
           || (margc == 5 && cur->owntype == OWN_ROOM
            && (sameto(margv[3],"gang")
             || (sameto(margv[3],"map")
              && (int)atol(margv[4]) == (int)cur->mapnum)))
           || (cur->owntype == OWN_USER && sameto(margv[3],"user")
            && sameto(margv[4],cur->userid))
           || (sameto(margv[3],"name") && sameto(margv[4],cur->itemname))) {
               switch (cur->owntype) {
               case OWN_ROOM:
                    /* lying in a room: name the gang house, if it is one */
#ifdef GCWINNT
                    dfaSetBlk(roombb);
#else
                    setbtv(roombb);
#endif
                    rm=get_room_data(cur->roomnum,cur->mapnum);
#ifdef GCWINNT
                    dfaRstBlk();
#else
                    rstbtv();
#endif
                    if (rm->ganghouse != GH_NONE) {
                         sprintf(buf,"Item %s Map %lu Room %lu (%s)",
                                 cur->itemname,cur->mapnum,cur->roomnum,
                                 ganghouses[rm->ganghouse]);
                    }
                    else {
                         sprintf(buf,"Item %s Map %lu Room %lu",
                                 cur->itemname,cur->mapnum,cur->roomnum);
                    }
                    /*
                    The room filters are tested again here, now that the
                    room is known (GANG needs its gang house; the map
                    number compares only the low 16 bits, as above).
                    */
                    if (margc == 3
                     || (cur->owntype == OWN_ROOM && margc == 4
                      && (sameto(margv[3],"map")
                       || (sameto(margv[3],"gang")
                        && rm->ganghouse != GH_NONE)))
                     || (margc == 5
                      && ((sameto(margv[3],"map")
                        && (int)atol(margv[4]) == (int)cur->mapnum)
                       || (sameto(margv[3],"gang")
                        && rm->ganghouse != GH_NONE
                        && sameto(margv[4],ganghouses[rm->ganghouse]))))) {
                         send_line_to_user(buf);
                    }
                    break;
               case OWN_USER:
                    /* carried by a player */
                    sprintf(buf,"Item %s User %s",cur->itemname,cur->userid);
                    send_line_to_user(buf);
                    break;
               case OWN_MONSTER:
                    /* carried by an active monster */
                    sprintf(buf,"Item %s Monster %lu (%s)",cur->itemname,
                            cur->monnum,cur->monname);
                    send_line_to_user(buf);
                    break;
               }
          }
     }
     prf("\r");
     tell_user(usrnum);
     /* free the list */
     while (head != NULL) {
          prev=head;
          head=head->next;
          galfree(prev);
     }
}

/*
Sysop debugging aid: lists every item of WCCITEMS, number, type and name,
one line each, both to the player and to the debug file nrddebug.out
(write_debug_file()).  The "Just before/after dfaRstBlk()" lines are
trace output the author left in.

(sic) The format "%d: ..." is given the item number as a long.  printf
takes only its low 16 bits for %d, and the high 16 bits then become part
of the far pointer that %-11.11s reads, so the type and name columns come
out wrong.  Only the sysop sees it.
*/
void EXPORT
display_list_of_all_items(void)    /* sysop: list all item records         */
{
     unsigned long last;           /* highest item number in WCCITEMS      */
     unsigned long i;              /* item number being shown              */
     struct item *itm;             /* that item, NULL if there is none     */
     char buf[200];                /* line for the debug file              */

     write_debug_file("starting display_list_of_all_items(VOID)\n");
#ifdef GCWINNT
     dfaSetBlk(itembb);
#else
     setbtv(itembb);
#endif
     last=get_last_item_number();
     for (i=1L ; i <= last ; i++) {
          itm=get_item_data(i);
          if (itm != NULL) {
               sprintf(buf,"%d: %-11.11s - %s\n",i,itemtypes[itm->type],
                       itm->name);
               write_debug_file(buf);
               prf("%d: %-11.11s - %s\r",i,itemtypes[itm->type],itm->name);
               tell_user(usrnum);
               clrprf();
          }
     }
     write_debug_file("Just before dfaRstBlk();\n");
     prf("Just before dfaRstBlk();\r");
     tell_user(usrnum);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     write_debug_file("Just after dfaRstBlk();\n");
     prf("Just after dfaRstBlk();\r");
     tell_user(usrnum);
}

/*
Sysop debugging aid: lists the active (spawned) monsters, starting at
active monster number first and showing at most max of them.  Each line
gives the number, the name, the room and map it is in, and the name of
the player it follows.  The total line starts with "At least" when the
list stopped at max.
*/
void EXPORT
#ifdef GCWINNT
display_list_of_all_active_monsters(  /* sysop: list active monsters          */
unsigned first,                    /*   first active monster number        */
unsigned max)                      /*   most monsters to show              */
#else
display_list_of_all_active_monst(  /* sysop: list active monsters          */
unsigned first,                    /*   first active monster number        */
unsigned max)                      /*   most monsters to show              */
#endif
{
     struct actmon *mon;           /* monster being shown                  */
     unsigned i;                   /* its active monster number            */
     unsigned cnt;                 /* monsters shown so far                */
     unsigned long last;           /* highest active monster number        */

     cnt=0;
     last=get_last_active_monster_number();
     for (i=first ; cnt < max && i <= last ; i++) {
          mon=get_monster_data(i);
          if (mon != NULL) {
               cnt++;
               prf("%5d) %s [%s/%s] {%s}\r",i,mon->name,spr("%lu",mon->room),
                   spr("%lu",mon->map),mon->following);
               tell_user(usrnum);
          }
     }
     if (cnt >= max) {
          prf("At least ");
     }
     prf("%d Active Monsters in the game.\r",cnt);
     tell_user(usrnum);
}

/*
Sysop debugging aid: lists every known-monster record of WCCKNMSR with
its number, name, level and generation index.
*/
void EXPORT
#ifdef GCWINNT
display_list_of_all_known_monsters(void) /* sysop: list known monsters       */
#else
display_list_of_all_known_monste(void) /* sysop: list known monsters       */
#endif
{
     struct monster *kmon;         /* monster being shown                  */
     unsigned long i;              /* its known-monster number             */
     unsigned long last;           /* highest known-monster number         */

     last=get_last_known_monster_number();
     for (i=1L ; i <= last ; i++) {
          kmon=get_known_monster_data(i);
          if (kmon != NULL) {
               /* only the low 16 bits of the level are passed (for %d) */
               prf("%6.6s %30.30s - Lvl %d Gen# %d\r",spr("%lu",kmon->number),
                   kmon->name,(int)kmon->level,kmon->genindex);
               tell_user(usrnum);
          }
     }
}

/*
Sysop debugging aid: lists the name of every spell in WCCSPELS.
*/
void EXPORT
display_list_of_all_spells(void)   /* sysop: list all spell names          */
{
     struct spell *spl;            /* spell being shown                    */
     unsigned i;                   /* its number                           */
     unsigned last;                /* highest spell number                 */

     last=get_last_spell_number();
     for (i=1 ; i <= last ; i++) {
          spl=get_spell_data(i);
          if (spl != NULL) {
               prf("%s\r",spl->name);
               tell_user(usrnum);
          }
     }
}

/*
Is a secret exit of a room visible right now?  Used by visible_exit()
below.  Three kinds of exit count:
  * a Hidden exit that a search has revealed (EXF_VISSEARCHED) or that
    is visible but blocked (EXF_VISBLOCKED);
  * a Trap exit whose second parameter is not 2 *(inferred: 2 marks a
    trap that stays hidden)*;
  * a Timed exit whose third parameter is 0 *(inferred: the timer is not
    running, so the exit is open)*.
Returns 1 for a visible exit, 0 otherwise.
*/
char EXPORT
secret_visible_exit(               /* is a secret exit visible now?        */
struct room *room,                 /*   the room                           */
int exitnum)                       /*   exit (direction) number, DIR_      */
{
#ifdef GCWINNT
     if (room->exittypes[exitnum] == EXIT_HIDDEN
     && ((room->exitpar1s[exitnum]&EXF_VISSEARCHED)
     || (room->exitpar1s[exitnum]&EXF_VISBLOCKED))) {
          return(1);
     }
     if (room->exittypes[exitnum] == EXIT_TRAP
     && room->exitpar2s[exitnum] != 2) {
          return(1);
     }
     if (room->exittypes[exitnum] == EXIT_TIMED
     && room->exitpar3s[exitnum] == 0L) {
#else
     if ((room->exittypes[exitnum] == EXIT_HIDDEN
       && ((room->exitpar1s[exitnum]&EXF_VISSEARCHED)
        || (room->exitpar1s[exitnum]&EXF_VISBLOCKED)))
      || (room->exittypes[exitnum] == EXIT_TRAP
       && room->exitpar2s[exitnum] != 2)
      || (room->exittypes[exitnum] == EXIT_TIMED
       && room->exitpar3s[exitnum] == 0L)) {
#endif
          return(1);
     }
     return(0);
}

/*
Does the room show this exit among its "Obvious exits"?  An exit that
the function secret_visible_exit() reports as visible always counts.
Otherwise the exit must lead somewhere and must not be one of the kinds
a player cannot see: Trap, Remote Action, Hidden, Timed or Text exits.
Returns 1 or 0.  Used by display_visible_exits() below.
*/
char EXPORT
visible_exit(                      /* is this exit shown to players?       */
struct room *room,                 /*   the room                           */
int exitnum)                       /*   exit (direction) number, DIR_      */
{
     if (secret_visible_exit(room,exitnum)) {
          return(1);
     }
     return(room != NULL && room->exits[exitnum] != 0L
         && room->exittypes[exitnum] != EXIT_TRAP
         && room->exittypes[exitnum] != EXIT_REMOTE
         && room->exittypes[exitnum] != EXIT_HIDDEN
         && room->exittypes[exitnum] != EXIT_TIMED
         && room->exittypes[exitnum] != EXIT_TEXT);
}

/*
Shows the "Obvious exits:" line of a room to a player, e.g. "Obvious
exits: north, closed door south, up".  Called by the room display
(display_room_desc()) and by handle_commands() in LJNCMDS (the EXITS
command *(inferred)*).

room may be NULL: the player's current room is then loaded.  Each exit
that visible_exit() accepts is listed in direction order, separated by
", ".  Most are shown by their direction name (dirnames[]); some kinds
get their own wording:
  * a Hidden exit that has been found: the exit's WCCMSG message (its
    first text, with the direction filled in) when exitpar4s names one,
    otherwise "secret passage <direction>";
  * a Door exit, and a Key exit (a locked door): "closed door" or "open
    door"; a Gate exit: "closed gate" or "open gate"; for up and down all
    three are a "trap door".
A Door or Gate exit is closed while its first parameter is not 0, a Key
exit while its second parameter is not 0 *(inferred from the strings)*.
"NONE!!!" is shown when no exit is visible.  The line goes out with a
call of tell_user() only when send is set; otherwise the caller sends it
with more text.

The ten directions are written out one after the other, as in the
original.  The wording differs slightly between them ("Secret passage
north" with a capital S, "secret passage East").  Returns nothing.
*/
void EXPORT
display_visible_exits(             /* show the room's obvious exits        */
int usernum,                       /*   player's channel                   */
struct room *room,                 /*   room, NULL for the player's own    */
char send)                         /*   send the line now                  */
{
     int cnt;                      /* exits listed so far                  */
     char **dirs;                  /* direction names, dirnames[]          */
     struct player *plr;           /* the player looking                   */
     struct mudmsg *msg;           /* message of a found hidden exit       */

     cnt=0;
     plr=get_player(usernum);
     if (plr != NULL) {
          dirs=dirnames;
          if (room == NULL) {
               room=get_room_data(plr->room,plr->map);
          }
          if (room != NULL) {
               /* the label, in the colour of the player's palette */
               prf(clrtbl[COL_EXITS][plr->palette]);
               prf("Obvious exits: ");
               /* north */
               if (visible_exit(room,DIR_NORTH)) {
                    cnt++;
                    switch (room->exittypes[DIR_NORTH]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_NORTH] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_NORTH]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"north");
                         }
                         else {
                              prf("Secret passage north");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_NORTH] != 0L) {
                              prf("closed door north");
                         }
                         else {
                              prf("open door north");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_NORTH] != 0L) {
                              prf("closed gate north");
                         }
                         else {
                              prf("open gate north");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_NORTH] != 0) {
                              prf("closed door north");
                         }
                         else {
                              prf("open door north");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_NORTH]);
                         break;
                    }
               }
               /* south */
               if (visible_exit(room,DIR_SOUTH)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_SOUTH]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_SOUTH] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_SOUTH]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"south");
                         }
                         else {
                              prf("secret passage south");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_SOUTH] != 0L) {
                              prf("closed door south");
                         }
                         else {
                              prf("open door south");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_SOUTH] != 0L) {
                              prf("closed gate south");
                         }
                         else {
                              prf("open gate south");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_SOUTH] != 0) {
                              prf("closed door south");
                         }
                         else {
                              prf("open door south");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_SOUTH]);
                         break;
                    }
               }
               /* east */
               if (visible_exit(room,DIR_EAST)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_EAST]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_EAST] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_EAST]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"east");
                         }
                         else {
                              prf("secret passage East");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_EAST] != 0L) {
                              prf("closed door east");
                         }
                         else {
                              prf("open door east");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_EAST] != 0L) {
                              prf("closed gate east");
                         }
                         else {
                              prf("open gate east");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_EAST] != 0) {
                              prf("closed door east");
                         }
                         else {
                              prf("open door east");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_EAST]);
                         break;
                    }
               }
               /* west */
               if (visible_exit(room,DIR_WEST)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_WEST]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_WEST] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_WEST]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"west");
                         }
                         else {
                              prf("secret passage west");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_WEST] != 0L) {
                              prf("closed door west");
                         }
                         else {
                              prf("open door west");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_WEST] != 0L) {
                              prf("closed gate west");
                         }
                         else {
                              prf("open gate west");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_WEST] != 0) {
                              prf("closed door west");
                         }
                         else {
                              prf("open door west");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_WEST]);
                         break;
                    }
               }
               /* northeast */
               if (visible_exit(room,DIR_NE)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_NE]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_NE] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_NE]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"northeast");
                         }
                         else {
                              prf("secret passage northeast");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_NE] != 0L) {
                              prf("closed door northeast");
                         }
                         else {
                              prf("open door northeast");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_NE] != 0L) {
                              prf("closed gate northeast");
                         }
                         else {
                              prf("open gate northeast");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_NE] != 0) {
                              prf("closed door northeast");
                         }
                         else {
                              prf("open door northeast");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_NE]);
                         break;
                    }
               }
               /* northwest */
               if (visible_exit(room,DIR_NW)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_NW]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_NW] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_NW]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"northwest");
                         }
                         else {
                              prf("secret passage northwest");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_NW] != 0L) {
                              prf("closed door northwest");
                         }
                         else {
                              prf("open door northwest");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_NW] != 0L) {
                              prf("closed gate northwest");
                         }
                         else {
                              prf("open gate northwest");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_NW] != 0) {
                              prf("closed door northwest");
                         }
                         else {
                              prf("open door northwest");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_NW]);
                         break;
                    }
               }
               /* southeast */
               if (visible_exit(room,DIR_SE)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_SE]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_SE] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_SE]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"southeast");
                         }
                         else {
                              prf("secret passage southeast");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_SE] != 0L) {
                              prf("closed door southeast");
                         }
                         else {
                              prf("open door southeast");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_SE] != 0L) {
                              prf("closed gate southeast");
                         }
                         else {
                              prf("open gate southeast");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_SE] != 0) {
                              prf("closed door southeast");
                         }
                         else {
                              prf("open door southeast");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_SE]);
                         break;
                    }
               }
               /* southwest */
               if (visible_exit(room,DIR_SW)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_SW]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_SW] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_SW]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"southwest");
                         }
                         else {
                              prf("secret passage southwest");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_SW] != 0L) {
                              prf("closed door southwest");
                         }
                         else {
                              prf("open door southwest");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_SW] != 0L) {
                              prf("closed gate southwest");
                         }
                         else {
                              prf("open gate southwest");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_SW] != 0) {
                              prf("closed door southwest");
                         }
                         else {
                              prf("open door southwest");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_SW]);
                         break;
                    }
               }
               /* up: doors, gates and locked doors are all trap doors */
               if (visible_exit(room,DIR_UP)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_UP]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_UP] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_UP]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"above");
                         }
                         else {
                              prf("secret passage above");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_UP] != 0L) {
                              prf("closed trap door above");
                         }
                         else {
                              prf("open trap door above");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_UP] != 0L) {
                              prf("closed trap door above");
                         }
                         else {
                              prf("open trap door above");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_UP] != 0) {
                              prf("closed trap door above");
                         }
                         else {
                              prf("open trap door above");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_UP]);
                         break;
                    }
               }
               /* down: likewise */
               if (visible_exit(room,DIR_DOWN)) {
                    if (cnt > 0) {
                         prf(", ");
                    }
                    cnt++;
                    switch (room->exittypes[DIR_DOWN]) {
                    case EXIT_HIDDEN:
                         /* a found hidden exit: its own message, if any */
                         msg=NULL;
                         if (room->exitpar4s[DIR_DOWN] != 0L) {
                              msg=get_message_data(room->exitpar4s[DIR_DOWN]);
                         }
                         if (msg != NULL) {
                              prf(msg->msgs[0],"below");
                         }
                         else {
                              prf("secret passage below");
                         }
                         break;
                    case EXIT_DOOR:
                         /* a door: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_DOWN] != 0L) {
                              prf("closed trap door below");
                         }
                         else {
                              prf("open trap door below");
                         }
                         break;
                    case EXIT_GATE:
                         /* a gate: closed while exitpar1s is set */
                         if (room->exitpar1s[DIR_DOWN] != 0L) {
                              prf("closed trap door below");
                         }
                         else {
                              prf("open trap door below");
                         }
                         break;
                    case EXIT_KEY:
                         /* a locked door: closed while exitpar2s is set */
                         if (room->exitpar2s[DIR_DOWN] != 0) {
                              prf("closed trap door below");
                         }
                         else {
                              prf("open trap door below");
                         }
                         break;
                    default:
                         /* any other kind: just the direction's name */
                         prf(dirs[DIR_DOWN]);
                         break;
                    }
               }
               /* end the line */
               if (cnt == 0) {
                    prf("NONE!!!\r");
               }
               else {
                    prf("\r");
               }
               if (send) {
                    tell_user(usernum);
               }
          }
     }
}

/*
Shows a player what is lying in a room: "You notice 12 gold crowns, 2
torches, a sword here."  Coins come first (the room's runic coins under
the sysop's own currency name, then platinum, gold, silver and copper),
then the items, with copies of the same item counted together.

With search set the function looks at the room's hidden coins and
hidden items instead.  Hidden coins are always listed; each hidden item
that can be picked up is found only on a roll of 1-100 below the
player's perception less 10.  A found item's slot is marked in the
room's foundmask (so that the player can now take it, inferred), the
player is flagged ST_SEARCHED and the room's count of searchers goes
up.  After the list it also tries to spot players hiding in the room,
and when nothing at all turned up it says "Your search revealed
nothing."

It has two callers.  The SEARCH command, cmd_search (19:4642), passes rm
NULL, send 1 and search 1.  display_room_desc() passes the room it is
showing, send 1 and search 0, which lists the coins and items lying in
the open (hidden ones are not touched).

rm may be NULL, in which case the player's current room is used.  When
send is set the text is sent to the player at once (tell_user());
otherwise it stays in the prf() buffer for the caller.  The output is
word-wrapped at 79 columns while it is built.

The tally of distinct items is kept in the shared record buffer recbuf,
laid out as a struct itemtally (item numbers, then their copy counts).  An
item number of 0 in the room means an empty slot; a slot whose item no
longer exists in WCCITEMS is cleared and the room marked as changed.
*/
void EXPORT
display_items_in_room(             /* list the coins and items in a room   */
int usernum,                       /*   player who looks or searches       */
struct room *rm,                   /*   room shown, NULL = player's room   */
char send,                         /*   1 = send the text at once          */
char search)                       /*   1 = SEARCH: show hidden things     */
{
     int i,j;
     char found,coins;
     int cnt;
     struct item *itm;
     struct player *plr;
     struct itemtally *list;
     int slot;

     cnt=0;
     list=(struct itemtally *)recbuf;

     /* start with an empty tally */
     for (i=0 ; i < NROOMITEMS ; i++) {
          list->itemnums[i]=0L;
          list->counts[i]=0;
     }
     plr=get_player(usernum);
     if (plr != NULL) {
          /* no room given: use the room the player stands in */
          if (rm == NULL) {
               rm=get_room_data(plr->room,plr->map);
          }
          if (rm != NULL) {
               prf(ANSI_CYAN);
               btutsw(usernum,WRAPCOLS);           /* word-wrap the output */
               prf("You notice ");
               if (search) {
                    /*
                    SEARCH: the hidden coins first.  Each kind lying here
                    is listed with its amount, separated by commas.  The
                    runic coins use the sysop's name for them (usrcurnm),
                    the others the singular or plural coin name.
                    */
                    /* hidden runic coins (the sysop's currency name) */
                    if (rm->hidrunic > 0) {
                         prf("%s %s",spr("%lu",rm->hidrunic),usrcurnm);
                         cnt++;
                    }
                    /* hidden platinum pieces */
                    if (rm->hidplatinum > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->hidplatinum),
                             proper_currency_name(rm->hidplatinum,
                                                  CUR_PLATINUM));
                         cnt++;
                    }
                    /* hidden gold crowns */
                    if (rm->hidgold > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->hidgold),
                             proper_currency_name(rm->hidgold,CUR_GOLD));
                         cnt++;
                    }
                    /* hidden silver nobles */
                    if (rm->hidsilver > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->hidsilver),
                             proper_currency_name(rm->hidsilver,CUR_SILVER));
                         cnt++;
                    }
                    /* hidden copper farthings */
                    if (rm->hidcopper > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->hidcopper),
                             proper_currency_name(rm->hidcopper,CUR_COPPER));
                         cnt++;
                    }

                    /* remember how many coin kinds were listed */
                    coins=cnt;
                    cnt=0;

                    /*
                    Then the hidden items: roll for each one and add the
                    ones found to the tally.
                    */
                    for (i=0 ; i < NHIDITEMS ; i++) {
                         /* an empty hidden slot */
                         if (rm->hiditems[i] == 0) {
                              continue;
                         }
                         itm=get_item_data(rm->hiditems[i]);
                         if (itm != NULL) {
                              /*
                              Only items that can be picked up can be found,
                              and only on a roll of 1-100 below the player's
                              perception less 10.
                              */
                              if (itm->gettable != 0
                               && genrdn(1,100) < plr->perception-10) {
                                   found=0;
                                   slot=0;
                                   rm->changed=1;

                                   /*
                                   Mark this hidden slot as found (bit i of
                                   foundmask), so that the item can now be
                                   seen and picked up (inferred).
                                   */
                                   switch (i) {
                                   case 0:
                                        rm->foundmask|=0x0001;
                                        break;
                                   case 1:
                                        rm->foundmask|=0x0002;
                                        break;
                                   case 2:
                                        rm->foundmask|=0x0004;
                                        break;
                                   case 3:
                                        rm->foundmask|=0x0008;
                                        break;
                                   case 4:
                                        rm->foundmask|=0x0010;
                                        break;
                                   case 5:
                                        rm->foundmask|=0x0020;
                                        break;
                                   case 6:
                                        rm->foundmask|=0x0040;
                                        break;
                                   case 7:
                                        rm->foundmask|=0x0080;
                                        break;
                                   case 8:
                                        rm->foundmask|=0x0100;
                                        break;
                                   case 9:
                                        rm->foundmask|=0x0200;
                                        break;
                                   case 10:
                                        rm->foundmask|=0x0400;
                                        break;
                                   case 11:
                                        rm->foundmask|=0x0800;
                                        break;
                                   case 12:
                                        rm->foundmask|=0x1000;
                                        break;
                                   case 13:
                                        rm->foundmask|=0x2000;
                                        break;
                                   case 14:
                                        rm->foundmask|=0x4000;
                                        break;
                                   default:
                                        break;
                                   }

                                   /* the player found something here */
                                   plr->status|=ST_SEARCHED;
                                   rm->searchers++;

                                   /*
                                   Add it to the tally: count it with the
                                   same item if that is already there (with
                                   the slot's extra copies), else remember
                                   a free entry for it.
                                   */
                                   for (j=0 ; j < NHIDITEMS ; j++) {
                                        if (list->itemnums[j] == itm->number) {
                                             list->counts[j]++;
                                             list->counts[j]+=rm->hidcounts[i];
                                             found=1;
                                        }
                                        else if (list->itemnums[j] == 0) {
                                             slot=j;
                                        }
                                   }
                                   cnt++;

                                   /* a new item: enter it in the free entry */
                                   if (!found) {
                                        list->itemnums[slot]=itm->number;
                                        list->counts[slot]=1;
                                        list->counts[slot]+=rm->hidcounts[i];
                                   }
                              }
                         }
                         else {
                              /*
                              The item no longer exists in WCCITEMS: clear
                              the slot and have the room record saved.
                              */
                              rm->changed=1;
                              rm->hiditems[i]=0;
                              rm->hidcounts[i]=0;
                         }
                    }

                    /* a comma between the coins and the items */
                    if (coins != 0 && cnt != 0) {
                         prf(", ");
                    }

                    /*
                    List the items found, "2 rope, torch": a comma before
                    each but the first, and the number of copies when
                    there is more than one.
                    */
                    cnt=0;
                    for (j=0 ; j < NHIDITEMS ; j++) {
                         if (list->itemnums[j] != 0) {
                              itm=get_item_data(list->itemnums[j]);
                              if (cnt > 0) {
                                   prf(", ");
                              }
                              cnt++;
                              if (list->counts[j] > 1) {
                                   prf("%d ",list->counts[j]);
                              }
                              if (itm != NULL) {
                                   prf("%s",itm->name);
                              }
                         }
                    }
               }
               else {
                    /*
                    No search (the room display, display_room_desc()):
                    the coins lying in the open, listed the same way as
                    the hidden ones.
                    */
                    /* runic coins (the sysop's currency name) */
                    if (rm->runic > 0) {
                         prf("%s %s",spr("%lu",rm->runic),usrcurnm);
                         cnt++;
                    }
                    /* platinum pieces */
                    if (rm->platinum > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->platinum),
                             proper_currency_name(rm->platinum,CUR_PLATINUM));
                         cnt++;
                    }
                    /* gold crowns */
                    if (rm->gold > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->gold),
                             proper_currency_name(rm->gold,CUR_GOLD));
                         cnt++;
                    }
                    /* silver nobles */
                    if (rm->silver > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->silver),
                             proper_currency_name(rm->silver,CUR_SILVER));
                         cnt++;
                    }
                    /* copper farthings */
                    if (rm->copper > 0) {
                         if (cnt != 0) {
                              prf(", ");
                         }
                         prf("%s %s",spr("%lu",rm->copper),
                             proper_currency_name(rm->copper,CUR_COPPER));
                         cnt++;
                    }

                    /* remember how many coin kinds were listed */
                    coins=cnt;
                    cnt=0;

                    /* tally the visible items, copies counted together */
                    for (i=0 ; i < NROOMITEMS ; i++) {
                         /* an empty item slot */
                         if (rm->items[i] == 0) {
                              continue;
                         }
                         itm=get_item_data(rm->items[i]);
                         if (itm != NULL) {
                              /*
                              Count it with the same item if that is already
                              in the tally, else remember a free entry.
                              */
                              found=0;
                              slot=0;
                              for (j=0 ; j < NROOMITEMS ; j++) {
                                   if (list->itemnums[j] == itm->number) {
                                        list->counts[j]++;
                                        list->counts[j]+=rm->itemcounts[i];
                                        found=1;
                                   }
                                   else if (list->itemnums[j] == 0) {
                                        slot=j;
                                   }
                              }
                              cnt++;

                              /* a new item: enter it in the free entry */
                              if (!found) {
                                   list->itemnums[slot]=itm->number;
                                   list->counts[slot]=1;
                                   list->counts[slot]+=rm->itemcounts[i];
                              }
                         }
                         else {
                              /*
                              The item no longer exists in WCCITEMS: clear
                              the slot and have the room record saved.
                              */
                              rm->changed=1;
                              rm->items[i]=0;
                              rm->itemcounts[i]=0;
                         }
                    }

                    /* a comma between the coins and the items */
                    if (coins != 0 && cnt != 0) {
                         prf(", ");
                    }

                    /*
                    List the items.  Here cnt adds up the copies, not the
                    entries; afterwards it is only compared with 0.
                    */
                    cnt=0;
                    for (j=0 ; j < NROOMITEMS ; j++) {
                         if (list->itemnums[j] != 0) {
                              itm=get_item_data(list->itemnums[j]);
                              if (cnt > 0) {
                                   prf(", ");
                              }
                              cnt+=list->counts[j];
                              if (list->counts[j] > 1) {
                                   prf("%d ",list->counts[j]);
                              }
                              if (itm != NULL) {
                                   prf("%s",itm->name);
                              }
                         }
                    }
               }

               /* anything listed at all (coins or items)? */
               cnt+=coins;
               if (cnt >= 1) {
                    prf(" here.\r");
                    if (search) {
                         display_users_hidden_in_room(usernum,plr);
                    }
               }
               else if (cnt == 0 && search) {
                    /*
                    Nothing on the floor: drop the "You notice" text and
                    look for hidden players instead.  Say so if there
                    were none either.
                    */
                    clrprf();
                    if (!display_users_hidden_in_room(usernum,plr)) {
                         prf(ANSI_CYAN);
                         prf("Your search revealed nothing.\r");
                    }
               }
               else if (cnt == 0) {
                    /* no search and nothing here: show nothing at all */
                    clrprf();
               }
               if (send) {
                    tell_user(usernum);
               }
               btutsw(usernum,0);                   /* back to no wrapping */
          }
     }
}

/*
Tells the players in the rooms next to a room that someone has entered it
("You hear movement to the north.").  Called when a player moves
(move_user) and when a monster is generated in or moves into a room
(generate_monster, move_monster).

For every exit of the room except the one the newcomer came through, and
only for exits of a type that sound passes (normal exits, item and toll
exits, doors, traps and gates), everyone in the room at the other end is
told, from the direction that leads back here (revdir[]).  Exits that
are hidden, locked by a key or a spell, map changes and the like carry no
sound.
*/
void EXPORT
display_entry_movement(            /* tell neighbours of noise in a room   */
long exitnum,                      /*   exit the newcomer came in by       */
unsigned long roomnum,             /*   room that was entered              */
unsigned long mapnum)              /*   its map                            */
{
     struct room *rm;
     int i;

     rm=get_room_data(roomnum,mapnum);
     if (rm != NULL) {
          /* look along every exit of the room */
          for (i=0 ; i < NDIRS ; i++) {
               /* skip the way the newcomer came and exits that lead nowhere */
               if (i != exitnum && rm->exits[i] != 0) {
                    switch (rm->exittypes[i]) {
                    case EXIT_NORMAL:
                    case EXIT_ITEM:
                    case EXIT_TOLL:
                    case EXIT_DOOR:
                    case EXIT_TRAP:
                    case EXIT_GATE:
                         /*
                         The listeners hear it from the direction of
                         their own exit back to this room.
                         */
                         prf(ANSI_CLRLINE ANSI_MAGENTA);
                         if (revdir[i] == DIR_UP) {
                              prf("You hear movement above you!\r");
                         }
                         else if (revdir[i] == DIR_DOWN) {
                              prf("You hear movement below you!\r");
                         }
                         else {
                              prf("You hear movement to the %s.\r",
                                  dirnames[revdir[i]]);
                         }

                         /*
                         Send it to everyone in the room at the other end
                         (same map), blind players included, each followed
                         by his prompt.
                         */
                         tell_room(mapnum,rm->exits[i],-1,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         break;
                    default:
                         /* other exit types carry no sound */
                         break;
                    }
               }
          }
     }
}

/*
Meant to tell sneaking players in the neighbouring rooms that they hear
someone move.  display_room_desc() calls it when it is given an exit
number (fromexit not -1), but it can never print anything: the sneaking
test is written !vplr->status&ST_SNEAKING, which C reads as
(!vplr->status)&ST_SNEAKING, and that is always 0 (sic).  Even if it
printed, it only builds text with prf(); the buffer would be sent by
display_room_desc() afterwards.  Kept as the original wrote it.

For each exit except exitnum whose type carries sound (as in
display_entry_movement), it walks all players in the game and picks those
standing in the room at the other end of the exit, not hidden.
*/
void EXPORT
display_movement(                  /* unused: noise to neighbouring rooms  */
struct player *plr,                /*   player who moves                   */
struct room *rm,                   /*   room he moves in                   */
int exitnum)                       /*   exit he leaves by                  */
{
     int i,unum;
     struct player *vplr;

     if (plr != NULL && rm != NULL) {
          /* look along every exit of the room */
          for (i=0 ; i < NDIRS ; i++) {
               /* skip the exit he leaves by and exits that lead nowhere */
               if (i != exitnum && rm->exits[i] != 0) {
                    /* only exits that sound passes, as above */
                    switch (rm->exittypes[i]) {
                    case EXIT_NORMAL:
                    case EXIT_ITEM:
                    case EXIT_TOLL:
                    case EXIT_DOOR:
                    case EXIT_TRAP:
                    case EXIT_GATE:
                         /* everyone in the game standing beyond this exit */
                         for (unum=0 ; unum < nterms ; unum++) {
                              if (!user_is_in_game(unum)) {
                                   continue;
                              }
                              vplr=get_player(unum);

                              /*
                              In the room at the other end, not hidden, and
                              (meant:) sneaking.  The last test is always
                              false, see above (sic).
                              */
                              if (vplr != NULL
                               && vplr->room == rm->exits[i]
                               && vplr->map == rm->mapnum
                               && !vplr->hidden
                               && !vplr->status&ST_SNEAKING) {
                                   /* never reached: where it came from */
                                   prf(ANSI_FGMAGENTA);
                                   if (i == DIR_UP) {
                                        prf("You hear movement above you!\r");
                                   }
                                   else if (i == DIR_DOWN) {
                                        prf("You hear movement below you!\r");
                                   }
                                   else {
                                        prf("You hear movement to the %s.\r",
                                            dirnames[i]);
                                   }
                              }
                         }
                         break;
                    default:
                         /* other exit types carry no sound */
                         break;
                    }
               }
          }
     }
}

/*
Lets a player spot the players hiding in his room (cmd_search through
display_items_in_room).  Every other player in the game who stands in the
same room and is hidden is spotted when the searcher has See Hidden
(ST_SEEHIDDEN), or else on a roll of 0-100 below his perception.  A
spotted player stops hiding and sneaking and is marked ST_SPOTTED for
this round.  The names are listed in one line, "You see Bob, Ann hiding
in the shadows."  The text is only built with prf(); the caller sends it.
Returns the number of players spotted (0 when plr is NULL).
*/
int EXPORT
display_users_hidden_in_room(      /* spot hidden players in the room      */
int usernum,                       /*   searching player's user number     */
struct player *plr)                /*   his record                         */
{
     int cnt,unum;
     struct player *vplr;

     cnt=0;
     if (plr != NULL) {
          for (unum=0 ; unum < nterms ; unum++) {
               /* every other player in the game ... */
               if (user_is_in_game(unum) && unum != usernum) {
                    vplr=get_player(unum);

                    /* ... in the same room and hiding */
                    if (vplr != NULL && vplr->room == plr->room
                     && vplr->map == plr->map && vplr->hidden) {
                         if ((plr->status&ST_SEEHIDDEN)
                          || genrdn(0,100) < plr->perception) {
                              /* spotted: out of hiding and sneaking */
                              vplr->status|=ST_SPOTTED;
                              vplr->status&=~ST_SNEAKING;
                              vplr->hidden=0;
                              if (cnt == 0) {
                                   prf(ANSI_LTRED);
                                   prf("You see %s",vplr->firstname);
#ifdef GCWINNT
                                   cnt++;
#endif
                              }
                              else {
                                   prf(", %s",vplr->firstname);
#ifdef GCWINNT
                                   cnt++;
#endif
                              }
#ifndef GCWINNT
                              cnt++;
#endif
                         }
                    }
               }
          }
          if (cnt > 0) {
               prf(" hiding in the shadows.\r");
          }
     }
     return(cnt);
}

/*
Shows a player the room he is standing in: the room name (or the text
of a "FILE DESCRIPTION" file), a warning in a colliseum that is not
death-free at the moment, the long description when it is wanted, the
items on the floor, the other players and the monsters that are here
("Also here: ..."), the visible exits, and a line about the darkness.
Last it calls display_movement() for the exit the player came through
(which never prints anything, see there).

It is called by move_user() (LJNUTIL) after every move, by cmd_look()
(LJNCMDA) for LOOK without an argument, by ljngame_sttrou() (LJNGAME)
and by execute_input() (LJNPEND); the last two are the entry into the
game and after some commands *(inferred)*.  longdesc asks for the seven
description lines of the room as well; skipmove leaves out the call of
display_movement() (the darkness line is shown either way).  fromexit
is the exit the player came through, or -1 for none.  The fifth
argument is pushed by every caller but never read.  Returns nothing.

Side effects: a player standing in a room that cannot be loaded is sent
to the reincarnation room.  The room's monster list is repaired as it
is read: a monster that no longer exists, or that is also listed in the
room its own record names, is taken off this room's list (and logged);
a monster whose record names a room that does not list it has its
record corrected to this room.
*/
void EXPORT
display_room_desc(                 /* show a player the room he is in      */
int usernum,                       /*   channel of the player              */
char longdesc,                     /*   1 = also the long description      */
char skipmove,                     /*   1 = skip display_movement()        */
int fromexit,                      /*   exit he came through, -1 none      */
int unused)                        /*   pushed by the callers, never read  */
{
     long roomnum,mapnum;
     struct player *plr;
     struct room *rm;
     struct player *vplr;
     struct actmon *mon;
     char cnt;
     int i;
     int light;
     char *lightdesc;
     long monnum;
     char found;
     int j;
#ifdef GCWINNT
     rm=NULL;
     rm=NULL;
     rm=NULL;
     rm=NULL;
     rm=NULL;
#else

#endif
     plr=get_player(usernum);
     /* nothing has been listed after "Also here:" yet */
     cnt=0;
     if (plr == NULL) {
          return;
     }
     /* where the player is now */
     roomnum=plr->room;
     mapnum=plr->map;
     rm=get_room_data(roomnum,mapnum);
     /*
     The room cannot be loaded (deleted from the map file, for example;
     inferred).  Report it and move the player to the reincarnation
     room (reincroom) of map 1.  Nothing is shown this time.
     */
     if (rm == NULL) {
          internal_error(spr("Invalid room %d/%d",(int)roomnum,(int)mapnum),
               usernum);
          plr->map=1L;
          plr->room=reincroom;
          return;
     }
     /* start on a fresh line */
     prf(ANSI_CLRLINE);
     /* a sysop with SYSOP DEBUG on sees the room and map numbers too */
     if (uflags[usernum].debug) {
          prf("DBG: %s Map: %s\r",spr("%lu",rm->roomnum),
               spr("%lu",rm->mapnum));
     }
     /*
     A blind player, or one in a dark room he cannot see in, sees
     nothing more; can_see() tells him why ("You are blind!" and the
     like, inferred from its strings).  It also hands
     back the room's light level and, for a dark room, the word for
     the darkness (e.g. "pitch black", "very dark", seg35:21D6).
     */
     if (!can_see(usernum,plr,&light,&lightdesc)) {
          return;
     }
     /*
     can_see() may have loaded other rooms into the room cache, so make
     sure rm still holds this room (inferred from the reload).
     */
     if (rm->roomnum != roomnum || rm->mapnum != mapnum) {
          rm=get_room_data(roomnum,mapnum);
     }
     /* word-wrap the room text at 79 columns */
     btutsw(usernum,WRAPCOLS);
     /* the room name in light cyan */
     prf(ANSI_LTCYAN);
     /*
     A room whose first description line is "FILE DESCRIPTION" takes
     its text from a file: the second line names the file and the third
     is put in front of each line (see display_desc_from_file()).
     Otherwise the room name is shown on a line of its own.
     */
     if (sameas(rm->desc[0],"FILE DESCRIPTION") && rm->desc[1][0] != '\0') {
          display_desc_from_file(rm->desc[1],rm->desc[2],1);
          clrprf();
     }
     else {
          prf("%s\r",rm->name);
          tell_user(usernum);
     }
     /*
     A colliseum (arena practice room) is normally death-free.  When the
     sysop has switched that off (arenasafe is 0, SYSOP command), warn
     everyone who enters, in light red.
     */
     if (!arenasafe && rm->type == ROOM_COLLISEUM) {
          prf(ANSI_CLRLINE);
          prf(ANSI_LTRED);
          prf("NOTE: This room is *not* a death-free zone right now!\r");
          prf("Treat this room as you would any other combat zone.\r");
          prf(ANSI_LTCYAN);
          tell_user(usernum);
     }
     /* the seven description lines, when the caller asks for them */
     if (longdesc) {
#ifdef GCWINNT
          display_LONG_room_desc(rm);
#else
          display_long_room_desc(rm);
#endif
          tell_user(usernum);
     }
     /* the items lying here, sent at once (send=1) */
     display_items_in_room(usernum,rm,1,0);
     clrprf();
     btutsw(usernum,WRAPCOLS);
     /*
     The other players in the room.  A hidden player is listed only to
     someone with See Hidden, and then marked "(Hidden)".  A player who
     is evil enough to be shown with a star gets "*" after his name.
     The first name opens the "Also here: " line; the others follow
     after commas.
     */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && i != usernum) {
               vplr=get_player(i);
#ifdef GCWINNT
               if (vplr != NULL
                && vplr->room == roomnum && vplr->map == mapnum
                && !(vplr->hidden && !(plr->status&ST_SEEHIDDEN))) {
#else
               if (vplr != NULL
                && vplr->room == roomnum && vplr->map == mapnum
                && (vplr->hidden == 0 || (plr->status&ST_SEEHIDDEN))) {
#endif
                    if (cnt == 0) {
                         prf(clrtbl[COL_ALSOHERE][plr->palette]);
                         prf("Also here: ");
                         prf(clrtbl[COL_HERENAMES][plr->palette]);
#ifndef GCWINNT
                         /*
                         The star: shown when either player has already
                         been made evil against the other, or when the
                         other player has EVIL_OUTLAW (40) or more evil
                         points, and display_evil_star()
                         agrees.  (sic) The third %s tests whether the
                         other player is sneaking, but both outcomes
                         are the empty string, so nothing is shown.
                         */
#endif
                         prf("%s%s%s%s",vplr->firstname,
                              (already_evil(usernum,i)
                               || already_evil(i,usernum)
                               || vplr->evil >= EVIL_OUTLAW)
                                   ? (display_evil_star(i,usernum) ? "*" : "")
                                   : "",
                              (vplr->status&ST_SNEAKING) ? "" : "",
                              vplr->hidden ? "(Hidden)" : "");
#ifdef GCWINNT
                         cnt++;
#endif
                    }
                    else {
#ifndef GCWINNT
                         /* the same, after a comma */
#endif
                         prf(", %s%s%s%s",vplr->firstname,
                              (already_evil(usernum,i)
                               || already_evil(i,usernum)
                               || vplr->evil >= EVIL_OUTLAW)
                                   ? (display_evil_star(i,usernum) ? "*" : "")
                                   : "",
                              (vplr->status&ST_SNEAKING) ? "" : "",
                              vplr->hidden ? "(Hidden)" : "");
#ifdef GCWINNT
                         cnt++;
#endif
                    }
#ifndef GCWINNT
                    cnt++;
#endif
               }
          }
     }
     /*
     The monsters in the room, from the room's list of active monster
     numbers.  Each name is coloured by its alignment (see the switch
     below) and marked " (Charmed)" when it is charmed and follows this
     player.  The list is checked as it is read: entries for monsters
     that are gone, or that are recorded in another room, are repaired.
     */
     for (i=0 ; i < NROOMMONS ; i++) {
          monnum=rm->monsters[i];
          if (monnum != 0) {
               mon=get_monster_data(monnum);
               if (mon != NULL) {
                    if (mon->room != roomnum || mon->map != mapnum) {
                         /*
                         The monster's own record puts it in another
                         room.  Look at that room: is the monster
                         listed there as well?
                         */
                         found=0;
                         rm=get_room_data(mon->room,mon->map);
                         if (rm != NULL) {
                              for (j=0 ; j < NROOMMONS ; j++) {
                                   if (rm->monsters[j] == monnum) {
                                        found=1;
                                   }
                              }
                         }
                         /* back to the player's room in the cache */
                         rm=get_room_data(roomnum,mapnum);
                         if (!found) {
                              /*
                              No other room lists it, so it really is
                              here: correct the monster's own location.
                              */
                              mon->room=roomnum;
                              mon->map=mapnum;
                              mon->dirty=1;
                         }
                         else {
                              /*
                              It is listed in its own room too, so this
                              entry is stale.  Log it (not while a crash
                              recovery is running) and drop it from this
                              room's list.
                              */
                              if (!recovering) {
                                   internal_error(spr("monbadroom %lu "
                                      "(%lu - %s) is %lu:%lu vs. %lu:%lu (%d)",
                                        monnum,mon->knownnum,mon->name,
                                        mon->room,mon->map,roomnum,mapnum,
                                        roombuf),usernum);
                              }
                              rm->changed=1;
                              rm->monsters[i]=0;
                         }
                    }
                    else {
                         /*
                         The monster is here.  The first one opens the
                         "Also here: " line unless a player already did;
                         the others follow after commas.  (cnt is raised
                         twice for the first name; that does no harm, as
                         it is only ever tested against 0 and 1.)
                         */
                         cnt++;
                         if (cnt > 1) {
                              prf(clrtbl[COL_HERENAMES][plr->palette]);
                              prf(", ");
                         }
                         else {
                              prf(clrtbl[COL_ALSOHERE][plr->palette]);
                              prf("Also here: ");
                              cnt++;
                         }
                         /*
                         The colour of the name says how the monster
                         stands: good and neutral monsters in cyan;
                         lawful good ones in grey for a player with
                         fewer than 40 evil points (not yet an Outlaw);
                         lawful evil ones in grey for a player with 40
                         or more; all others in the player's colour for
                         names.
                         */
                         switch (mon->alignment) {
#ifdef GCWINNT
                         case ALIGN_EVIL:
                         case ALIGN_CHAOTICEVIL:
                         case ALIGN_NEUTRALEVIL:
#endif
                         default:
                              prf(clrtbl[COL_HERENAMES][plr->palette]);
                              break;
                         case ALIGN_GOOD:
                         case ALIGN_NEUTRAL:
                              prf(ANSI_CYAN);
                              break;
                         case ALIGN_LAWFULGOOD:
                              if (plr->evil < EVIL_OUTLAW) {
                                   prf(ANSI_GREY);
                              }
                              else {
                                   prf(clrtbl[COL_HERENAMES][plr->palette]);
                              }
                              break;
#ifndef GCWINNT
                         /*
                         The case labels inside the if below are what the
                         original compiled from: the evil, chaotic evil
                         and neutral evil monsters share the lawful evil
                         monster's "player under 40 evil points" branch.
                         (The jump table at 11:444C sends 1, 2 and 5 to
                         that code at 11:4265, and the lawful evil test
                         at 11:425A falls into it.)
                         */
#endif
                         case ALIGN_LAWFULEVIL:
                              if (plr->evil < EVIL_OUTLAW) {
#ifndef GCWINNT
                         case ALIGN_EVIL:
                         case ALIGN_CHAOTICEVIL:
                         case ALIGN_NEUTRALEVIL:
#endif
                                   prf(clrtbl[COL_HERENAMES][plr->palette]);
#ifndef GCWINNT
                                   break;
#endif
                              }
#ifdef GCWINNT
                              else {
                                   prf(ANSI_GREY);
                              }
#else
                              prf(ANSI_GREY);
#endif
                              break;
                         }
                         prf("%s",mon->name);
                         /* a charmed monster following this player */
                         if ((mon->flags&AMF_CHARMED)
                          && sameas(mon->following,plr->firstname)) {
                              prf(" (Charmed)");
                         }
                         prf(ANSI_RESET);
                    }
               }
               else {
                    /*
                    The monster no longer exists.  Log it (not during a
                    crash recovery) and drop it from the room's list.
                    (sic) The format has five %lu but is given four
                    longs and two ints, so its last two numbers are
                    roombuf and i run together, then whatever lies on
                    the stack after them.
                    */
                    if (!recovering) {
                         internal_error(spr("mongone %lu in %lu:%lu (%lu:%lu)",
                              monnum,roomnum,mapnum,roombuf,i),usernum);
                    }
                    rm->changed=1;
                    rm->monsters[i]=0;
               }
          }
     }
     /* close the "Also here:" line with a full stop and send it */
     if (cnt > 0) {
          prf(clrtbl[COL_ALSOHERE][plr->palette]);
          prf(".\r");
          prf(ANSI_RESET);
          tell_user(usernum);
          clrprf();
     }
     /* the visible exits; with send=0 they stay in the buffer (inferred) */
     display_visible_exits(usernum,rm,0);
     if (!skipmove) {
          /* a dark room: e.g. "The room is very dark" (in grey) */
          if (light < 0) {
               prf(ANSI_GREY);
               prf("The room is %s\r",lightdesc);
          }
          /* the noise from the exit he came by (never prints, see above) */
          if (fromexit != -1) {
               display_movement(plr,rm,fromexit);
          }
     }
     /* skipping the arrival line: still say how dark the room is */
     else if (light < 0) {
          prf(ANSI_GREY);
          prf("The room is %s\r",lightdesc);
     }
     tell_user(usernum);
     /* back to no wrapping (width 0) */
     btutsw(usernum,0);
}

/*
Shows the exchange rates between the five coin types, from the
sysop's options: how many platinum pieces make one runic coin, gold
crowns one platinum piece, silver nobles one gold crown and copper
farthings one silver noble.  The bank's description ends with it, and
the help text calls it too.  With usernum -1 the lines are only left in
the output buffer for the caller to send.
*/
void EXPORT
display_conversion_rates(          /* show the coin exchange rates         */
int usernum)                       /*   channel to send to, -1 = don't send*/
{
     prf(ANSI_CLRLINE ANSI_CYAN);
     prf("\rThe currency conversion rates are:\r");
     /* e.g. "10 platinum pieces == 1 runic coin" */
     prf("%d %s == 1 %s\r",platperrunic,currnames[CUR_PLATINUM],
          currname1[CUR_RUNIC]);
     prf("%d %s == 1 %s\r",goldperplat,currnames[CUR_GOLD],
          currname1[CUR_PLATINUM]);
     prf("%d %s == 1 %s\r",silvpergold,currnames[CUR_SILVER],
          currname1[CUR_GOLD]);
     prf("%d %s == 1 %s\r",copperpersilv,currnames[CUR_COPPER],
          currname1[CUR_SILVER]);
     if (usernum != -1) {
          tell_user(usernum);
     }
}

/*
Puts the long description of a room into the output buffer (for the
current user, usrnum): its seven description lines run together as one
paragraph, or the text of its "FILE DESCRIPTION" file.  In a shop room
the shop's own three-line description follows, and in a bank the coin
exchange rates.  display_room_desc() calls it for LOOK and for verbose
players, and sends the result.

A shop room whose shop record cannot be loaded is turned into a normal
room (and the cache slot marked changed so that the fix is saved).
*/
void EXPORT
#ifdef GCWINNT
display_LONG_room_desc(            /* show a room's long description       */
struct room *room)                 /*   the room                           */
#else
display_long_room_desc(            /* show a room's long description       */
struct room *room)                 /*   the room                           */
#endif
{
     char shown;
     struct shop *shp;

     /* 1 once a room line was shown, 2 once a shop line was shown */
     shown=0;
     if (room == NULL) {
          return;
     }
     /* word-wrap the paragraph at 79 columns */
     btutsw(usrnum,WRAPCOLS);
     prf(ANSI_CLRLINE);
     prf(ANSI_NORMAL);
     /*
     The room text comes from a file: line 2 names the file, line 3 is
     put in front of each of its lines (see display_desc_from_file()).
     */
     if (sameas(room->desc[0],"FILE DESCRIPTION")
      && room->desc[1][0] != '\0') {
          display_desc_from_file(room->desc[1],room->desc[2],0);
          clrprf();
     }
     else {
          /*
          Otherwise the seven lines are shown as one paragraph: indented
          by four spaces, each non-empty line stripped of its trailing
          blanks and followed by one space so that word wrap can join
          them.
          */
          prf("    ");
          if (room->desc[0][0] != '\0') {
               depad(room->desc[0]);
               prf("%s ",room->desc[0]);
               shown=1;
          }
          if (room->desc[1][0] != '\0') {
               depad(room->desc[1]);
               prf("%s ",room->desc[1]);
               shown=1;
          }
          if (room->desc[2][0] != '\0') {
               depad(room->desc[2]);
               prf("%s ",room->desc[2]);
               shown=1;
          }
          if (room->desc[3][0] != '\0') {
               depad(room->desc[3]);
               prf("%s ",room->desc[3]);
               shown=1;
          }
          if (room->desc[4][0] != '\0') {
               depad(room->desc[4]);
               prf("%s ",room->desc[4]);
               shown=1;
          }
          if (room->desc[5][0] != '\0') {
               depad(room->desc[5]);
               prf("%s ",room->desc[5]);
               shown=1;
          }
          if (room->desc[6][0] != '\0') {
               depad(room->desc[6]);
               prf("%s ",room->desc[6]);
               shown=1;
          }
          prf("\r");
     }
     /* a shop room: add the shop's own description */
     if (room->type == ROOM_SHOP) {
          shp=get_shop_data(room->shopnum);
          if (shp != NULL) {
               /* the shop text can come from a file in the same way */
               if (sameas(shp->desc[0],"FILE DESCRIPTION")
                && shp->desc[1][0] != '\0') {
                    display_desc_from_file(shp->desc[1],shp->desc[2],0);
               }
               else {
                    /* otherwise its three lines, as one paragraph */
                    if (shp->desc[0][0] != '\0') {
                         depad(shp->desc[0]);
                         prf("%s ",shp->desc[0]);
                         shown=2;
                    }
                    if (shp->desc[1][0] != '\0') {
                         depad(shp->desc[1]);
                         prf("%s ",shp->desc[1]);
                         shown=2;
                    }
                    if (shp->desc[2][0] != '\0') {
                         depad(shp->desc[2]);
                         prf("%s ",shp->desc[2]);
                         shown=2;
                    }
                    /* end the paragraph if the shop added to it */
                    if (shown == 2) {
                         prf("\r");
                    }
               }
               /* a bank also shows what the coins are worth */
               if (shp->type == SHOP_BANK) {
                    display_conversion_rates(-1);
               }
          }
          else {
               /*
               The shop is missing: make this a normal room so that the
               error is not met again.
               */
               room->changed=1;
               room->type=ROOM_NORMAL;
               room->shopnum=0;
          }
     }
}

#ifdef GCWINNT
/*
Describes another player to the player who looked at them.  It is the
LOOK {name} command's display for players (called by cmd_look() in
LJNCMDA at 19:163E and 19:1699).  The description is built from the
target's stats and looks:

  * hair colour, hair length and eye colour are chosen from fixed lists;
  * hit points (as a percentage of the maximum) give "unwounded" ..
    "critically wounded", or "mortally wounded" and possibly "bleeding
    heavily" for a character who is down;
  * strength, agility, health, charm, intellect and willpower are each
    turned into a phrase in steps of 10 points (below 30, 30-39, ... up
    to 160 and over; from 100 or 110 on the phrase stays the same).  A few of the charm and willpower
    phrases name the character with the right pronoun (him, her, his).

The heading shows the full name, " -- Immortal !" for an immortal and
the gang name.  A character with Shadow Stealth is only "A shadowy
figure"; one with Shadowform shows a WCCTEXT text block instead of the
normal description.  After the description come the descriptive
messages of spells cast on the character, anything an add-on module
wants to add, and the list of equipped items (readied light source,
worn items with their wear location, the weapon).  A worn item whose
record cannot be found is reported to the error log and taken off the
character.  The phrase buffers are this file's static variables.
The user number arrives as a long, but every function it is passed on
to takes an int, so only its low 16 bits are used.
*/
#else
/*
Describes another player to the player who looked at them.  It is the
LOOK {name} command's display for players (called by cmd_look() in
LJNCMDA at 19:163E and 19:1699).  The description is built from the
target's stats and looks:

  * hair colour, hair length and eye colour are chosen from fixed lists;
  * hit points (as a percentage of the maximum) give "unwounded" ..
    "critically wounded", or "mortally wounded" and possibly "bleeding
    heavily" for a character who is down;
  * strength, agility, health, charm, intellect and willpower are each
    turned into a phrase in steps of 10 points (below 30, 30-39, ... up
    to 100-109 or 100 and over).  A few of the charm and willpower
    phrases name the character with the right pronoun (him, her, his).

The heading shows the full name, " -- Immortal !" for an immortal and
the gang name.  A character with Shadow Stealth is only "A shadowy
figure"; one with Shadowform shows a WCCTEXT text block instead of the
normal description.  After the description come the descriptive
messages of spells cast on the character, anything an add-on module
wants to add, and the list of equipped items (readied light source,
worn items with their wear location, the weapon).  A worn item whose
record cannot be found is reported to the error log and taken off the
character.  The phrase buffers are this file's static variables.
The user number arrives as a long, but every function it is passed on
to takes an int, so only its low 16 bits are used.
*/
#endif
void EXPORT
display_user_desc(                 /* describe a player who is looked at   */
long usernum)                      /*   the player looked at (user number) */
{
     struct player *plr;           /* the player being described           */
     int cnt;                      /* number of equipped items listed      */
     int i;                        /* spell / inventory slot               */
     int j;                        /* worn-item slot                       */
     struct item *itm;             /* item being listed                    */
     struct spell *spl;            /* spell cast on the character          */
     struct mudmsg *msg;           /* that spell's descriptive message     */
     int val;                      /* ability value (text or message no.)  */
     char shown[NWORN];            /* worn slots already listed            */
     int pct;                      /* hit points as % of the maximum       */

     plr=get_player(usernum);
     cnt=0;
     if (plr == NULL) {
          return;
     }

     /*
     No worn slot has been listed yet.  (The compiler's loop optimisation
     turns this loop into a single block clear, 11:4922.)
     */
#ifdef GCWINNT
     for (i=0 ; i < NWORN ; i++) {
          shown[i]=0;
#else
     for (j=0 ; j < NWORN ; j++) {
          shown[j]=0;
#endif
     }

     /* hair colour (player.haircol, 0..9; anything else is black) */
     switch (plr->haircol) {
     case 0:
     default:
          strcpy(haircoldesc,"black");
          break;
     case 1:
          strcpy(haircoldesc,"white");
          break;
     case 2:
          strcpy(haircoldesc,"silver");
          break;
     case 3:
          strcpy(haircoldesc,"red");
          break;
     case 4:
          strcpy(haircoldesc,"brown");
          break;
     case 5:
          strcpy(haircoldesc,"dark brown");
          break;
     case 6:
          strcpy(haircoldesc,"blonde");
          break;
     case 7:
          strcpy(haircoldesc,"green");
          break;
     case 8:
          strcpy(haircoldesc,"blue");
          break;
     case 9:
          strcpy(haircoldesc,"grey");
          break;
     }

     /*
     Hair length (player.hairlen, 0..5).  A bald character has "no" hair,
     and then no hair colour either, so the sentence reads "no hair".
     */
     switch (plr->hairlen) {
     case 0:
     default:
          strcpy(hairlendesc,"no");
          strcpy(haircoldesc,"");
          break;
     case 1:
          strcpy(hairlendesc,"short ");
          break;
     case 2:
          strcpy(hairlendesc,"shoulder-length ");
          break;
     case 3:
          strcpy(hairlendesc,"long ");
          break;
     case 4:
          strcpy(hairlendesc,"waist-length ");
          break;
     case 5:
          strcpy(hairlendesc,"ankle-length ");
          break;
     }

     /* eye colour (player.eyecol, 0..16; anything else is black) */
     switch (plr->eyecol) {
     case 0:
     default:
          strcpy(eyecoldesc,"black");
          break;
     case 1:
          strcpy(eyecoldesc,"crimson");
          break;
     case 2:
          strcpy(eyecoldesc,"yellow");
          break;
     case 3:
          strcpy(eyecoldesc,"pale blue");
          break;
     case 4:
          strcpy(eyecoldesc,"sea-blue");
          break;
     case 5:
          strcpy(eyecoldesc,"dark blue");
          break;
     case 6:
          strcpy(eyecoldesc,"grey-blue");
          break;
     case 7:
          strcpy(eyecoldesc,"slate grey");
          break;
     case 8:
          strcpy(eyecoldesc,"bright green");
          break;
     case 9:
          strcpy(eyecoldesc,"forest-green");
          break;
     case 10:
          strcpy(eyecoldesc,"pale green");
          break;
     case 11:
          strcpy(eyecoldesc,"chesnut-brown");            /* (sic) spelling */
          break;
     case 12:
          strcpy(eyecoldesc,"dark brown");
          break;
     case 13:
          strcpy(eyecoldesc,"hazel");
          break;
     case 14:
          strcpy(eyecoldesc,"violet");
          break;
     case 15:
          strcpy(eyecoldesc,"lavender");
          break;
     case 16:
          strcpy(eyecoldesc,"golden");
          break;
     }

     /*
     State of health: hit points as a percentage of the maximum.  The
     maximum is not checked for 0 before the division (it is never 0 for
     a real character, inferred).
     */
     pct=(int)((long)plr->hp*100/plr->maxhp);
     if (pct < 20) {
          strcpy(wounddesc,"critically wounded");
     }
     else if (pct < 40) {
          strcpy(wounddesc,"severely wounded");
     }
     else if (pct < 60) {
          strcpy(wounddesc,"heavily wounded");
     }
     else if (pct < 80) {
          strcpy(wounddesc,"moderately wounded");
     }
     else if (pct < 100) {
          strcpy(wounddesc,"slightly wounded");
     }
     else {                                                /* 100% or more */
          strcpy(wounddesc,"unwounded");
     }

     /*
     A character at 0 hit points or below is down.  Unless someone has
     aided them (player.aided), they are also bleeding to death.
     */
     strcpy(bleeddesc,"");
     if (plr->hp <= 0) {
          strcpy(wounddesc,"mortally wounded");
          if (plr->aided == 0) {
               strcpy(bleeddesc," and is bleeding heavily!");
          }
     }

     /* strength, in steps of 10 points */
     if (plr->str < 30) {
          strcpy(strdesc,"puny");
     }
     else if (plr->str < 40) {
          strcpy(strdesc,"weak");
     }
     else if (plr->str < 50) {
          strcpy(strdesc,"slightly built");
     }
     else if (plr->str < 60) {
          strcpy(strdesc,"moderately built");
     }
     else if (plr->str < 70) {
          strcpy(strdesc,"well built");
     }
     else if (plr->str < 80) {
          strcpy(strdesc,"muscular");
     }
     else if (plr->str < 90) {
          strcpy(strdesc,"powerfully built");
     }
     else if (plr->str < 100) {
          strcpy(strdesc,"heroically proportioned");
     }
     else if (plr->str < 110) {
          strcpy(strdesc,"Herculean");
     }
#ifdef GCWINNT
     else if (plr->str < 120) {
          strcpy(strdesc,"physically Godlike");
     }
     else if (plr->str < 130) {
          strcpy(strdesc,"physically Godlike");
     }
     else if (plr->str < 140) {
          strcpy(strdesc,"physically Godlike");
     }
     else if (plr->str < 150) {
          strcpy(strdesc,"physically Godlike");
     }
     else if (plr->str < 160) {
          strcpy(strdesc,"physically Godlike");
     }
     else {                                                /* 160 and over */
#else
     else {                                                /* 110 and over */
#endif
          strcpy(strdesc,"physically Godlike");
     }

     /* agility: how the character moves */
     if (plr->agi < 30) {
          strcpy(agidesc,"slowly");
     }
     else if (plr->agi < 40) {
          strcpy(agidesc,"clumsily");
     }
     else if (plr->agi < 50) {
          strcpy(agidesc,"slugishly");                   /* (sic) spelling */
     }
     else if (plr->agi < 60) {
          strcpy(agidesc,"cautiously");
     }
     else if (plr->agi < 70) {
          strcpy(agidesc,"gracefully");
     }
     else if (plr->agi < 80) {
          strcpy(agidesc,"very swiftly");
     }
     else if (plr->agi < 90) {
          strcpy(agidesc,"with uncanny speed");
     }
     else if (plr->agi < 100) {
          strcpy(agidesc,"with catlike agility");
     }
#ifdef GCWINNT
     else if (plr->agi < 110) {
          strcpy(agidesc,"blindingly fast");
     }
     else if (plr->agi < 120) {
          strcpy(agidesc,"blindingly fast");
     }
     else if (plr->agi < 130) {
          strcpy(agidesc,"blindingly fast");
     }
     else if (plr->agi < 140) {
          strcpy(agidesc,"blindingly fast");
     }
     else if (plr->agi < 150) {
          strcpy(agidesc,"blindingly fast");
     }
     else if (plr->agi < 160) {
          strcpy(agidesc,"blindingly fast");
     }
     else {                                                /* 160 and over */
#else
     else {                                                /* 100 and over */
#endif
          strcpy(agidesc,"blindingly fast");
     }

     /* health: the character's build */
     if (plr->hea < 30) {
          strcpy(headesc,"sickly");
     }
     else if (plr->hea < 40) {
          strcpy(headesc,"frail");
     }
     else if (plr->hea < 50) {
          strcpy(headesc,"thin");
     }
     else if (plr->hea < 60) {
          strcpy(headesc,"healthy");
     }
     else if (plr->hea < 70) {
          strcpy(headesc,"stout");
     }
     else if (plr->hea < 80) {
          strcpy(headesc,"solid");
     }
     else if (plr->hea < 90) {
          strcpy(headesc,"massive");
     }
     else if (plr->hea < 100) {
          strcpy(headesc,"gigantic");
     }
#ifdef GCWINNT
     else if (plr->hea < 110) {
          strcpy(headesc,"colossal");
     }
     else if (plr->hea < 120) {
          strcpy(headesc,"colossal");
     }
     else if (plr->hea < 130) {
          strcpy(headesc,"colossal");
     }
     else if (plr->hea < 140) {
          strcpy(headesc,"colossal");
     }
     else if (plr->hea < 150) {
          strcpy(headesc,"colossal");
     }
     else if (plr->hea < 160) {
          strcpy(headesc,"colossal");
     }
     else {                                                /* 160 and over */
#else
     else {                                                /* 100 and over */
#endif
          strcpy(headesc,"colossal");
     }

     /*
     Charm: how likeable the character is.  The three lowest phrases go
     through sprintf() without any argument; the effect is the same as
     strcpy().  Some higher ones name the character with a pronoun.
     */
     if (plr->cha < 30) {
          sprintf(chadesc,"openly hostile and quite revolting");
     }
     else if (plr->cha < 40) {
          sprintf(chadesc,"hostile and rather unappealing");
     }
     else if (plr->cha < 50) {
          sprintf(chadesc,"quite unfriendly and aloof");
     }
     else if (plr->cha < 60) {
          strcpy(chadesc,"likable in an unassuming sort of way");
     }
     else if (plr->cha < 70) {
          strcpy(chadesc,"quite attractive and pleasant to be around");
     }
     else if (plr->cha < 80) {
          sprintf(chadesc,"charismatic and outgoing.  You can't help but "
                  "like %s",get_object_pronoun(usernum));
     }
     else if (plr->cha < 90) {
          strcpy(chadesc,"extremely likeable, and fairly radiates charisma");
     }
     else if (plr->cha < 100) {
          sprintf(chadesc,"incredibly charismatic.  You are almost "
                  "overpowered by %s strong personality",
                  get_possessive_pronoun(usernum));
     }
#ifdef GCWINNT
     else if (plr->cha < 110) {
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }
     else if (plr->cha < 120) {
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }
     else if (plr->cha < 130) {
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }
     else if (plr->cha < 140) {
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }
     else if (plr->cha < 150) {
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }
     else if (plr->cha < 160) {
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }
     else {                                                /* 160 and over */
#else
     else {                                                /* 100 and over */
#endif
          sprintf(chadesc,"overwhelmingly charismatic.  You almost drop to "
                  "your knees in wonder at the sight of %s!",
                  get_object_pronoun(usernum));
     }

     /* intellect */
     if (plr->intel < 30) {
          strcpy(intdesc,"utterly moronic");
     }
     else if (plr->intel < 40) {
          strcpy(intdesc,"quite stupid");
     }
     else if (plr->intel < 50) {
          strcpy(intdesc,"slightly dull");
     }
     else if (plr->intel < 60) {
          strcpy(intdesc,"intelligent");
     }
     else if (plr->intel < 70) {
          strcpy(intdesc,"bright");
     }
     else if (plr->intel < 80) {
          strcpy(intdesc,"extremely clever");
     }
     else if (plr->intel < 90) {
          strcpy(intdesc,"brilliant");
     }
     else if (plr->intel < 100) {
          strcpy(intdesc,"a genius");
     }
#ifdef GCWINNT
     else if (plr->intel < 110) {
          strcpy(intdesc,"all-knowing");
     }
     else if (plr->intel < 120) {
          strcpy(intdesc,"all-knowing");
     }
     else if (plr->intel < 130) {
          strcpy(intdesc,"all-knowing");
     }
     else if (plr->intel < 140) {
          strcpy(intdesc,"all-knowing");
     }
     else if (plr->intel < 150) {
          strcpy(intdesc,"all-knowing");
     }
     else if (plr->intel < 160) {
          strcpy(intdesc,"all-knowing");
     }
     else {                                                /* 160 and over */
#else
     else {                                                /* 100 and over */
#endif
          strcpy(intdesc,"all-knowing");
     }

     /* willpower (wisdom); some phrases name the character */
     if (plr->wil < 30) {
          strcpy(wildesc,"seems selfish and hot-tempered");
     }
     else if (plr->wil < 40) {
          strcpy(wildesc,"seems sullen and impulsive");
     }
     else if (plr->wil < 50) {
          strcpy(wildesc,"seems a little naive");
     }
     else if (plr->wil < 60) {
          strcpy(wildesc,"looks fairly knowledgeable");
     }
     else if (plr->wil < 70) {
          strcpy(wildesc,"looks quite experienced and wise");
     }
     else if (plr->wil < 80) {
          sprintf(wildesc,"has a worldly air about %s",
                  get_object_pronoun(usernum));
     }
     else if (plr->wil < 90) {
          sprintf(wildesc,"seems to possess a wisdom beyond %s years",
                  get_possessive_pronoun(usernum));
     }
     else if (plr->wil < 100) {
          strcpy(wildesc,"seems to be in an enlightened state of mind");
     }
#ifdef GCWINNT
     else if (plr->wil < 110) {
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }
     else if (plr->wil < 120) {
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }
     else if (plr->wil < 130) {
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }
     else if (plr->wil < 140) {
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }
     else if (plr->wil < 150) {
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }
     else if (plr->wil < 160) {
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }
     else {                                                /* 160 and over */
#else
     else {                                                /* 100 and over */
#endif
          sprintf(wildesc,"looks like %s is one with the Gods",
                  get_subject_pronoun(usernum));
     }

     /*
     The heading: "[ First Last ]" (or "[ First ]" without a last name),
     " -- Immortal !" in red for an immortal, and the gang in brackets.
     */
     prf(ANSI_CLRLINE ANSI_LTCYAN);
     prf("%s%s %s%s","[ ",plr->firstname,plr->lastname,
         plr->lastname[0] != '\0' ? " ]" : "]");
     if (plr->immortal) {
          prf(ANSI_FGRED);
          prf(" -- Immortal !");
#ifdef GCWINNT
          prf(ANSI_GREY);
#endif
     }
#ifdef GCWINNT
     else {
          prf(ANSI_GREY);
     }
#else
     prf(ANSI_GREY);
#endif
     if (plr->gang[0] != '\0') {
          prf(" (%s)",plr->gang);
     }

     /* a character with Shadow Stealth cannot be made out at all */
     if (user_has_ability(ABL_SHADOWSTEALTH,-1,plr)) {
          prf("\rA shadowy figure\r");
          tell_user(usrnum);
          return;
     }

     /*
     A character in Shadowform shows a WCCTEXT text block (the ability's
     value is the text number) instead of the normal description.
     */
     val=get_user_ability_value(ABL_SHADOWFORM,-1,plr,-1,NULL);
     if (val != 0) {
          prf("\r");
#ifdef GCWINNT
          display_LONG_text((long)val,NULL);
#else
          display_long_text((long)val,NULL);
#endif
          return;
     }

     /* the description itself, word-wrapped at 79 columns */
     btutsw(usrnum,WRAPCOLS);
     prf("\r%s is a %s, %s ",plr->firstname,headesc,strdesc);
     prf("%s %s with ",get_race_name(plr->race),get_class_name(plr->class));
     prf("%s%s hair and %s eyes.  ",hairlendesc,haircoldesc,eyecoldesc);
     prf("%s moves %s, and is %s.  ",get_subject_pronoun_cap(usernum),
         agidesc,chadesc);
     prf("%s appears to be %s and %s.  ",plr->firstname,intdesc,wildesc);
     prf("%s is %s%s.\r",get_subject_pronoun_cap(usernum),wounddesc,
         bleeddesc);
     tell_user(usrnum);

     /*
     Spells cast on the character that carry a "Descriptive Message"
     ability: show the message's second text (the one meant for others),
     with the character's object pronoun filled in.
     */
     for (i=0 ; i < NSPELLCAST ; i++) {
          if (plr->spells[i] != 0) {
               spl=get_spell_data(plr->spells[i]);
               if (spl != NULL) {
                    val=get_spell_ability_value(ABL_DESCMSG,0,spl);
                    if (val != 0) {
                         msg=get_message_data(val);
                         if (msg != NULL && msg->msgs[1][0] != '\0') {
                              prf(msg->msgs[1],get_object_pronoun(usernum));
                              prf("\r");
                              tell_user(usrnum);
                         }
                    }
               }
          }
     }

     /* let add-on modules add their own lines (LJNADDON) */
     call_addon_desc_hooks(usernum,usrnum);

     /* the equipment list, without word wrap */
     btutsw(usrnum,0);
     prf(ANSI_FGBROWN);
     prf("\r%s is equipped with:\r\r",get_subject_pronoun_cap(usernum));
     prf(ANSI_FGGREEN);
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] == 0) {
               continue;
          }

          /*
          The readied item is listed only when it is a light source.
          (sic) get_item_data() is not checked for NULL here.
          */
          if (plr->readied == i) {
               itm=get_item_data(plr->items[i]);
               if (itm->type == ITEM_LIGHT) {
                    cnt++;
                    prf(ANSI_FGGREEN);
                    prf("%-30.30s %s(Readied)\r",itm->name,ANSI_FGCYAN);
               }
          }

          /*
          Is this inventory item worn?  Each worn slot is listed once,
          with the item's wear location.  A sysop with debug on also sees
          the item's uses left, unless the slot's use count is -1 (no
          count, inferred).  The code prints the green colour separately
          in both branches; the compiler shares the plain line.
          */
          for (j=0 ; j < NWORN ; j++) {
               if (shown[j] || plr->items[i] != plr->worn[j]) {
                    continue;
               }
               itm=get_item_data(plr->items[i]);
               if (itm != NULL) {
                    shown[j]=1;
                    cnt++;
                    if (plr->itemuses[i] != -1) {
                         prf(ANSI_FGGREEN);
                         if (uflags[usrnum].debug) {
                              prf("%s (%d) %s(%s)\r",itm->name,
                                  plr->itemuses[i],ANSI_FGCYAN,
                                  wornlocs[itm->worn]);
                         }
                         else {
                              prf("%-30.30s %s(%s)\r",itm->name,ANSI_FGCYAN,
                                  wornlocs[itm->worn]);
                         }
                    }
                    else {
                         prf(ANSI_FGGREEN);
                         prf("%-30.30s %s(%s)\r",itm->name,ANSI_FGCYAN,
                             wornlocs[itm->worn]);
                    }
               }
               else {
                    /* the item no longer exists: log it, take it off */
                    internal_error(spr("display_user_desc: Item not found: "
                                   "%d",(int)plr->items[i]),usernum);
                    plr->items[i]=plr->worn[j]=0L;
               }
          }
     }

     /* the wielded weapon */
     if (plr->weapon != 0) {
          itm=get_item_data(plr->weapon);
          if (itm != NULL) {
               cnt++;
               prf(ANSI_FGGREEN);
               prf("%-30.30s %s(Weapon Hand)\r",itm->name,ANSI_FGCYAN);
          }
     }
     /* nothing at all equipped */
     if (cnt == 0) {
          prf("Nothing\r");
     }
     prf("\r");
     tell_user(usrnum);
}

/*
Describes an active monster to the player who looked at it: the LOOK
{name} display for monsters (called by cmd_look() in LJNCMDA at
19:17C1).  It shows the monster's name, its description lines from the
known-monster record, how badly it is wounded, whether it is poisoned,
and the descriptive messages of spells in effect on it.  A sysop with
debug on first sees the monster's level, hit points, record numbers,
whom it follows, its spells and abilities and its items (the numbers
cut to 16 bits for %d).  A monster with Shadow Stealth is only "A
shadowy figure"; one with Shadowform shows a WCCTEXT text block instead.
*/
void EXPORT
display_monster_desc(              /* describe a monster that is looked at */
unsigned long monnum)              /*   active monster number              */
{
     struct actmon *mon;           /* the active monster                   */
     struct monster *kmon;         /* its known-monster (master) record    */
     int i;                        /* spell slot                           */
     struct spell *spl;            /* spell in effect on the monster       */
     struct mudmsg *msg;           /* that spell's descriptive message     */
     int slot;                     /* debug list: spell / ability / item   */
     int abl;                      /* debug list: ability of a spell       */
     char wound[26];               /* "unwounded" .. "very critically .."  */
     int val;                      /* ability value (text or message no.)  */
     int pct;                      /* hit points as % of the maximum       */

     /*
     Find the monster and its master record.  (The active-monster number
     is passed on as an unsigned int, so only its low 16 bits count.)
     The compiler merges the two identical error exits into one.
     */
     mon=get_monster_data((unsigned)monnum);
     if (mon == NULL) {
          internal_error("no monster",usrnum);
          return;
     }
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          internal_error("no monster",usrnum);
          return;
     }

     /* the heading: the monster's name */
     prf(ANSI_CLRLINE ANSI_LTCYAN);
     prf("%s%s\r",mon->name,ANSI_GREY);

     /* sysop debug information (uflags[].debug, SYSOP DEBUG) */
     if (uflags[usrnum].debug) {
          prf("Level: %d, Hit Points: %d. Active# %d Known# %d\r",
              (int)mon->level,mon->hp,(int)mon->number,(int)mon->knownnum);
          prf("Following: '%s' (%s), Inactive for: %d rounds\r",
              mon->following,mon->friendly ? "Friend" : "Foe",mon->inactive);
          prf("Generated room: %s\r",spr("%lu",mon->genroom));
          /* spells in effect, with the abilities each one carries */
          for (slot=0 ; slot < NMONSPELLS ; slot++) {
               if (mon->spells[slot] != 0) {
                    spl=get_spell_data(mon->spells[slot]);
                    if (spl != NULL) {
                         prf("Spell: %s  (%d)\r",spl->name,
                             mon->spellvals[slot]);
                         for (abl=0 ; abl < NRECABILS ; abl++) {
                              if (spl->abilities[abl] != 0) {
                                   prf("Ability: %d (%d)\r",
                                       spl->abilities[abl],
                                       spl->abilvals[abl]);
                              }
                         }
                    }
               }
          }
          /* the known monster's own abilities, by name */
          for (slot=0 ; slot < NRECABILS ; slot++) {
               if (kmon->abilities[slot] != 0) {
                    prf("Ability: %s (%d)\r",abilnames[kmon->abilities[slot]],
                        kmon->abilvals[slot]);
               }
          }
          /* the items it carries (numbers cut to 16 bits for %d) */
          for (slot=0 ; slot < NMONITEMS ; slot++) {
               if (mon->items[slot] != 0) {
                    prf("Item: %d\r",(int)mon->items[slot]);
               }
          }
     }

     /* a monster with Shadow Stealth cannot be made out at all */
     if (monster_has_ability(ABL_SHADOWSTEALTH,0,mon,kmon)) {
          prf("A shadowy figure\r");
          tell_user(usrnum);
          return;
     }

     /*
     Shadowform: a WCCTEXT text block replaces the description.  The
     monster is given by its records here, so the number passed is -1
     (as in the player version above, inferred).
     */
     val=get_monster_ability_value(ABL_SHADOWFORM,-1,mon,kmon);
     if (val != 0) {
#ifdef GCWINNT
          display_LONG_text((long)val,NULL);
#else
          display_long_text((long)val,NULL);
#endif
          return;
     }

     /*
     The description lines (up to 4), word-wrapped at 79 columns.  The
     first empty line ends the description.
     */
     btutsw(usrnum,WRAPCOLS);
     if (kmon->desc[0][0] != '\0') {
          depad(kmon->desc[0]);
          prf("%s ",kmon->desc[0]);
          if (kmon->desc[1][0] != '\0') {
               depad(kmon->desc[1]);
               prf("%s ",kmon->desc[1]);
               if (kmon->desc[2][0] != '\0') {
                    depad(kmon->desc[2]);
                    prf("%s ",kmon->desc[2]);
                    if (kmon->desc[3][0] != '\0') {
                         depad(kmon->desc[3]);
                         prf("%s ",kmon->desc[3]);
                    }
               }
          }
          prf("\r");
     }

     /*
     State of health: hit points as a percentage of the known monster's
     maximum.  The steps differ from those used for players.
     */
     pct=(int)((long)mon->hp*100/kmon->maxhp);
     if (pct < 20) {
          strcpy(wound,"very critically wounded");
     }
     else if (pct < 30) {
          strcpy(wound,"critically wounded");
     }
     else if (pct < 50) {
          strcpy(wound,"severely wounded");
     }
     else if (pct < 70) {
          strcpy(wound,"heavily wounded");
     }
     else if (pct < 85) {
          strcpy(wound,"moderately wounded");
     }
     else if (pct < 100) {
          strcpy(wound,"slightly wounded");
     }
     else {
          strcpy(wound,"unwounded");
     }
     prf("%s appears to be %s.\r",pronouns[kmon->gender],wound);
     if (mon->poison > 0) {
          prf("%s is poisoned!\r",pronouns[kmon->gender]);
     }

     /*
     Spells in effect that carry a "Descriptive Message" ability: show
     the message's second text with the monster's pronoun filled in.
     */
     for (i=0 ; i < NMONSPELLS ; i++) {
          if (mon->spells[i] != 0) {
               spl=get_spell_data(mon->spells[i]);
               if (spl != NULL) {
                    val=get_spell_ability_value(ABL_DESCMSG,0,spl);
                    if (val != 0) {
                         msg=get_message_data(val);
                         if (msg != NULL && msg->msgs[1][0] != '\0') {
                              prf(msg->msgs[1],pronouns[kmon->gender]);
                              prf("\r");
                         }
                    }
               }
          }
     }
     tell_user(usrnum);
     btutsw(usrnum,0);
}

#ifdef GCWINNT
/*
Shows a description from a text file instead of from a record.  Called
by display_item_desc() for an item, and by display_room_desc() and
display_LONG_room_desc() for a room, whose first description line is
"FILE DESCRIPTION" (the error text suggests the gang house descriptions
were what it was written for, inferred).  The file is read with the
kernel's text-file scanner, in page mode.  With a prefix, only the lines
that start with it are shown (without the prefix), up to the first
non-matching line after them, or only the first one when "once" is set.
Without a prefix the
whole file is shown, or only its first line when "once" is set.  At
most 500 lines are read.  A file that cannot be opened is reported to
the error log.
*/
#else
/*
Shows a description from a text file instead of from a record.  Called
by display_item_desc() for an item, and by display_room_desc() and
display_long_room_desc() for a room, whose first description line is
"FILE DESCRIPTION" (the error text suggests the gang house descriptions
were what it was written for, inferred).  The file is read with the
kernel's text-file scanner, in page mode.  With a prefix, only the lines
that start with it are shown (without the prefix), up to the first
non-matching line after them, or only the first one when "once" is set.
Without a prefix the
whole file is shown, or only its first line when "once" is set.  At
most 500 lines are read.  A file that cannot be opened is reported to
the error log.
*/
#endif
void EXPORT
display_desc_from_file(            /* show a description from a text file  */
char *filename,                    /*   text file to show                  */
char *prefix,                      /*   line prefix to select, or NULL     */
char once)                         /*   stop after the first line shown    */
{
     int lines;                    /* lines read so far                    */
     char done;                    /* stop reading                         */
     char found;                   /* a line with the prefix was shown     */

     /*
     Page mode (GSBL btuxnf()): any key resumes, Ctrl-S (19) pauses, and
     the negative xoff selects page mode with 22-line pages and the
     prompt below at each page break.
     */
     btuxnf(usrnum,0,-19,22,"Hit any key to continue...");
     if (tfsopn(filename)) {
          done=0;
          found=0;
          lines=0;
          while (!done && lines < 500 && tfsrdl()) {
               lines++;
               if (tfstate == TFSLIN) {
                    if (prefix != NULL) {
                         /* only the lines that carry the prefix */
                         if (tfspfx(prefix)) {
                              found=1;
                              prf("%s\r",tfspst);
                              if (once) {
                                   done=1;
                              }
                         }
                         else if (found) {
                              /* the block of prefixed lines has ended */
                              done=1;
                         }
                    }
                    else {
                         prf("%s\r",tfsbuf);
                         if (once) {
                              done=1;
                         }
                    }
               }
          }
          /* stopped early: close the scan */
          if (done || lines >= 500) {
               tfsabt();
          }
     }
     else {
          internal_error(spr("Can't display gang house file %s",filename),
                         usrnum);
          return;
     }
     tell_user(usrnum);
}

/*
Describes an item to the player who looked at it: the LOOK {name}
display for items (called by cmd_look() in LJNCMDA at 19:17DD).  The
item's description lines (up to 6) are shown word-wrapped at 79
columns, followed by its WCCTEXT text block if it has one.  An item
whose first description line is "FILE DESCRIPTION" shows a text file
instead: the second line names the file and the third gives the line
prefix to show (display_desc_from_file()).  Also called by
display_item_in_shop().  Returns nothing; an unknown item shows nothing.
*/
void EXPORT
display_item_desc(                 /* describe an item that is looked at   */
unsigned long itemnum)             /*   item number (WCCITEMS)             */
{
     struct item *itm;             /* the item                             */

     itm=get_item_data(itemnum);
     if (itm == NULL) {
          return;
     }
     prf(ANSI_CLRLINE);
     btutsw(usrnum,WRAPCOLS);
     prf(ANSI_FGGREY);

     /* the first line may redirect the description to a text file */
     if (itm->desc[0][0] != '\0') {
          if (sameas(itm->desc[0],"FILE DESCRIPTION")
           && itm->desc[1][0] != '\0') {
               display_desc_from_file(itm->desc[1],itm->desc[2],0);
               btutsw(usrnum,0);
               return;
          }
          depad(itm->desc[0]);
          prf("%s ",itm->desc[0]);
     }

     /* the other description lines, each only when it is not empty */
     if (itm->desc[1][0] != '\0') {
          depad(itm->desc[1]);
          prf("%s ",itm->desc[1]);
     }
     if (itm->desc[2][0] != '\0') {
          depad(itm->desc[2]);
          prf("%s ",itm->desc[2]);
     }
     if (itm->desc[3][0] != '\0') {
          depad(itm->desc[3]);
          prf("%s ",itm->desc[3]);
     }
     if (itm->desc[4][0] != '\0') {
          depad(itm->desc[4]);
          prf("%s ",itm->desc[4]);
     }
     if (itm->desc[5][0] != '\0') {
          depad(itm->desc[5]);
          prf("%s ",itm->desc[5]);
     }
     prf("\r");
     tell_user(usrnum);

     /* the item's long text block (WCCTEXT), if any */
     if (itm->textnum != 0) {
#ifdef GCWINNT
          display_LONG_text(itm->textnum,NULL);
#else
          display_long_text(itm->textnum,NULL);
#endif
     }

     /* back to no word wrap */
     btutsw(usrnum,0);
}

/*
Shows a player's inventory (the INVENTORY command, also the sysop's
look at another player's inventory and the end of EQUIP).  The listing
reads, in this order:

  You are carrying <coins>, <worn items (location)>, <readied item>,
  <wielded weapon>, <everything else, identical items grouped>
  <the keys, from display_users_keys()>
  Wealth: <total value> <copper name>
  Encumbrance: <carried>/<maximum> - <Light/Medium/Heavy> [<percent>%]

Identical items are counted first in the item tally laid over recbuf
(struct itemtally), so "3 torches" appears once; every item already
named as worn, readied or wielded is taken off its count before the
rest is listed.  The output goes to the player on channel usrnum (the
caller sets usrnum; usernum only says whose inventory is shown).
*/
void EXPORT
display_inventory_items(           /* show a player's inventory            */
int usernum)                       /*   channel whose inventory is shown   */
{
     struct player *plr;           /* the character whose items are shown  */
     struct item *itm;             /* item record being named              */
     unsigned i;                   /* inventory, worn or tally index       */
     char any;                     /* 1 once something has been listed     */
     struct itemtally *tally;      /* the counting table (over recbuf)     */
     int freeslot;                 /* first free tally entry, -1 if none   */
     char matched;                 /* 1 when the item was already counted  */
     unsigned j;                   /* tally index                          */
     int pct;                      /* load carried, in percent of maximum  */
#ifdef GCWINNT
     char unused[20];               /* cleared but never used (sic)         */
#else
     int unused[10];               /* cleared but never used (sic)         */
#endif

     plr=get_player(usernum);
     any=0;                        /* nothing listed yet: no ", " needed   */
     tally=(struct itemtally *)recbuf;
     if (plr != NULL) {
          /* empty the item tally */
          for (i=0 ; i < NINVITEMS ; i++) {
               tally->itemnums[i]=0L;
               tally->counts[i]=0;
          }
          /* (sic) a ten-int scratch array is cleared and never read */
#ifdef GCWINNT
          for (i=0 ; i < sizeof(unused) ; i++) {
#else
          for (i=0 ; i < 10 ; i++) {
#endif
               unused[i]=0;
          }

          /* wrap the line at 79 columns while the list is printed */
          btutsw(usrnum,WRAPCOLS);
          prf(ANSI_NORMAL);
          prf(ANSI_CLRLINE);
          prf("You are carrying ");

          /*
          The coins carried, highest value first.  The fifth ("runic")
          currency is named by the sysop (usrcurnm); the other four get
          their singular or plural name from proper_currency_name().
          */
          /* runic coins: the sysop's own name for the top currency */
          if (plr->runic > 0L) {
               prf("%s %s",spr("%lu",plr->runic),usrcurnm);
               any=1;
          }
          /* platinum, gold, silver and copper follow the same pattern */
          if (plr->platinum > 0L) {
               if (any) {
                    prf(", ");
               }
               prf("%s %s",spr("%lu",plr->platinum),
                   proper_currency_name(plr->platinum,CUR_PLATINUM));
               any=1;
          }
          if (plr->gold > 0L) {
               if (any) {
                    prf(", ");
               }
               prf("%s %s",spr("%lu",plr->gold),
                   proper_currency_name(plr->gold,CUR_GOLD));
               any=1;
          }
          if (plr->silver > 0L) {
               if (any) {
                    prf(", ");
               }
               prf("%s %s",spr("%lu",plr->silver),
                   proper_currency_name(plr->silver,CUR_SILVER));
               any=1;
          }
          if (plr->copper > 0L) {
               if (any) {
                    prf(", ");
               }
               prf("%s %s",spr("%lu",plr->copper),
                   proper_currency_name(plr->copper,CUR_COPPER));
               any=1;
          }

          /*
          Count the inventory: each distinct item number gets one tally
          entry, and every further copy adds 1 to its count.  An item is
          dropped from the tally when all 100 entries are taken (cannot
          happen with 100 inventory slots).
          */
          for (i=0 ; i < NINVITEMS ; i++) {
               if (plr->items[i] != 0L) {
                    freeslot=-1;
                    matched=0;
                    for (j=0 ; !matched && freeslot == -1 && j < NINVITEMS
                         ; j++) {
                         if (tally->itemnums[j] == plr->items[i]) {
                              /* already counted: one more of these */
                              matched=1;
                              tally->counts[j]++;
                         }
                         else if (tally->itemnums[j] == 0L
                               && freeslot == -1) {
                              /* first free entry: the item is new */
                              freeslot=j;
                         }
                    }
                    if (!matched && freeslot != -1) {
                         tally->itemnums[freeslot]=plr->items[i];
                         tally->counts[freeslot]=1;
                    }
               }
          }

          /*
          The worn items, each followed by where it is worn, e.g.
          "leather boots (Feet)".  A worn item also sits in the
          inventory, so it is taken off the tally to avoid listing it
          twice.
          */
          for (i=0 ; i < NWORN ; i++) {
               if (plr->worn[i] != 0L) {
                    itm=get_item_data(plr->worn[i]);
                    if (itm != NULL) {
                         if (any) {
                              prf(", ");
                         }
                         any=1;
                         /* name, then the body place in brackets */
                         prf("%s",itm->name);
                         prf(" (%s)",wornlocs[itm->worn]);
                         /* take one copy of it off the tally */
                         for (j=0 ; j < NINVITEMS ; j++) {
                              if (tally->itemnums[j] == plr->worn[i]) {
                                   tally->counts[j]--;
                              }
                         }
                    }
               }
          }

          /*
          The readied item (plr->readied is its inventory slot, -1 for
          none), with the uses left on it divided by 10, e.g.
          "torch (Readied/5)".
          */
          if (plr->readied != -1) {
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (tally->itemnums[i] != 0L
                     && tally->itemnums[i] == plr->items[plr->readied]
                     && tally->counts[i] > 0) {
                         itm=get_item_data(plr->items[plr->readied]);
                         if (itm != NULL) {
                              if (any) {
                                   prf(", ");
                              }
                              any=1;
                              prf("%s",itm->name);
                              prf(" (Readied/%d)",
                                  plr->itemuses[plr->readied]/10);
                              tally->counts[i]--;
                         }
                    }
               }
          }

          /*
          The wielded weapon, marked two-handed for 2-handed blunt and
          sharp weapons, otherwise as held in the weapon hand.
          */
          if (plr->weapon != 0L) {
               for (i=0 ; i < NINVITEMS ; i++) {
                    if (tally->itemnums[i] != 0L
                     && tally->itemnums[i] == plr->weapon
                     && tally->counts[i] > 0) {
                         itm=get_item_data(tally->itemnums[i]);
                         if (itm != NULL) {
                              if (any) {
                                   prf(", ");
                              }
                              any=1;
                              prf("%s",itm->name);
                              if (itm->type == ITEM_WEAPON
                               && (itm->wpntype == WPN_2HBLUNT
                                || itm->wpntype == WPN_2HSHARP)) {
                                   prf(" (Two handed)");
                              }
                              else {
                                   prf(" (Weapon Hand)");
                              }
                              tally->counts[i]--;
                         }
                    }
               }
          }

          /*
          Everything else still on the tally, with the count in front
          when there is more than one ("3 torches" style).
          */
          for (i=0 ; i < NINVITEMS ; i++) {
               if (tally->itemnums[i] != 0L && tally->counts[i] > 0) {
                    itm=get_item_data(tally->itemnums[i]);
                    if (itm != NULL) {
                         if (any) {
                              prf(", ");
                         }
                         any=1;
                         if (tally->counts[i] > 1) {
                              prf("%d ",tally->counts[i]);
                         }
                         prf("%s",itm->name);
                    }
               }
          }
          /* end the list, or say there is nothing at all */
          if (any) {
               prf("\r");
          }
          else {
               prf("Nothing!\r");
          }

          /* the keys carried, then the total wealth in copper */
          display_users_keys(usernum);
          prf("%sWealth: %s%s %s\r",ANSI_GREEN,ANSI_FGCYAN,
              spr("%lu",get_user_currency(usernum)),currnames[CUR_COPPER]);

          /*
          The encumbrance line: weight carried (items plus coins) over
          the most the player can carry, with a rating coloured by the
          percentage: over 66% "Heavy" (red), over 33% "Medium"
          (brown), over 16% "Light" (green), else "None" (grey).  The
          weight functions return longs; the original uses only their
          low words here (see the casts below).
          */
          pct=get_encumbrance_percent(-1,plr);
          prf("%sEncumbrance: %s%s/%s - %s%s [%d%%]%s\r",ANSI_GREEN,
              ANSI_FGCYAN,
              spr("%lu",(long)plr->wgt+(unsigned)get_coin_weight(-1,plr)),
              spr("%d",(int)get_max_weight(-1,plr)),
              pct > 66 ? ANSI_FGRED : pct > 33 ? ANSI_FGBROWN
                 : pct > 16 ? ANSI_FGGREEN : ANSI_FGGREY,
              pct > 66 ? "Heavy" : pct > 33 ? "Medium"
                 : pct > 16 ? "Light" : "None",
              pct,ANSI_RESET);

          /* send it all, and switch word wrapping off again */
          tell_user(usrnum);
          btutsw(usrnum,0);
     }
}

/*
Shows what a shop offers (the LIST command in a shop, cmd_list 19:2C83).
A bank only names its services (the deposit and loan rates were never
filled in: the original prints "??").  A gang shop lists its first 10
slots at the asking price the gang set (kept in the regentime[] and
regennum[] slots, see struct shop); a sysop with DEBUG on also sees the
raw price and currency of each slot.  Every other shop lists its items
in stock at the item's cost plus the shop's markup.  After each item
the player is told whether he can use it.  Each line is sent at once
with tell_user(), so a long list never overflows the output buffer.
*/
void EXPORT
display_shop_items(                /* list what a shop sells               */
unsigned long shopnum,             /*   shop number (WCCSHOPS key)         */
int usernum)                       /*   channel of the player looking      */
{
     struct shop *shp;             /* the shop's WCCSHOPS record           */
     struct item *itm;             /* item record of the slot being shown  */
     struct player *plr;           /* the player looking at the list       */
     char shown;                   /* 1 once the list heading is printed   */
#ifdef GCWINNT
     USHORT currency;                 /* currency of a gang shop price        */
#else
     int currency;                 /* currency of a gang shop price        */
#endif
     unsigned long cost;           /* price of a gang shop slot            */
     int i;                        /* shop slot                            */
#ifndef GCWINNT

#endif
     /* find the shop and the player; both must exist */
     shp=get_shop_data(shopnum);
     plr=get_player(usernum);
     shown=0;                      /* the list's heading is not shown yet  */
     if (shp == NULL || plr == NULL) {
          internal_error("display_shop_items",usrnum);
     }
     else {
          /* what is shown depends on the kind of shop */
          switch (shp->type) {
          case SHOP_BANK:
               /* a bank sells nothing: show its (unfinished) rate card */
               prf(ANSI_NORMAL);
               prf(ANSI_CLRLINE);
               prf("Banking services:\r");
               prf("Deposit Rate: ??\r");
               prf("Loan Rate: ??\r");
               tell_user(usernum);
               break;
          case SHOP_GANG:
               /*
               A gang shop: its owners stock the first 10 slots (STOCK)
               and set an asking price per slot, kept in regentime[]
               (amount) and regennum[] (currency).
               */
               for (i=0 ; i < 10 ; i++) {   /* the gang shop's 10 slots    */
                    if (shp->items[i] != 0L && shp->qty[i] != 0) {
                         itm=get_item_data(shp->items[i]);
                         if (itm != NULL) {
                              /* column headings, once, before item 1 */
                              if (!shown) {
                                   prf(ANSI_NORMAL);
                                   prf(ANSI_CLRLINE);
                                   prf("The following items are for sale "
                                       "here:\r\r");
                                   prf("%sItem                          "
                                       "%sQuantity    Price\r",ANSI_GREEN,
                                       ANSI_FGCYAN);
                                   prf("-------------------------------"
                                       "-----------------------\r");
                                   shown=1;
                              }
                              /* the asking price the gang set for this slot */
                              cost=shp->regentime[i];
                              currency=shp->regennum[i];
#ifndef GCWINNT

#endif
                              /*
                              A sysop with DEBUG on sees the raw price
                              and currency of the slot, with a red
                              warning when either is missing.
                              */
                              if (uflags[usernum].debug) {
                                   prf(ANSI_NORMAL);
                                   /* (sic) cost is a long, read as %u */
                                   prf("GANGSHOP %d - BASE COST %u\r",i,
                                       cost);
                                   if (cost == 0L) {
                                        prf(ANSI_LTREDBLK);
                                        prf("NO COST FOUND\r");
                                   }
                                   prf(ANSI_NORMAL);
                                   prf("GANGSHOP %d - CURRENCY INDEX %u "
                                       "CURRENCY %-8s\r",i,currency,
                                       currnames[currency]);
                                   /* (sic) 0 is copper, a real currency */
                                   if (currency == 0) {
                                        prf(ANSI_LTREDBLK);
                                        prf("NO CURRENCY FOUND\r");
                                   }
                                   tell_user(usernum);
                              }
#ifndef GCWINNT

#endif
                              /* name, quantity and price plus markup */
                              if (cost != 0L) {
                                   prf("%s%-29.29s %s%-8d %5u %-8s",
                                       ANSI_FGGREEN,itm->name,ANSI_FGCYAN,
                                       shp->qty[i],
                                       (unsigned)(cost*(shp->markup+100L)
                                       /100L),currnames[currency]);
                              }
                              else {
                                   prf("%s%-29.29s %s%-8d     Free",
                                       ANSI_FGGREEN,itm->name,ANSI_FGCYAN,
                                       shp->qty[i]);
                              }
                              tell_user(usernum);
#ifndef GCWINNT

#endif
                              /* end the line with a warning if unusable */
                              if (user_can_use(plr,itm)) {
                                   prf("\r");
                              }
                              else if (toopowerful) {
                                   prf(" (Too powerful)\r");
                              }
                              else {
                                   prf(" (You can't use)\r");
                              }
                              tell_user(usernum);
                         }
                    }
               }
               break;
          case SHOP_SPECIFIC:
          default:
               /*
               Any other shop: every slot with an item in stock, priced
               at the item's cost plus the shop's markup percentage.
               */
               for (i=0 ; i < NSHOPITEMS ; i++) {
                    if (shp->items[i] != 0L && shp->qty[i] != 0) {
                         itm=get_item_data(shp->items[i]);
                         if (itm != NULL) {
                              if (!shown) {
                                   prf(ANSI_NORMAL);
                                   prf(ANSI_CLRLINE);
                                   prf("The following items are for sale "
                                       "here:\r\r");
                                   prf("%sItem                          "
                                       "%sQuantity    Price\r",ANSI_GREEN,
                                       ANSI_FGCYAN);
                                   prf("-------------------------------"
                                       "-----------------------\r");
                                   shown=1;
                              }
                              if (itm->cost != 0) {
                                   prf("%s%-29.29s %s%-8d %5d %-8s",
                                       ANSI_FGGREEN,itm->name,ANSI_FGCYAN,
                                       shp->qty[i],
                                       (int)(itm->cost*(shp->markup+100UL)
                                       /100L),currnames[itm->currency]);
                              }
                              else {
                                   prf("%s%-29.29s %s%-8d     Free",
                                       ANSI_FGGREEN,itm->name,ANSI_FGCYAN,
                                       shp->qty[i]);
                              }
                              tell_user(usernum);
#ifndef GCWINNT

#endif
                              /* end the line with a warning if unusable */
                              if (user_can_use(plr,itm)) {
                                   prf("\r");
                              }
                              else if (toopowerful) {
                                   prf(" (Too powerful)\r");
                              }
                              else {
                                   prf(" (You can't use)\r");
                              }
                              tell_user(usernum);
                         }
                    }
               }
               break;
          }
     }
}

/*
The list of players in the game (WHO for players; the sysop's user scan
and its evil-timer variant).  Players are listed in user-list order:
uflags[].listslot holds each channel's rank, so the outer loop walks the
ranks 0, 1, 2, ... and the inner loop finds the channel holding each.

mode 0 (players):  the "Current Adventurers" list, or with the Technical
                   message style (PS_TECHNICAL) a table of title, name,
                   reputation and gang.  Channels hidden from the user
                   list (the kernel's INVISB flag) are not shown.
mode 1 (sysop):    a table of user-id, name, broadcast channel,
                   room/map, evil points and an "A" for autocombat; the
                   hidden channels are listed too, and counted.
mode 2 (sysop):    as mode 1, with each player's evil timers below him
                   (display_evil_timers()).

The heading is printed just before the first player who is listed, so
an empty game shows only "There are no users in the game at the
moment."  Every line is sent at once with tell_user(usrnum).
*/
void EXPORT
display_scan_of_users(             /* the list of players in the game      */
char mode)                         /*   0 players, 1 sysop, 2 with timers  */
{
     int i;                        /* user-list rank being listed          */
     struct player *vplr;          /* the player being listed              */
     struct player *plr;           /* the player who asked for the list    */
     char first;                   /* 1 until the heading has been shown   */
     int unum;                     /* channel holding rank i, -1 if none   */
     char technical;               /* 1 for the Technical message style    */
     int cnt;                      /* players listed (sysop modes)         */
     char namebuf[30];             /* padded full name, Technical style    */
     int j;                        /* channel being tested for rank i      */
#ifndef GCWINNT

#endif
     /* the asker decides which table layout is used */
     plr=get_player(usrnum);
     first=1;                      /* no heading printed yet               */
     technical=0;
     cnt=0;
#ifndef GCWINNT

#endif
     /* a player with the Technical message style gets the table form */
     if (plr != NULL && (plr->settings&PS_TECHNICAL)) {
          technical=1;
     }
     for (i=0 ; i < nterms ; i++) {
          /* find the channel whose user-list rank is i */
          unum=-1;
          for (j=0 ; j < nterms ; j++) {
               if (uflags[j].listslot == i) {
                    unum=j;
                    break;
               }
          }
          /* only channels that are really playing are listed */
          if (unum != -1 && user_is_in_game(unum)) {
               vplr=get_player(unum);
               if (vplr != NULL) {
                    /*
                    The heading, before the first player who will be
                    listed.  A channel the sysop made invisible (the
                    kernel's INVISB flag) only counts for the sysop's
                    scan.
                    */
#ifdef GCWINNT
                    if (first
                     && (!(usroff(unum)->flags&INVISB) || mode)) {
#else
                    if (first
                     && (!(user[unum].flags&INVISB) || mode)) {
#endif
                         prf(ANSI_CLRLINE);
                         if (mode) {
                              prf("%s%-16.16s %s%-20.20s %s%-4.4s%s%10.10s "
                                  "%s%-9.9s %s%-6.6s\r",ANSI_FGMAGENTA,
                                  "Userid",ANSI_FGGREEN,"Name",ANSI_FGCYAN,
                                  "Bcst",ANSI_FGBROWN,"Room/Map",
                                  ANSI_FGGREY,"Evil",ANSI_FGMAGENTA,"");
                              prf("%s=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-="
                                  "-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=\r",
                                  ANSI_DKGREY);
#ifdef GCWINNT
                              /* back to normal colours; the heading is done */
                              prf(ANSI_RESET);
#endif
                         }
                         else if (technical) {
                              prf("%s%-15.15s %s%-20.20s   %s%-10.10s "
                                  "%s%-19.19s %s%-6.6s\r",ANSI_FGMAGENTA,
                                  "Title",ANSI_FGGREEN,"Name",ANSI_FGCYAN,
                                  "Reputation",ANSI_FGBROWN,"Gang/Guild",
                                  ANSI_FGGREY,"");
                              prf("%s=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-="
                                  "-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=\r",
                                  ANSI_DKGREY);
#ifdef GCWINNT
                              prf(ANSI_RESET);
#endif
                         }
                         else {
                              prf(ANSI_YELLOW);
                              prf("         Current Adventurers\r");
                              prf(ANSI_DKGREY);
                              prf("         ===================\r\r");
#ifdef GCWINNT
                              prf(ANSI_RESET);
#endif
                         }
#ifndef GCWINNT
                         /* back to normal colours; the heading is done */
                         prf(ANSI_RESET);
#endif
                         tell_user(usrnum);
                         first=0;
                    }
                    if (mode) {
                         /*
                         The sysop's line: user-id, full name, broadcast
                         channel, room/map, evil points, "A" while in
                         autocombat, and "EDITED" when the immortal flag
                         is set.
                         */
                         prf("%s%-16.16s %s%-20.20s %s%-4d %s%5.5s/%-3.3s "
                             "%s%-6.6s %c %s%-6.6s\r",ANSI_FGMAGENTA,
                             vplr->userid,ANSI_FGGREEN,
                             spr("%s %s",vplr->firstname,vplr->lastname),
                             ANSI_FGCYAN,vplr->bchannel,ANSI_FGBROWN,
                             spr("%ld",vplr->room),spr("%ld",vplr->map),
                             ANSI_FGGREY,spr("%d",vplr->evil),
                             is_inside_autocombat(unum) ? 'A' : ' ',
                             ANSI_FGMAGENTA,
                             vplr->immortal ? "EDITED" : " ");
                         /* mode 2 adds this player's evil timers */
                         if (mode == 2) {
                              display_evil_timers(vplr,unum);
                         }
                         cnt++;
                    }
#ifdef GCWINNT
                    else if (!(usroff(unum)->flags&INVISB)) {
#else
                    else if (!(user[unum].flags&INVISB)) {
#endif
                         if (technical) {
                              /*
                              Technical style: title, name, "g" if gossip
                              is off and "a" if auctions are off, the
                              reputation (evil level, or "Lawful" for a
                              forced-lawful player while lawful status is
                              enabled), and the gang.
                              */
                              prf("%s%-15.15s %s%-20.20s%c%c %s%-10.10s "
                                  "%s%-19.19s %s%-6.6s\r",ANSI_FGMAGENTA,
                                  vplr->title,ANSI_FGGREEN,
                                  spr("%s %s",vplr->firstname,vplr->lastname),
                                  (vplr->flags&PF_NOGOSSIP) ? 'g' : ' ',
                                  (vplr->flags&PF_NOAUCTION) ? 'a' : ' ',
                                  legalcolors[get_legal_level(vplr->evil)],
                                  (vplr->lawful == FORCEDLAWFUL
                                   && enablawf) ? "Lawful"
                                     : legalnames[get_legal_level(vplr->evil)],
                                  ANSI_BROWN,
                                  vplr->gang[0] != '\0' ? vplr->gang : "None",
                                  ANSI_FGGREY,
                                  vplr->immortal ? "EDITED" : " ");
                         }
                         else {
                              /*
                              The normal style: reputation (blank for a
                              neutral player), the name padded to the
                              longest name allowed, "x" if gossip is off,
                              the title and the gang.
                              */
                              sprintf(namebuf,"%-*.*s",maxnamelen,maxnamelen,
                                      spr("%s %s",vplr->firstname,
                                          vplr->lastname));
                              /* the name column and the gossip flag */
                              if (!get_legal_level(vplr->evil)) {
                                   prf("%8.8s %s%s  %c  %s%s%s ","",
                                       ANSI_GREEN,namebuf,
                                       (vplr->flags&PF_NOGOSSIP) ? 'x' : '-',
                                       ANSI_FGMAGENTA,vplr->title,
                                       ANSI_FGGREEN);
                              }
                              else {
                                   prf("%s%8.8s %s%s  %c  %s%s%s ",
                                       legalcolors[get_legal_level(
                                          vplr->evil)],
                                       (vplr->lawful == FORCEDLAWFUL
                                        && enablawf)
                                          ? "Lawful"
                                          : legalnames[get_legal_level(
                                             vplr->evil)],
                                       ANSI_GREEN,namebuf,
                                       (vplr->flags&PF_NOGOSSIP) ? 'x' : '-',
                                       ANSI_FGMAGENTA,vplr->title,
                                       ANSI_FGGREEN);
                              }
                              if (vplr->gang[0] != '\0') {
                                   prf(" of %s%s %s%s\r",ANSI_FGBROWN,
                                       vplr->gang,ANSI_FGGREY,
                                       vplr->immortal ? "EDITED" : " ");
                              }
                              else {
                                   prf(" %s%s\r",ANSI_FGGREY,
                                       vplr->immortal ? "EDITED" : " ");
                              }
                         }
                    }
                    else {
                         /* invisible to players: nothing is shown */
                         prf("");
                    }
               }
               else {
                    prf("ERROR in users!\r");
               }
               tell_user(usrnum);
          }
     }
#ifndef GCWINNT

#endif
     /* the closing line */
     if (first) {
          prf("\r%sThere are no users in the game at the moment.\r",
              ANSI_FGMAGENTA);
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          if (mode) {
               prf("\rThere are %d users in the game.\r",cnt);
          }
          prf("\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
#ifndef GCWINNT
     tell_user(usrnum);
#endif
}

/*
Lists the keys a character carries (the KEYS command, and the keys line
that display_inventory_items() ends with).  The 50 key slots of the
player record are walked once; the item record of each key is fetched,
and keys with the same item number are counted together in a small
linked list (struct keynode), so that three copies of one key show as
"3 Iron Keys" and not as three entries.  The list is then printed as

  You have the following keys:  Iron Key, Brass Key.

or as "You have no keys." when the character holds none, and finally
the list is freed again.  The output is queued on the current channel
usrnum and sent with tell_user(); usernum only says whose keys are
shown.  A new key kind is added at the front of the list, so the keys
come out in reverse order of their first slot (the first key found is
at the end).

Original quirks the bytes keep (marked (sic) in the code):
  * every name is printed with a leading blank, so the first one is
    preceded by two blanks (the lead-in text already ends in one);
  * a count of 2 or more is printed " 3 Iron Keys": the name gets a
    plural "s" added whatever it ends in;
  * a key whose item record cannot be loaded is skipped silently;
  * when no memory is left for a list entry the sysop's console gets a
    warning, but the entry is written through the NULL pointer anyway;
  * when the character does not exist nothing is printed at all.
*/
void EXPORT
display_users_keys(                /* list the keys a character carries    */
int usernum)                       /*   channel whose keys are shown       */
{
     struct player *plr;           /* the character whose keys are shown   */
     struct item *itm;             /* item record of the key being added   */
     int i;                        /* key slot being looked at             */
     struct keynode *head;         /* first entry of the list of keys      */
     struct keynode *p;            /* entry being looked at or printed     */
     struct keynode *delnode;      /* entry being freed                    */
     struct keynode *node;         /* new entry                            */

     plr=get_player(usernum);
     head=NULL;
     if (plr != NULL) {
          /* walk the key slots and build the list of distinct keys */
          for (i=0 ; i < NKEYS ; i++) {
               if (plr->keys[i] != 0L) {
                    /* an empty slot holds 0; otherwise load the key's item */
                    itm=get_item_data(plr->keys[i]);
                    if (itm != NULL) {
                         if (head != NULL) {
                              if (head->itemnum == plr->keys[i]) {
                                   /* the first entry is this key: count it */
                                   head->count++;
                              }
                              else {
                                   /* not the first entry: search the rest */
                                   p=head;
                                   if (p->next == NULL) {
                                        /* one entry: add in front */
                                        /* (sic) NULL used after warning */
                                        if ((node=NEW_KEYNODE()) == NULL) {
                                             shocst("MajorMud - Warning",
                                                    KEYNODE_NOMEM);
                                        }
                                        node->itemnum=plr->keys[i];
                                        strcpy(node->name,itm->name);
                                        node->count=1;
                                        node->next=head;
                                        head=node;
                                   }
                                   else {
                                        /* look further down the list */
                                        for ( ; p->next != NULL
                                            && p->itemnum != plr->keys[i]
                                            ; p=p->next) {
                                        }
                                        if (p != NULL
                                         && p->itemnum == plr->keys[i]) {
                                             /* found: one more copy */
                                             p->count=p->count+1;
                                        }
                                        else {
                                             /* (sic) NULL used after it */
                                             if ((node=NEW_KEYNODE())
                                              == NULL) {
                                                  shocst("MajorMud - Warning",
                                                         KEYNODE_NOMEM);
                                             }
                                             node->itemnum=plr->keys[i];
                                             strcpy(node->name,itm->name);
                                             node->count=1;
                                             node->next=head;
                                             head=node;
                                        }
                                   }
                              }
                         }
                         else {
                              /* the first key found: start the list */
                              /* (sic) NULL is used after the warning */
                              if ((node=NEW_KEYNODE()) == NULL) {
                                   shocst("MajorMud - Warning",
                                          KEYNODE_NOMEM);
                              }
                              node->itemnum=plr->keys[i];
                              strcpy(node->name,itm->name);
                              node->count=1;
                              node->next=NULL;
                              head=node;
                         }
                    }
               }
          }

          /* start a clean line in normal colours */
          prf(ANSI_CLRLINE ANSI_NORMAL);
          /* print the list: "name", or " count names" for repeats */
          p=head;
          if (head != NULL) {
               /* (sic) the names below start with a blank of their own */
               prf("You have the following keys: ");
               while (p != NULL) {
                    if (p->count > 1) {
                         /* (sic) plural made by adding "s" to any name */
                         prf(" %d %ss",p->count,p->name);
                    }
                    else {
                         prf(" %s",p->name);
                    }
                    p=p->next;
                    if (p != NULL) {
                         /* a comma between entries */
                         prf(",");
                    }
               }
          }
          else {
               prf("You have no keys");
          }
          prf(".\r");

          /* free the list, noting each entry's successor before it goes */
          if (head != NULL) {
               delnode=head;
               for (p=head->next ; p != NULL ; p=p->next) {
                    galfree(delnode);
                    delnode=p;
               }
               galfree(delnode);
          }
          /* send the line */
          tell_user(usrnum);
     }
}

/*
Sorts a character's spellbook in place: by the minimum level of each
spell (lowest first), and spells of the same level by name.  It is a
plain exchange sort: whenever two neighbouring entries are in the wrong
order they are swapped and the scan starts again from the first slot.
To be safe against an endless loop it gives up after 500 swaps.  Empty
slots (spell number 0) and spells that cannot be loaded are skipped,
so only runs of known spells are put in order.  It is called by
the SPELLS/POWERS display, display_users_spells(), before the list is
printed.

Returns the index of the last slot of the last filled pair of
neighbours that was looked at: n-1 when n spells fill slots 0 to n-1,
but 1 for a single spell in slot 0 (so one spell and two spells give the
same result *(inferred from the code, not used)*), and 0 for an empty
book or no player.  The only caller, display_users_spells(), ignores it.
*/
int EXPORT
sort_spell_list(                   /* sort a spellbook by level and name   */
struct player *plr)                /*   the character whose book to sort   */
{
     struct spell *spl1;           /* the spell in slot i                  */
     struct spell *spl2;           /* the spell in slot i+1                */
     int tmp;                      /* spell number being swapped           */
     int i;                        /* slot being compared with the next    */
     int swaps;                    /* swaps made so far (limit 500)        */
     int nused;                    /* the value returned (see above)       */

     swaps=0;
     nused=0;
     if (plr == NULL) {
          return(0);
     }

     /* a spell in the first slot counts even if nothing follows it */
     if (plr->spellbook[0] != 0) {
          nused=1;
     }
     for (i=0 ; i < plr->nspellslots-1 && swaps < 500 ; i++) {
          /* (never true: the loop's i++ has already turned -1 into 0) */
          if (i == -1) {
               i=0;
          }

          /* only a pair of two filled slots can be compared */
          if (plr->spellbook[i] != 0 && plr->spellbook[i+1] != 0) {
               if (i+1 > nused) {
                    nused=i+1;
               }
               spl1=get_spell_data(plr->spellbook[i]);
               spl2=get_spell_data(plr->spellbook[i+1]);
               if (spl1 != NULL && spl2 != NULL) {
                    /*
                    Out of order when the second spell needs a lower
                    level, or the same level and its name sorts first.
                    Swap the two and start over from slot 0 (i=-1
                    becomes 0 at the loop's i++).
                    */
                    if (spl2->level < spl1->level
                     || (spl2->level == spl1->level
                      && strcmp(spl2->name,spl1->name) < 0)) {
                         tmp=plr->spellbook[i];
                         plr->spellbook[i]=plr->spellbook[i+1];
                         plr->spellbook[i+1]=tmp;
                         i=-1;
                         swaps++;
                    }
               }
          }
     }
     return(nused);
}

/*
The SPELLS and POWERS commands (CMD_SPELLS, CMD_POWERS; called by the
command dispatcher handle_commands() in LJNCMDS, by the user polling
routine in LJNGAME and by the sysop command in LJNCMDB).  Lists the
spells in the character's spellbook, sorted by level and name, with
their level,
mana (or kai) cost, short command name and full name.  Kai classes
(class magery MAGERY_KAI) must use POWERS and everyone else SPELLS;
the wrong command only gets an explanation.  A spellbook entry whose
spell no longer exists in WCCSPELS is cleared on the way.  The text
goes to the user on the current channel (usrnum).
*/
void EXPORT
display_users_spells(              /* list a character's spells or powers  */
int usernum,                       /*   channel of the character to list   */
int cmd)                           /*   CMD_SPELLS or CMD_POWERS           */
{
     struct player *plr;           /* the character                        */
     struct spell *spl;            /* the spell in the current slot        */
     int i;                        /* spellbook slot                       */
     int cnt;                      /* spells listed so far                 */
     struct class *cls;            /* the character's class                */
#ifndef GCWINNT

#endif
     plr=get_player(usernum);
     cnt=0;
     if (plr == NULL) {
          return;
     }
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
#ifndef GCWINNT

#endif
     /* kai users list powers, everyone else lists spells */
     switch (cmd) {
     case CMD_SPELLS:
     default:
          if (cls->magery == MAGERY_KAI) {
               prf(ANSI_CLRLINE);
               prf("You may not list your spells. You are KAI! You must "
                   "list your powers.\r");
               tell_user(usrnum);
               /* (sic) no setmbk() precedes this rstmbk() here */
               rstmbk();
               return;
          }
          break;
     case CMD_POWERS:
          if (cls->magery != MAGERY_KAI) {
               prf(ANSI_CLRLINE);
               prf("You may not list your powers. You are not KAI! You must "
                   "list your spells.\r");
               tell_user(usrnum);
               /* (sic) here too, rstmbk() without a setmbk() */
               rstmbk();
               return;
          }
          break;
     }
#ifndef GCWINNT

#endif
     /* put the book in order, then list every spell that still exists */
     sort_spell_list(plr);
     for (i=0 ; i < plr->nspellslots ; i++) {
          if (plr->spellbook[i] == 0) {
               continue;
          }
          spl=get_spell_data(plr->spellbook[i]);
          if (spl == NULL) {
               /* the spell is gone from WCCSPELS: forget it */
               plr->spellbook[i]=0;
               continue;
          }
#ifndef GCWINNT

#endif
          /* before the first spell: the heading and column titles */
          if (cnt == 0) {
               prf(ANSI_CLRLINE ANSI_WHITE);
               prf("You have the following %s:\r",
                   cmd == CMD_SPELLS ? "spells" : "powers");
               prf("%sLevel %4.4s Short Spell Name\r",ANSI_MAGENTA,
                   cmd == CMD_SPELLS ? "Mana" : "Kai ");
               prf(ANSI_FGCYAN);
#ifdef GCWINNT
               prf("%3d   %-4d %4.4s  %-30.30s\r",spl->level,spl->mana,
                   spl->shortnm,spl->name);
#endif
          }
#ifdef GCWINNT
          else {
               prf("%3d   %-4d %4.4s  %-30.30s\r",spl->level,spl->mana,
                   spl->shortnm,spl->name);
          }
#else
          prf("%3d   %-4d %4.4s  %-30.30s\r",spl->level,spl->mana,
              spl->shortnm,spl->name);
#endif
          cnt++;
     }
     if (cnt > 0) {
          prf("\r");
     }
     else {
          prf("You have no %s.\r",cmd == CMD_SPELLS ? "spells" : "powers");
     }
     tell_user(usrnum);
}

/*
The PROFILE command (CMD_PROFILE; called by handle_commands() in
LJNCMDS, by the user polling routine in LJNGAME and by the sysop command
in LJNCMDB).  Shows the character's play time and its personal
options (those the SET command changes *(inferred)*): display mode,
status line, broadcast channel, talking speed, follow mode, attack
interrupts, receiving items, evil warnings, telepaths, entrance
messages, gossip and auction (with their rate limits), gang member
view (gang members only), keeping experience on death, message level,
paging, talking responses, message style and colour palette.  It adds
a warning when no suicide password is set, and for a sysop the sysop
access line and, when the module runs in development mode, the sysop's
debug setting.  The texts are sent to the user on the current channel
(usrnum).
*/
void EXPORT
display_profile(                   /* PROFILE: show a character's options  */
int usernum)                       /*   channel of the character to show   */
{
     struct player *plr;           /* the character                        */

     plr=get_player(usernum);
     if (plr == NULL) {
          return;
     }

     /* MajorMUD's message file is current until rstmbk() at the end */
     setmbk(mudmb);
     prf(ANSI_NORMAL ANSI_CLRLINE);

     /*
     Total play time: the minutes of earlier logins plus this login's
     time counter, which runs at two counts a minute *(inferred from the
     halving)*.
     */
     prf("Life for this char  %s minutes\r",
         spr("%lu",plr->sesstime/2+plr->lifemins));
     prf("Display Mode:       %s\r",plr->verbose ? "Verbose" : "Brief");

     /* status line: 1 on, 2 full, 0 off, anything else a custom line */
     prf("Statusline:         %s\r",
         plr->statline == 1 ? "On" : plr->statline == 2 ? "Full"
         : plr->statline == 0 ? "Off" : ustate[usernum].statline);
     prf("Broadcast Channel:  %d\r",plr->bchannel);
     prf("Talking speed:      %s\r",plr->fasttalk ? "Fast" : "Slow");

     /* the option bits of player.settings */
     prf("Follow Mode:        %s\r",
         (plr->settings&PS_BLINDFOLLOW) ? "Blind" : "Normal");
     prf("Attack Interrupts:  %s\r",
         (plr->settings&PS_ATKINTERRUPT) ? "On" : "Off");
     prf("Receive Items:      %s\r",
         (plr->settings&PS_NORECEIVE) ? "Disabled" : "Enabled");
     prf("Warn on Evil:       %s\r",
         (plr->settings&PS_EVILWARN) ? "Yes" : "No");
     prf("Allow Telepaths:    %s\r",
         (plr->settings&PS_NOTELEPATH) ? "No" : "Yes");

     /* the option bits of player.flags, with the gossip/auction limits */
     prf("Block Entrance Msg: %s\r",
         (plr->flags&PF_NOENTRYMSG) ? "Yes" : "No");
     prf("Allow Gossip:       %s (%d every 3 seconds)\r",
         (plr->flags&PF_NOGOSSIP) ? "No" : "Yes",plr->gossmax);
     prf("Allow Auction:      %s (%d every 3 seconds)\r",
         (plr->flags&PF_NOAUCTION) ? "No" : "Yes",plr->auctmax);

     /* only gang members can choose how the gang list is shown */
     if (plr->gang[0] != '\0') {
          prf("View gang members:  %s\r",
              (plr->flags&PF_GANGONLINE) ? "Online" : "All");
     }

     /* keeping experience on death can be switched off by the sysop */
     prf("Keep some exp:      %s",
         (plr->settings&PS_KEEPEXP) ? "Yes" : "No");
     if (!keepexp) {
          prf("(Disabled on this system)");
     }
     prf("\r");
     prf("Messages:           %s\r",
         plr->msglevel == MLV_HIGH ? "High"
         : plr->msglevel == MLV_MEDIUM ? "Medium" : "Low");
     prf("Paging:             %s (%d every 3 seconds)\r",
         plr->paging ? "Ok" : "Off",plr->pagemax);
     prf("Talking Responses:  %s\r",
         (plr->settings&PS_BRIEFTALK) ? "Brief" : "Verbose");
     prf("Style:              %s\r",
         (plr->settings&PS_TECHNICAL) ? "Technical" : "Fantasy");
     prf("Colour Palette:     %d\r",plr->palette);

     /* a reminder when the character has no suicide password */
     if (plr->suicpw[0] == '\0') {
          prf(ANSI_LTREDBLK);
          prf("You do not have a suicide password set.\r");
     }

     /* sysops also see their access and, in development mode, debug */
     if (uflags[usernum].sysop) {
          prf(ANSI_LTREDBLK);
          prf("SYSOP ACCESS ENABLED\r");
          if (devmode) {
               prf("Debug:              %s\r",
                   uflags[usernum].debug
                   ? (uflags[usernum].debug == DBG_PARTIAL ? "Partial" : "On")
                   : "Off");
          }
     }
     tell_user(usrnum);
     rstmbk();
}

/*
Returns a reversed copy of a string ("1234567" gives "7654321").  The
copy is kept in this function's own 100-byte buffer, so it stays valid
only until the next call, and the string must be shorter than 100
characters.  Used twice by format_number_with_commas().
*/
STATIC char *
reverse_string(                    /* reversed copy of a string            */
char *str)                         /*   the string to reverse              */
{
     int i;                        /* position in the copy                 */
     int len;                      /* length of the string                 */
     int j;                        /* position in the original, backwards  */

     len=strlen(str);

     /* start from an empty buffer (the compiler makes this a rep stosw) */
     for (i=0 ; i < sizeof(revbuf) ; i++) {
          revbuf[i]='\0';
     }

     /* copy the characters from the last one back to the first */
     for (i=0,j=strlen(str)-1 ; i < len ; i++,j--) {
          revbuf[i]=str[j];
     }
     return(revbuf);
}

/*
Formats a number with commas between the groups of three digits, for
example 1234567 as "1,234,567".  The digits are written out, reversed,
copied with a comma after every third digit (except after the last),
and reversed back.  The result lives in this function's own buffer
and stays valid until the next call.  Its only user is the bank
display, display_bank_balance() (call at 11:802D).
*/
STATIC char *
format_number_with_commas(         /* "1234567" -> "1,234,567"             */
unsigned long number)              /*   the number to format               */
{
     unsigned i;                   /* position in the reversed digits      */
     int j;                        /* position in the result               */
     char rev[100];                /* the digits, last digit first         */
     char digits[100];             /* the digits in normal order           */

     sprintf(digits,"%lu",number);
     sprintf(rev,"%s",reverse_string(digits));

     /* start from an empty result (the compiler makes this a rep stosw) */
     for (i=0 ; i < sizeof(commabuf) ; i++) {
          commabuf[i]='\0';
     }

     /*
     Copy the reversed digits, adding a comma after every third one as
     long as more digits follow.
     */
     for (i=0,j=0 ; i < strlen(rev) ; i++,j++) {
          commabuf[j]=rev[i];
          if ((i+1)%3 == 0 && strlen(rev) > i+1) {
               j++;
               commabuf[j]=',';
          }
     }

     /* turn the result the right way round again */
     sprintf(commabuf,"%s",reverse_string(commabuf));
     return(commabuf);
}

/*
Shows a character's account at one bank: the bank's name and number,
then the money on deposit, both in copper farthings (the unit balances
are kept in) and converted to gold crowns at 100 copper to the crown
(a fixed 100 in the code, not the sysop's conversion rates), with
commas, e.g.

  On deposit: 123456 copper farthings [1,234.56 gold crowns]

Called by the BANKBOOK command (cmd_bankbook, LJNCMDB) and by the
list of all accounts, display_users_bankbooks() (LJNBUFF).  Nothing is
shown when the shop is not a bank or the character has no account
there.
*/
void EXPORT
display_bank_balance(              /* show the balance at one bank         */
unsigned long shopnum,             /*   the bank (WCCSHOPS shop number)    */
int usernum)                       /*   channel of the account holder      */
{
     struct player *plr;           /* the account holder                   */
     struct shop *shp;             /* the bank                             */
     struct bankbook *bk;          /* the account record                   */
#ifndef GCWINNT

#endif
     plr=get_player(usernum);
     shp=get_shop_data(shopnum);
#ifdef GCWINNT
     if (shp == NULL || plr == NULL || shp->type != SHOP_BANK) {
          return;
     }
     bk=get_bankbook_data(plr->userid,shopnum);
     if (bk != NULL) {
          prf(ANSI_CLRLINE);
          prf("Your balance at %s (#%s) is:\r",shp->name,
              spr("%lu",shopnum));
          /*
          The balance in copper, then in gold: whole crowns with
          commas, a point, and the copper left over as two digits.
          (sic) "%02d" is given an unsigned long; the value is below
          100, so the low word printed is right and the high word
          is simply not used.
          */
          prf("On deposit: %s %s [%s%s.%s %s%s]\r",
              spr("%lu",bk->balance),
              proper_currency_name(bk->balance,CUR_COPPER),
              ANSI_WHITE,
              format_number_with_commas(bk->balance/100),
              spr("%02d",bk->balance-(bk->balance/100)*100),
              ANSI_RESET,
              proper_currency_name(bk->balance,CUR_GOLD));
          tell_user(usrnum);
#else
     if (shp != NULL && plr != NULL && shp->type == SHOP_BANK) {
          bk=get_bankbook_data(plr->userid,shopnum);
          if (bk != NULL) {
               prf(ANSI_CLRLINE);
               prf("Your balance at %s (#%s) is:\r",shp->name,
                   spr("%lu",shopnum));

               /*
               The balance in copper, then in gold: whole crowns with
               commas, a point, and the copper left over as two digits.
               (sic) "%02d" is given an unsigned long; the value is below
               100, so the low word printed is right and the high word
               is simply not used.
               */
               prf("On deposit: %s %s [%s%s.%s %s%s]\r",
                   spr("%lu",bk->balance),
                   proper_currency_name(bk->balance,CUR_COPPER),
                   ANSI_WHITE,
                   format_number_with_commas(bk->balance/100),
                   spr("%02d",bk->balance-(bk->balance/100)*100),
                   ANSI_RESET,
                   proper_currency_name(bk->balance,CUR_GOLD));
               tell_user(usrnum);
          }
#endif
     }
}

/*
Describes a spell, for LOOK {spell} (cmd_look, LJNCMDA): its name with
its short command name in brackets, when it has one, then its two
description lines, when present.  The text is only formatted here; the
caller sends it.
*/
void EXPORT
display_spell_desc(                /* describe a spell (LOOK {spell})      */
unsigned long spellnum)            /*   the spell (WCCSPELS number)        */
{
     struct spell *spl;            /* the spell                            */

     spl=get_spell_data(spellnum);
     if (spl != NULL) {
          prf(ANSI_CLRLINE);
          if (spl->shortnm[0] != '\0') {
               prf("%s (%s):\r",spl->name,spl->shortnm);
          }
          else {
               prf("%s:\r",spl->name);
          }
          if (spl->descs[0][0] != '\0') {
               prf("%s\r",spl->descs[0]);
          }
          if (spl->descs[1][0] != '\0') {
               prf("%s\r",spl->descs[1]);
          }
     }
}

/*
The PARTY command (CMD_PARTY, called by handle_commands() in LJNCMDS).
Shows who the character follows, the members of the travel party and,
last, the character's own line.  Each line gives the member's name and
class, the mana (or kai) and hit points left in percent, the markers P
(poisoned) and R (resting) or M (meditating), and the rank in the
group (front, back or middle).

A member is listed as "[Invited]" when it has been invited but has not
joined: neither of the two follows the other and they do not share a
leader, or neither of them follows anybody at all.

On the way it tidies the group: a leader channel whose player is gone
is cleared, as is a member slot whose player is gone or has left the
game.  A character with nobody in the party is told so, and its group
rank is reset.  The texts go to the channel given (usernum), except
the "not in a party" line, which goes to the current channel (usrnum).
*/
void EXPORT
display_party(                     /* PARTY: list the travel party         */
int usernum)                       /*   channel of the character           */
{
     struct player *plr;           /* the character                        */
     struct player *tplr;          /* its leader, then each member         */
     struct class *cls;            /* a member's class (kai or mana)       */
     int i;                        /* member slot, 0..NGROUP-1             */
     char first;                   /* nobody listed yet: heading due       */
     int hppct;                    /* hit points left, percent             */
     int manapct;                  /* mana or kai left, percent; 0 = none  */
#ifndef GCWINNT

#endif
     plr=get_player(usernum);
     first=1;
     if (plr == NULL) {
          return;
     }
     prf(ANSI_CLRLINE);
#ifndef GCWINNT

#endif
     /* who the character follows (leader is a channel number, -1 none) */
     if (plr->leader != -1) {
          tplr=get_player(plr->leader);
          if (tplr != NULL) {
               prf(ANSI_BOLD ANSI_FGCYAN);
               prf("You are following %s.\r",tplr->firstname);
               tell_user(usernum);
          }
          else {
               /* the leader's channel is empty now: forget it */
               plr->leader=-1;
          }
     }
#ifndef GCWINNT

#endif
     /* the other members (channel numbers, -1 for an empty slot) */
     for (i=0 ; i < NGROUP ; i++) {
          if (plr->group[i] == -1) {
               continue;
          }
          tplr=get_player(plr->group[i]);
          if (tplr != NULL && user_is_in_game(plr->group[i])) {
               if ((tplr->leader != plr->leader && tplr->leader != usernum
                 && plr->leader != plr->group[i])
                || (plr->leader == -1 && tplr->leader == -1)) {
                    /* invited, but not following yet */
                    if (first) {
                         first=0;
                         prf(ANSI_GREY);
                         prf("The following people are in your travel "
                             "party:\r");
#ifdef GCWINNT
                         prf("  %-30.30s %-12.12s [Invited]\r",
                             spr("%s %s",tplr->firstname,tplr->lastname),
                             spr("(%s)",get_class_name(tplr->class)));
                         tell_user(usernum);
#endif
                    }
#ifdef GCWINNT
                    else {
                         prf("  %-30.30s %-12.12s [Invited]\r",
                             spr("%s %s",tplr->firstname,tplr->lastname),
                             spr("(%s)",get_class_name(tplr->class)));
                         tell_user(usernum);
                    }
#else
                    prf("  %-30.30s %-12.12s [Invited]\r",
                        spr("%s %s",tplr->firstname,tplr->lastname),
                        spr("(%s)",get_class_name(tplr->class)));
                    tell_user(usernum);
#endif
               }
               else {
                    /* a member: hit points and mana as percentages */
                    hppct=(tplr->hp*100L)/tplr->maxhp;
                    if (tplr->maxmana > 0) {
                         manapct=(tplr->mana*100L)/tplr->maxmana;
                    }
                    else {
                         manapct=0;
                    }
                    if (first) {
                         first=0;
                         prf(ANSI_GREY);
                         prf("The following people are in your travel "
                             "party:\r");
                    }
                    prf("  %-30.30s %-12.12s",
                        spr("%s %s",tplr->firstname,tplr->lastname),
                        spr("(%s)",get_class_name(tplr->class)));
#ifndef GCWINNT

#endif
                    /* K for kai classes, M for mana; blank if neither */
                    if (manapct != 0) {
                         cls=get_class_data(tplr->class);
                         prf(" [%c:%3.3s%%]",
                             cls != NULL && cls->magery == MAGERY_KAI
                             ? 'K' : 'M',spr("%d",manapct));
                    }
                    else {
                         prf("         ");
                    }
#ifndef GCWINNT

#endif
                    /* P poisoned; R resting or M meditating; the rank */
                    prf(" [H:%3.3s%%]%c%c%s\r",spr("%d",hppct),
                        tplr->poison != 0 ? 'P' : ' ',
                        (tplr->status&ST_RESTING) ? 'R'
                        : (tplr->status2&ST2_MEDITATING) ? 'M' : ' ',
                        tplr->rank == 1 ? " - Frontrank"
                        : tplr->rank == 2 ? " - Backrank" : " - Midrank");
                    tell_user(usernum);
               }
          }
          else {
               /* the member is gone or has left the game: free the slot */
               plr->group[i]=-1;
          }
     }
#ifndef GCWINNT

#endif
     /* nobody listed: not in a party, so no rank either */
     if (first) {
          prf(ANSI_LTRED);
          prf("You are not in a party at the present time.\r");
          tell_user(usrnum);
          plr->rank=0;
     }
#ifndef GCWINNT

#endif
     /* last, the character's own line, in the same form */
     hppct=(plr->hp*100L)/plr->maxhp;
     if (plr->maxmana > 0) {
          manapct=(plr->mana*100L)/plr->maxmana;
     }
     else {
          manapct=0;
     }
     prf("  %-30.30s %-12.12s",spr("%s %s",plr->firstname,plr->lastname),
         spr("(%s)",get_class_name(plr->class)));
     if (manapct != 0) {
          cls=get_class_data(plr->class);
          prf(" [%c:%3.3s%%]",
              cls != NULL && cls->magery == MAGERY_KAI ? 'K' : 'M',
              spr("%d",manapct));
     }
     else {
          prf("         ");
     }
     prf(" [H:%3.3s%%]%c%c%s\r",spr("%d",hppct),
         plr->poison != 0 ? 'P' : ' ',
         (plr->status&ST_RESTING) ? 'R'
         : (plr->status2&ST2_MEDITATING) ? 'M' : ' ',
         plr->rank == 1 ? " - Frontrank"
         : plr->rank == 2 ? " - Backrank" : " - Midrank");
     tell_user(usernum);
}

/*
LOOK at a kind of coin (cmd_look, LJNCMDA): when the word names a
currency ("copper farthings", "gold crowns", ...), the coin's
description is shown to the user on the given channel.  The word is
looked up with match_string() and exact set to 0, so the full name is
not required.  Returns 1 when the word was a currency, 0 when it was
not (so the caller can try other things).
*/
char EXPORT                        /*   returns 1 if a coin was described  */
display_coin_description(          /* LOOK at a kind of coin               */
int usernum,                       /*   channel of the player looking      */
char *word)                        /*   the word typed after LOOK          */
{
     int cur;                      /* the currency named, CUR_ value       */

     cur=match_string(word,currnames,0);
     if (cur != -1) {
          /*
          The description is used as a format with the currency's name
          as its argument: only the sysop-named fifth currency's text
          has a %s (coindescs[], LJNTABLE).
          */
          prf("%s\r",spr(coindescs[cur],currnames[cur]));
          tell_user(usernum);
          return(1);
     }
     return(0);
}

/*
LOOK at an item for sale (cmd_look, LJNCMDA): when the player stands
in a shop and the word names an item that the shop sells and has in
stock, the item is described (display_item_desc()).  Returns 1 when
the word was dealt with: the item was described, or the name matched
several items of the shop (get_shop_item_from_name() has then collected
the choices with add_multiple_option(), seg2:7B28 *(inferred)*).
Returns 0 otherwise, so that the caller can look for something else of
that name.
*/
char EXPORT                        /*   returns 1 if the look was handled  */
display_item_in_shop(              /* LOOK at an item a shop sells         */
int usernum,                       /*   channel of the player looking      */
char *itemname)                    /*   the item name typed                */
{
     struct player *plr;           /* the player                           */
     struct room *rm;              /* the room the player is in            */
     struct shop *shp;             /* the shop of that room                */
     struct item *itm;             /* the item named                       */
     int cnt;                      /* items whose names matched            */

     plr=get_player(usernum);
     if (plr == NULL) {
          return(0);
     }

     /* only a shop room has goods to look at */
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL || rm->type != ROOM_SHOP) {
          return(0);
     }
     shp=get_shop_data(rm->shopnum);
     if (shp == NULL) {
          return(0);
     }

     /* find the item by name among the goods of the shop */
     itm=get_shop_item_from_name(itemname,shp,&cnt);
     if (itm == NULL) {
          /* several matches: already reported, so handled; none: not */
          if (cnt > 0) {
               return(1);
          }
          return(0);
     }
     else if (item_is_in_stock(itm->number,shp)) {
          display_item_desc(itm->number);
     }
     else {
          /* sold out: as if the shop did not sell it */
          return(0);
     }
     return(1);
}

/*
A sysop debugging aid: lists by name the flag bits set in the parameter
of a Hidden exit (room.exitpar1s), e.g. "FLAG_PASSABLE FLAG_BLOCKED_2",
and sends the line to the user on the current channel.  Called by the
room action code, run_room_exit_action() (LJNSUPP), after an action
has changed such an exit, and only while the user has the sysop debug
mode on (uflags[usrnum].debug, tested at 25:1B25).
*/
void EXPORT
display_hidden_exit_status(        /* list a Hidden exit's flags by name   */
unsigned long flags)               /*   the exit's flags (EXF_ bits)       */
{
     /* the exit can be walked through */
     if (flags&EXF_PASSABLE) {
          prf("FLAG_PASSABLE ");
     }
     /* it stays unseen until somebody searches for it */
     if (flags&EXF_NEEDSEARCH) {
          prf("FLAG_NEED_SEARCH ");
     }
     /* a search found it; shown until the background hides it again */
     if (flags&EXF_VISSEARCHED) {
          prf("FLAG_VISIBLE_SEARCHED ");
     }
     /* it is shown, but cannot be used */
     if (flags&EXF_VISBLOCKED) {
          prf("FLAG_VISIBLE_BLOCKED ");
     }
     /*
     The ten "blocked" bits: BLOCKED_1..n are set together when the exit
     is blocked again (n from exitpar2s); see EXF_BLOCKED1.
     */
     if (flags&EXF_BLOCKED1) {
          prf("FLAG_BLOCKED_1 ");
     }
     if (flags&EXF_BLOCKED2) {
          prf("FLAG_BLOCKED_2 ");
     }
     if (flags&EXF_BLOCKED3) {
          prf("FLAG_BLOCKED_3 ");
     }
     if (flags&EXF_BLOCKED4) {
          prf("FLAG_BLOCKED_4 ");
     }
     if (flags&EXF_BLOCKED5) {
          prf("FLAG_BLOCKED_5 ");
     }
     /* the upper five "blocked" bits */
     if (flags&EXF_BLOCKED6) {
          prf("FLAG_BLOCKED_6 ");
     }
     if (flags&EXF_BLOCKED7) {
          prf("FLAG_BLOCKED_7 ");
     }
     if (flags&EXF_BLOCKED8) {
          prf("FLAG_BLOCKED_8 ");
     }
     if (flags&EXF_BLOCKED9) {
          prf("FLAG_BLOCKED_9 ");
     }
     if (flags&EXF_BLOCKED10) {
          prf("FLAG_BLOCKED_10 ");
     }
     /*
     Bits 0x4000 and up have no name and are not listed.  End the line
     with a line feed and send it.
     */
     prf("\n");
     tell_user(usrnum);
}

/*
Shows a long text from WCCTEXT (the sysop-written texts that rooms,
items, monsters and actions refer to by number) to the user on the
current channel.  One text can span several records: they share the
text number and carry part numbers 0, 1, 2, ..., and are read in that
order (at most 100) until a part is missing.  Output is paged (page
mode with a "Hit any key to continue..." prompt) and word-wrapped at
79 columns.

When arg is given, each part is used as a printf format with arg as
its argument, so a text can contain a %s for a name; otherwise the
text is printed as it is.  A final carriage return is added when the
text does not end with one.  Returns the link field of the first
part (another text block number, 0 for none), for callers that chain
texts.  Called by ask_monster_a_question() (LJNUTIL), the sysop
command (LJNCMDB), perform_matched_action() (LJNSPEC) and other
display routines of this file.
*/
long EXPORT                        /*   returns the first part's link      */
#ifdef GCWINNT
display_LONG_text(                 /* show a WCCTEXT text to the user      */
long textnum,                      /*   text block number                  */
char *arg)                         /*   argument for a %s in it, or NULL   */
#else
display_long_text(                 /* show a WCCTEXT text to the user      */
long textnum,                      /*   text block number                  */
char *arg)                         /*   argument for a %s in it, or NULL   */
#endif
{
     char done;                    /* stop reading parts                   */
     struct textblk *tb;           /* record buffer                        */
     int cnt;                      /* parts read so far (limit 100)        */
     char endcr;                   /* the last part ended with a CR        */
     long link;                    /* link field of the first part         */

     done=0;
     tb=allocate_text_block();
     cnt=0;
     endcr=0;
     link=0L;

     /* the key to look for: this text, part 0 */
     tb->number=textnum;
     tb->part=0;

     /*
     Page mode (GSBL btuxnf()): any key resumes, Ctrl-S (19) pauses, and
     the negative xoff selects page mode with 22-line pages and the
     prompt below at each page break.  Word wrap at 79 columns.
     */
     btuxnf(usrnum,0,-19,22,"Hit any key to continue...");
     btutsw(usrnum,WRAPCOLS);
#ifdef GCWINNT
     dfaSetBlk(textbb);
#else
     setbtv(textbb);
#endif
     prf(ANSI_CLRLINE ANSI_GREEN);
     while (!done && cnt < 100) {
          cnt++;

          /* the next part: first record at or after (part, number) */
#ifdef GCWINNT
          if (dfaAcqGE(tb,tb,0)) {
#else
          if (agebtv(tb,tb,0)) {
#endif
               /* the stored text is encoded; make it readable */
               decode_text_block(tb);
               if (tb->number == textnum) {
                    if (link == 0L) {
                         link=tb->link;
                    }
                    endcr=0;
                    if (arg != NULL) {
                         prf(tb->text,arg);
                    }
                    else {
                         prf("%s",tb->text);
                    }

                    /* did this part end its last line? */
                    if (prfptr[-1] == '\r') {
                         endcr=1;
                    }
                    tell_user(usrnum);
                    tb->part++;
               }
               else {
                    /* the record found belongs to another text: done */
                    done=1;
               }
          }
          else {
               /* no more records */
               done=1;
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif

     /* end the last line, then back to normal output */
     if (!endcr) {
          prf("\r");
          tell_user(usrnum);
     }
     btutsw(usrnum,0);
     free_text_block(tb);
     return(link);
}

#ifdef GCWINNT
/*
The same as display_LONG_text(), but the WCCTEXT text goes to everyone
in a room instead of to one user: each part is sent with tell_room()
to all players in the room (nobody excepted, blinded players too).
A part that ends its last line (CR or LF) is followed by each
listener's prompt.  There is no page mode here.  Returns the link
field of the first part.  Called by perform_matched_action() (LJNSPEC)
for actions whose text the whole room sees.
*/
#else
/*
The same as display_long_text(), but the WCCTEXT text goes to everyone
in a room instead of to one user: each part is sent with tell_room()
to all players in the room (nobody excepted, blinded players too).
A part that ends its last line (CR or LF) is followed by each
listener's prompt.  There is no page mode here.  Returns the link
field of the first part.  Called by perform_matched_action() (LJNSPEC)
for actions whose text the whole room sees.
*/
#endif
long EXPORT                        /*   returns the first part's link      */
#ifdef GCWINNT
display_LONG_text_to_room(         /* show a WCCTEXT text to a whole room  */
unsigned long roomnum,             /*   the room                           */
unsigned long mapnum,              /*   its map                            */
long textnum,                      /*   text block number                  */
char *arg)                         /*   argument for a %s in it, or NULL   */
#else
display_long_text_to_room(         /* show a WCCTEXT text to a whole room  */
unsigned long roomnum,             /*   the room                           */
unsigned long mapnum,              /*   its map                            */
long textnum,                      /*   text block number                  */
char *arg)                         /*   argument for a %s in it, or NULL   */
#endif
{
     char done;                    /* stop reading parts                   */
     struct textblk *tb;           /* record buffer                        */
     int cnt;                      /* parts read so far (limit 100)        */
     char endcr;                   /* the last part ended its line         */
     long link;                    /* link field of the first part         */

     done=0;
     tb=allocate_text_block();
     cnt=0;
     endcr=0;
     link=0L;

     /* the key to look for: this text, part 0 */
     tb->number=textnum;
     tb->part=0;
#ifdef GCWINNT
     dfaSetBlk(textbb);
#else
     setbtv(textbb);
#endif
     prf(ANSI_CLRLINE ANSI_GREEN);
     while (!done && cnt < 100) {
          cnt++;

          /* the next part: first record at or after (part, number) */
#ifdef GCWINNT
          if (dfaAcqGE(tb,tb,0)) {
#else
          if (agebtv(tb,tb,0)) {
#endif
               /* the stored text is encoded; make it readable */
               decode_text_block(tb);
               if (tb->number == textnum) {
                    if (link == 0L) {
                         link=tb->link;
                    }
                    endcr=0;
                    if (arg != NULL) {
                         prf(tb->text,arg);
                    }
                    else {
                         prf("%s",tb->text);
                    }

                    /* a part that ends its line gets the prompts */
                    if (prfptr[-1] == '\r' || prfptr[-1] == '\n') {
                         endcr=1;
                    }
                    tell_room(mapnum,roomnum,-1,-1,TRN_ALWAYS,TRB_ALL,
                              endcr ? TELL_PROMPT : TELL_NOPROMPT,
                              TELL_NOCOLOR);
                    tb->part++;
               }
               else {
                    /* the record found belongs to another text: done */
                    done=1;
               }
          }
          else {
               /* no more records */
               done=1;
          }
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif

     /* end the last line, with the prompts */
     if (!endcr) {
          prf("\r");
          tell_room(mapnum,roomnum,-1,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                    TELL_NOCOLOR);
     }

#ifdef GCWINNT
     /*
     (sic) Word wrap is switched off for the current user although this
     function never switched it on (display_LONG_text() does); harmless.
     */
#else
     /*
     (sic) Word wrap is switched off for the current user although this
     function never switched it on (display_long_text() does); harmless.
     */
#endif
     btutsw(usrnum,0);
     free_text_block(tb);
     return(link);
}

/*
Lists the members of a gang who are in the game right now: the BG/GB
(BROADGANG) command typed with no message, when the player has chosen
to see only members who are online (PF_GANGONLINE; the caller is
the command handler cmd_broadgang() in LJNCMDA).  The leader comes
first, marked "[Leader]" (or "[Leader - Offline]" when not in the
game), then the lieutenants who are online, then the other members
who are online.  The whole list is sent at once, followed by the
player's prompt.
*/
void EXPORT
display_online_gang_members(       /* list a gang's members who are online */
char *gangname,                    /*   name of the gang to list           */
int usernum)                       /*   channel that gets the list         */
{
     struct gang *gng;             /* the gang's record                    */
     struct player *plr;           /* the member being listed              */
     int i;                        /* channel being looked at              */
     int unum;                     /* the leader's channel, or -1          */

     gng=get_gang_data(gangname);
     if (gng == NULL) {
          return;
     }
     prf("%s members (online)\r",gng->name);
     tell_user(usernum);

     /* the leader first, by full name when in the game */
     unum=get_user_number(gng->leader,1); /* 1 = exact name match          */
     if (unum >= 0) {
          plr=get_player(unum);
          if (plr != NULL) {
               prf("%-29.29s  [Leader]\r",spr("%s %s",plr->firstname,
                   plr->lastname));
          }
          else {
               prf("%-29.29s  [Leader]\r",gng->leader);
          }
     }
     else {
          prf("%-29.29s  [Leader - Offline]\r",gng->leader);
     }
     tell_user(usernum);

     /* then every lieutenant of the gang who is in the game */
     for (i=0 ; i < nterms ; i++) {
          if (!user_is_in_game(i)) {
               continue;
          }
          plr=get_player(i);
          if (plr == NULL) {
               continue;
          }
          if (sameas(plr->gang,gng->name)
           && !sameas(plr->firstname,gng->leader)
           && (plr->flags&PF_LIEUTENANT)) {
               prf("%-29.29s  [Lieutenant]\r",spr("%s %s",plr->firstname,
                   plr->lastname));
               tell_user(usernum);
          }
     }

     /* then the ordinary members who are in the game */
     for (i=0 ; i < nterms ; i++) {
          if (!user_is_in_game(i)) {
               continue;
          }
          plr=get_player(i);
          if (plr == NULL) {
               continue;
          }
          if (sameas(plr->gang,gng->name)
           && !sameas(plr->firstname,gng->leader)
           && !(plr->flags&PF_LIEUTENANT)) {
               prf("%-29.29s\r",spr("%s %s",plr->firstname,plr->lastname));
               tell_user(usernum);
          }
     }
     prf_prompt(usernum);
     tell_user(usernum);
}

/*
Starts the paged list of all members of a gang, online or not: the
BG/GB (BROADGANG) command typed with no message (cmd_broadgang() in
LJNCMDA, unless the player wants online members only), and the sysop
command that shows a gang (cmd_sysop() in LJNCMDB).  Shows the gang's
name and member count, a note when the gang has been disbanded, and the
leader.  Then it sets up the paging state in the current player's
ustate[] entry: the gang's name as the filter, the member count as the
limit, and no saved position yet.  The player's input state becomes
SUBST_LISTING, so that a key press ends the list, and the first member
is shown at once; display_next_gang_member() shows the rest, one per
polling cycle.

The paging state is that of the current channel (usrnum), while the
heading goes to usernum; every caller passes usrnum.
*/
void EXPORT
display_gang_members(              /* start the paged list of a gang       */
char *gangname,                    /*   name of the gang to list           */
int usernum)                       /*   channel that gets the heading      */
{
     struct gang *gng;             /* the gang's record                    */
     struct player *plr;           /* the leader, when in the game         */
     int unum;                     /* the leader's channel, or -1          */

     gng=get_gang_data(gangname);
     if (gng == NULL) {
          return;
     }
     prf("%s members (%d)\r",gng->name,gng->members);
     if (gng->flags&GF_DISBANDED) {
          prf("This gang has been disbanded.\r");
     }
     tell_user(usernum);

     /* the leader first, by full name when in the game */
     unum=get_user_number(gng->leader,1); /* 1 = exact name match          */
     if (unum >= 0) {
          plr=get_player(unum);
          if (plr != NULL) {
               prf("%-29.29s - Online [Leader]\r",spr("%s %s",
                   plr->firstname,plr->lastname));
          }
          else {
               prf("%-29.29s - Online [Leader]\r",gng->leader);
          }
     }
     else {
          prf("%-29.29s          [Leader]\r",gng->leader);
     }
     tell_user(usernum);

     /*
     Set up the paging state: start at member 1 (the leader has been
     shown), stop after as many as the gang has members, list players
     whose gang is this one, starting from the lowest experience.
     */
     ustate[usrnum].listidx=1;
     ustate[usrnum].listmax=gng->members;
     ustate[usrnum].flags|=USF_GANGLIST;
     ustate[usrnum].listkey=0L;
     strcpy(ustate[usrnum].rptname,gng->name);

     /* a key press now ends the list; show the first member at once */
     usrptr->substt=SUBST_LISTING;
     display_next_gang_member();
}

/*
Shows the next line of a paged gang member list (the list is started
by display_gang_members()).  Called by the user polling routine in
LJNGAME while the current player's USF_GANGLIST flag is set.  It steps
through the character file (WCCUSERS) in experience order (key 2), one record
per call, remembering the Btrieve position in ustate[].listkey between
calls.  A character whose gang matches the list's gang name (kept in
ustate[].rptname) and who is not the leader (already shown) is listed
with "Online" when in the game and "[Lieutenant]" when a lieutenant.
The list ends at the end of the file, or once as many members as the
gang has have been counted; the player then gets the prompt back.
*/
void
display_next_gang_member(void)     /* show the next member of a gang list  */
{
     struct player *plr;           /* the character record read            */
     struct gang *gng;             /* the gang being listed                */
     int rc;                       /* 1 while there are records to read    */
#ifndef GCWINNT

#endif
     plr=(struct player *)recbuf;
#ifdef GCWINNT
     dfaSetBlk(userbb);
#else
     setbtv(userbb);

#endif
     /*
     Read the next character: the one with the lowest experience on the
     first call, otherwise re-read the record at the saved position and
     step to the next one in experience order.
     */
     if (ustate[usrnum].listkey == 0L) {
#ifdef GCWINNT
          rc=dfaAcqLock(plr,NULL,2,12,0); /* = dfaAcqLOLock(plr,2,0): lowest key   */
#else
          rc=obtbtvl(plr,NULL,2,12,0); /* = alobtvl(plr,2,0): lowest key   */
#endif
     }
     else {
#ifdef GCWINNT
          rc=dfaAcqAbs(plr,ustate[usrnum].listkey,2); /* back to saved spot   */
#else
          rc=aabbtv(plr,ustate[usrnum].listkey,2); /* back to saved spot   */
#endif
          if (rc != 0) {
#ifdef GCWINNT
               rc=dfaQueryNX(); /* step to the next key                        */
#else
               rc=qnxbtv(); /* step to the next key                        */
#endif
               if (rc != 0) {
#ifdef GCWINNT
                    dfaAbsRec(plr,2); /* read that record                     */
#else
                    gcrbtv(plr,2); /* read that record                     */
#endif
               }
          }
     }
#ifndef GCWINNT

#endif
     /* remember where we are for the next call */
     if (rc != 0) {
#ifdef GCWINNT
          ustate[usrnum].listkey=dfaAbs(); /* its file position            */
#else
          ustate[usrnum].listkey=absbtv(); /* its file position            */
#endif
     }
     if (rc != 0) {
          if (sameas(plr->gang,ustate[usrnum].rptname)) {
               gng=get_gang_data(ustate[usrnum].rptname);
               if (gng == NULL) {
                    /* (sic) returns without restoring the Btrieve file */
                    return;
               }
               /* a member other than the leader: count and show it */
               if (!sameas(plr->firstname,gng->leader)) {
                    ustate[usrnum].listidx++;
                    prf(ANSI_CLRLINE);
                    if (get_user_number(plr->firstname,1) != -1) {
                         prf("%-29.29s - Online ",spr("%s %s",
                             plr->firstname,plr->lastname));
                         if (plr->flags&PF_LIEUTENANT) {
                              prf("[Lieutenant]\r");
                         }
                         else {
                              prf("\r");
                         }
#ifdef GCWINNT
                         tell_user(usrnum);
#endif
                    }
                    else {
                         prf("%-29.29s ",spr("%s %s",plr->firstname,
                             plr->lastname));
                         if (plr->flags&PF_LIEUTENANT) {
                              prf("[Lieutenant]\r");
                         }
                         else {
                              prf("\r");
                         }
#ifdef GCWINNT
                         tell_user(usrnum);
#endif
                    }
#ifndef GCWINNT
                    tell_user(usrnum);
#endif
               }
          }
     }
#ifndef GCWINNT

#endif
     /* at the end of the file or of the gang: stop paging, prompt again */
     if (rc == 0 || ustate[usrnum].listidx >= ustate[usrnum].listmax) {
          ustate[usrnum].flags&=~USF_GANGLIST;
          usrptr->substt=SUBST_PLAYING;
          prf_prompt(usrnum);
          tell_user(usrnum);
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
The sysop's room debug display (a SYSOP command, cmd_sysop() in
LJNCMDB).  Shows everything the game keeps about one room: its number
and map, the monster area limits, the generation settings (level range,
monster group, generation monster), how many monsters it has now and
when the last one was killed, its controlling room (whose area count
applies), its specific monster and when that was last killed, its
flags, and the active monsters, visible, hidden and placed items it
holds.  For a room with a shop the pending restocks of that shop are
listed as well.  A room or map number of 0 means the room the sysop
is standing in.  Everything goes to usernum.
*/
void EXPORT
display_debug_room_stats(          /* sysop: show a room's internal data   */
unsigned long roomnum,             /*   room number, 0 = the sysop's room  */
unsigned long mapnum,              /*   map number, 0 = the sysop's map    */
int usernum)                       /*   the sysop's channel                */
{
     struct player *plr;           /* the sysop's character                */
     struct room *rm;              /* the room shown                       */
     struct room *ctlrm;           /* its controlling room                 */
     struct shop *shp;             /* the shop in the room                 */
     struct monster *kmon;         /* the room's specific monster          */
     int i;                        /* slot in a list of the room           */
     char found;                   /* 1 once a list has shown an entry     */

     plr=get_player(usernum);
     if (plr != NULL) {
          /* no room or map given: the room the sysop is standing in */
          rm=get_room_data(roomnum == 0L ? plr->room : roomnum,
                           mapnum == 0L ? plr->map : mapnum);
          if (rm != NULL) {
               /* number, area limits and monster generation settings */
               prf("Room %s  Map: %s\r",spr("%lu",rm->roomnum),
                   spr("%lu",rm->mapnum));
               prf("This room as Area: Max: %d  Current: %d\r",rm->areamax,
                   rm->areacount);
               prf("Min: %d Max: %d Group: %s by Number: %d\r",rm->minlevel,
                   rm->maxlevel,montypes[rm->mongroup],(int)rm->genmonster);
               prf("Room Max: %d  Current: %d  Last Killed: %s Delay: %d\r",
                   rm->maxmonsters,rm->nummonsters,
                   nctime(minutes_to_dos_time(rm->lastkill)),rm->regendelay);

               /* the controlling room, whose area limits apply */
               if (rm->ctlroom != 0L) {
                    prf("Controlling Room: %s\r",spr("%lu",rm->ctlroom));
                    ctlrm=get_room_data(rm->ctlroom,rm->mapnum);
                    if (ctlrm != NULL) {
                         prf("Current Area: Max: %d  Current: %d\r",
                             ctlrm->areamax,ctlrm->areacount);
                    }
               }
               else {
                    prf("No controlling room.\r");
               }

               /* the specific monster: alive/limit and its last death */
               if (rm->specmon != 0L) {
                    kmon=get_known_monster_data(rm->specmon);
                    if (kmon != NULL) {
                         prf("Specific Monster: %d-%s [%d/%d]",
                             (int)rm->specmon,kmon->name,kmon->curalive,
                             kmon->maxalive);
                         prf("Last Killed: %s %s (RG: %d)\r",
                             ncedat(kmon->killdate),nctime(kmon->killtime),
                             kmon->regenhrs);
                    }
               }

               /* the room's flags */
               if (rm->flags&RF_PROTECTED) {
                    prf("Protected\r");
               }
               if (rm->flags&RF_PATROL) {
                    prf("Patrollable\r");
               }
               if (rm->flags&RF_GANGHOUSE) {
                    prf("Ganghouse\r");
               }
               if (rm->flags&RF_SPECALIVE) {
                    prf("Specific Monster is Alive\r");
               }
               tell_user(usernum);
               clrprf();

               /* the active monsters in the room, by number */
               found=0;
               prf("Monsters: ");
               for (i=0 ; i < NROOMMONS ; i++) {
                    if (rm->monsters[i] != 0L) {
                         found=1;
                         prf("%s ",spr("%lu",rm->monsters[i]));
                    }
               }
               if (found) {
                    prf("\r");
               }
               else {
                    prf("None\r");
               }

               /* the visible items: number(extra copies) */
               found=0;
               prf("Items: ");
               for (i=0 ; i < NROOMITEMS ; i++) {
                    if (rm->items[i] != 0L) {
                         found=1;
                         prf("%d(%d) ",(int)rm->items[i],rm->itemcounts[i]);
                    }
               }
               if (found) {
                    prf("\r");
               }
               else {
                    prf("None\r");
               }

               /* the hidden items, the same way */
               found=0;
               prf("Hidden items: ");
               for (i=0 ; i < NHIDITEMS ; i++) {
                    if (rm->hiditems[i] != 0L) {
                         found=1;
                         prf("%d(%d) ",(int)rm->hiditems[i],rm->hidcounts[i]);
                    }
               }
               if (found) {
                    prf("\r");
               }
               else {
                    prf("None\r");
               }

               /* the placed items, a line only when there are any */
               found=0;
               for (i=0 ; i < NPLACED ; i++) {
                    if (rm->placed[i] != 0L) {
                         if (!found) {
                              prf("Placed items: ");
                         }
                         found=1;
                         prf("%d ",(int)rm->placed[i]);
                    }
               }
               if (found) {
                    prf("\r");
               }

               /* a shop of the usual types: list its pending restocks */
               if (rm->shopnum != 0L) {
                    shp=get_shop_data(rm->shopnum);
                    if (shp != NULL) {
                         /*
                         Gang shops and deed shops are left out; every
                         other type can have items waiting to restock.
                         */
                         switch (shp->type) {
                         default:
                              break;
                         case SHOP_GENERAL:
                         case SHOP_WEAPONS:
                         case SHOP_ARMOUR:
                         case SHOP_ITEMS:
                         case SHOP_SPELLS:
                         case SHOP_HOSPITAL:
                         case SHOP_TAVERN:
                         case SHOP_BANK:
                         case SHOP_TRAINING:
                         case SHOP_INN:
                         case SHOP_SPECIFIC:
                              display_all_restocking_required(rm->shopnum);
                              break;
                         }
                    }
               }
          }
          else {
               prf("Room error\r");
          }
     }
     else {
          prf("User error!\r");
     }
     tell_user(usernum);
}

/*
Knocks a character out: hit points have just dropped below zero (from
poison, a spell, a trap or a blow; called by the background cycle, the
combat, spell and monster files).  Any pending move is cancelled, the
character stops dragging anyone, stops resting and meditating, and the
room is told "<name> drops to the ground!" in grey on red, with a bell.
Either usernum (a channel) or, when usernum is -1, plr names the
character.  What happens next (bleeding, death) is left to the callers
and the background cycle *(inferred)*.
*/
void
knock_out_user(                    /* a character falls unconscious        */
int usernum,                       /*   channel, or -1 to use plr          */
struct player *plr)                /*   the character, when usernum is -1  */
{
     if (usernum != -1) {
          plr=get_player(usernum);
     }
     if (plr == NULL) {
          return;
     }

     /* stop whatever the character was doing */
     plr->movedir=-1;                   /* no pending move                 */
     plr->status&=~(ST_DRAGGING|ST_RESTING);
     plr->status2&=~ST2_MEDITATING;
     plr->dragging=-1;                  /* not dragging anyone             */

     /*
     Tell everyone in the room (no channel left out: -1, -1), with a
     bell, in grey on red; blinded players hear it too, and each gets
     the prompt again.
     */
     prf(ANSI_CLRLINE ANSI_GREY ANSI_BGRED);
     prf("%s drops to the ground!",plr->firstname);
     prf("\a");
     prf(ANSI_BGBLACK);
     prf("\r");
     tell_room(plr->map,plr->room,-1,-1,TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
               TELL_NOCOLOR);
}

/*
The WEALTH command (CMD_WEALTH, called by handle_commands() in
LJNCMDS).  Lists the coins the character carries, from the most
valuable to the least: runic (under the sysop's name for that
currency), platinum, gold, silver and copper, each with the proper
singular or plural name, separated by commas.  Then it shows the total
wealth converted to copper.  A character with no coins at all gets
"No money!".  Returns 1 when something was shown, 0 for no character.
*/
int
display_user_money(                /* WEALTH: list the coins carried       */
int usernum,                       /*   channel of the character           */
struct player *plr)                /*   the character                      */
{
     char found;                   /* 1 once a coin type has been listed   */

     found=0;
     if (plr == NULL) {
          return(0);
     }

     /* start the sentence in plain grey on black */
     prf(ANSI_CLRLINE);
     prf(ANSI_NORMAL);
     prf("You have ");

     /*
     Each kind of coin the character has, separated by commas.  Runic
     coins are named by the sysop's option text (usrcurnm), the others
     by proper_currency_name(), which picks singular or plural.
     */
     if (plr->runic > 0L) {
          prf("%s %s",spr("%lu",plr->runic),usrcurnm);
          found=1;
     }
     /* platinum pieces */
     if (plr->platinum > 0L) {
          if (found) {
               prf(", ");
          }
          prf("%s %s",spr("%lu",plr->platinum),
              proper_currency_name(plr->platinum,CUR_PLATINUM));
          found=1;
     }
     /* gold crowns */
     if (plr->gold > 0L) {
          if (found) {
               prf(", ");
          }
          prf("%s %s",spr("%lu",plr->gold),
              proper_currency_name(plr->gold,CUR_GOLD));
          found=1;
     }
     /* silver nobles */
     if (plr->silver > 0L) {
          if (found) {
               prf(", ");
          }
          prf("%s %s",spr("%lu",plr->silver),
              proper_currency_name(plr->silver,CUR_SILVER));
          found=1;
     }
     /* copper farthings */
     if (plr->copper > 0L) {
          if (found) {
               prf(", ");
          }
          prf("%s %s",spr("%lu",plr->copper),
              proper_currency_name(plr->copper,CUR_COPPER));
          found=1;
     }

     /* end the sentence and give the total in copper, or say there is none */
     if (found) {
          prf(".\r");
          prf("%sWealth: %s%s %s\r",ANSI_GREEN,ANSI_FGCYAN,
              spr("%lu",get_user_currency(usernum)),currnames[CUR_COPPER]);
     }
     else {
          prf("No money!\r");
     }
     tell_user(usernum);
     return(1);
}

/*
Starts the sysop's paged user report (a SYSOP command, cmd_sysop() in
LJNCMDB).  Mode 0 lists every character in the realm, mode 1 only those
who will not show in the TOPTEN list (left out by the sysop, or
immortal).  For mode 0 an optional filter limits the list to characters
whose user-id, first or last name contains it.  The heading goes to
usernum, and the paging state (mode, position, filter) is set up in
that channel's ustate[] entry.  The current user's input state becomes
SUBST_USER_REPORT, so that a key press stops the report, and the first
line is shown at once; display_next_reported_user() shows the rest,
one per polling cycle.
*/
void EXPORT
display_sysop_user_report(         /* sysop: start the paged user report   */
int usernum,                       /*   the sysop's channel                */
int mode,                          /*   0 all users, 1 not in TOPTEN       */
char *filter)                      /*   name filter for mode 0, or NULL    */
{
     /* the heading for the mode chosen */
     prf(ANSI_CLRLINE ANSI_GREY);
     switch (mode) {
     case 0:
     default:
          prf("Users of the Realm\r");
          break;
     case 1:
          prf("Users who will not show in topten\r");
          break;
     }
     prf("%-29.29s %-25.25s\r","Userid","GameID");
     tell_user(usernum);
     clrprf();

     /*
     Set up the paging state: the mode is kept in listmax, the list
     starts at the first character file record, and the filter (at most
     19 characters, always terminated) goes in rptname.
     */
     ustate[usernum].listmax=mode;
     ustate[usernum].listidx=0;
     ustate[usernum].flags|=USF_REPORT;
     ustate[usernum].listkey=0L;
     if (filter != NULL) {
          strncpy(ustate[usernum].rptname,filter,19);
     }
     else {
          /*
          No filter.  The original's literal here is two zero bytes
          (seg44:2D36-2D37), which fits "\0" rather than "" (inferred).
          */
          strcpy(ustate[usernum].rptname,"\0");
     }
     ustate[usernum].rptname[19]='\0';

     /* a key press now stops the report; show the first line at once */
     usrptr->substt=SUBST_USER_REPORT;
     display_next_reported_user();
}

/*
Shows the next line of the sysop's paged user report (the report is
started by display_sysop_user_report()).  Called by the user polling
routine in LJNGAME while the current user's USF_REPORT flag is set.  It
steps through the character file (WCCUSERS) in experience order (key 2),
one record per call, remembering the Btrieve position in
ustate[].listkey.
In mode 0 a character is listed when there is no filter or the filter
appears in its user-id, first or last name, with its gang.  In mode 1
it is listed only when it is kept out of the TOPTEN list
(PS_NOTOPTEN) or immortal, with "(Editted)" for an immortal.  At the
end of the file the report stops and the user gets the prompt back.
*/
void EXPORT
display_next_reported_user(void)   /* show the next line of a user report  */
{
     struct player *plr;           /* the character record read            */
     int rc;                       /* 1 while there are records to read    */

     plr=(struct player *)recbuf;
#ifdef GCWINNT
     dfaSetBlk(userbb);
#else
     setbtv(userbb);
#endif

     /*
     Read the next character: the one with the lowest experience on the
     first call, otherwise re-read the record at the saved position and
     step to the next one in experience order.
     */
     if (ustate[usrnum].listkey == 0L) {
#ifdef GCWINNT
          rc=dfaAcqLock(plr,NULL,2,12,0); /* = dfaAcqLOLock(plr,2,0): lowest key   */
#else
          rc=obtbtvl(plr,NULL,2,12,0); /* = alobtvl(plr,2,0): lowest key   */
#endif
     }
     else {
#ifdef GCWINNT
          rc=dfaAcqAbs(plr,ustate[usrnum].listkey,2); /* back to saved spot   */
#else
          rc=aabbtv(plr,ustate[usrnum].listkey,2); /* back to saved spot   */
#endif
          if (rc != 0) {
#ifdef GCWINNT
               rc=dfaQueryNX(); /* step to the next key                        */
#else
               rc=qnxbtv(); /* step to the next key                        */
#endif
               if (rc != 0) {
#ifdef GCWINNT
                    dfaAbsRec(plr,2); /* read that record                     */
#else
                    gcrbtv(plr,2); /* read that record                     */
#endif
               }
          }
     }

     /* remember where we are for the next call */
     if (rc != 0) {
#ifdef GCWINNT
          ustate[usrnum].listkey=dfaAbs(); /* its file position            */
#else
          ustate[usrnum].listkey=absbtv(); /* its file position            */
#endif
     }
     if (rc != 0) {
          /* the report mode is kept in listmax */
          switch (ustate[usrnum].listmax) {
          case 0:
          default:
               /* all characters, or those whose names hold the filter */
               if (ustate[usrnum].rptname[0] == '\0'
                || samein(ustate[usrnum].rptname,plr->userid)
                || samein(ustate[usrnum].rptname,plr->firstname)
                || samein(ustate[usrnum].rptname,plr->lastname)) {
                    prf("%-29.29s %-25.25s %s\r",plr->userid,
                        spr("%s %s",plr->firstname,plr->lastname),plr->gang);
                    tell_user(usrnum);
               }
               break;
          case 1:
               /* the characters the TOPTEN list leaves out; (sic) "Editted" */
               if ((plr->settings&PS_NOTOPTEN) || plr->immortal) {
                    prf("%-29.29s %-25.25s %s\r",plr->userid,
                        spr("%s %s",plr->firstname,plr->lastname),
                        plr->immortal ? "(Editted)" : "");
                    tell_user(usrnum);
               }
               break;
          }
     }

     /* at the end of the file: stop the report and prompt again */
     if (rc == 0) {
          ustate[usrnum].flags&=~USF_REPORT;
          usrptr->substt=SUBST_PLAYING;
          prf_prompt(usrnum);
          tell_user(usrnum);
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Shows why the room the character is in is protected, when the room
has its own explanation: the WCCTEXT block in room.protmsg.  Called
when an attack or a spell is refused in a protected room (the attack
commands in LJNCMDA and the spell casting in LJNSPELL).  Returns 1 when
the room's text was shown, 0 when there is none (the caller then shows
a standard message).
*/
char EXPORT                        /*   returns 1 if a reason was shown    */
display_protected_reason(          /* show a protected room's own reason   */
struct player *plr)                /*   the character in the room          */
{
     struct room *rm;              /* the character's room                 */

#ifdef GCWINNT
     if (plr == NULL) {
          return(0);
     }
     rm=get_room_data(plr->room,plr->map);
     if (rm == NULL) {
          return(0);
     }
     if (rm->protmsg != 0L) {
          display_LONG_text(rm->protmsg,""); /* no substitution       */
          return(1);
#else
     if (plr != NULL) {
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->protmsg != 0L) {
               display_long_text(rm->protmsg,""); /* no substitution       */
               return(1);
          }
#endif
     }
     return(0);
}

/*
Lists a character's abilities as "number(value)" pairs, or "Nothing
special" when it has none.  Called by the sysop command cmd_sysop()
in LJNCMDB and by the user polling routine in LJNGAME (for a sysop's
debug view of a character, inferred).  The text goes to the current
user (usrnum).
*/
void
display_user_abilities(            /* list a character's abilities         */
int usernum)                       /*   channel of the character           */
{
     struct player *plr;           /* the character                        */
     int i;                        /* ability slot                         */
     char found;                   /* 1 once an ability has been listed    */

     plr=get_player(usernum);
     found=0;
     if (plr == NULL) {
          return;
     }
     prf("User abilities: ");
     for (i=0 ; i < NABILITY ; i++) {
          if (plr->abils[i] != 0) {
               prf("%d(%d) ",plr->abils[i],plr->abilvals[i]);
               found=1;
          }
     }
     if (!found) {
          prf("Nothing special");
     }
     prf("\r");
     tell_user(usrnum);
}

/*
Appends a line to the debug file nrddebug.out, prefixed "ljndisp.c: ".
A development aid: only the trace output of display_list_of_all_items()
uses it.  The file is opened and closed for every line.
*/
STATIC void
write_debug_file(                  /* append a line to nrddebug.out        */
char *text)                        /*   the text to write                  */
{
     FILE *fp;                     /* the debug file                       */

     fp=fopen("nrddebug.out","a");
     fprintf(fp,"ljndisp.c: %s",text);
     fclose(fp);
}
