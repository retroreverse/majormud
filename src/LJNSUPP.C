/***************************************************************************
 *                                                                         *
 *   LJNSUPP.C                                                             *
 *                                                                         *
 *   Game support routines that many other parts of MajorMUD call.  It     *
 *   answers "is this user playing?" questions, keeps the online user      *
 *   list ranked by name, decides whether a player can see in the dark     *
 *   or sneak, checks the PvP level range, saves, deletes and finds        *
 *   player records, readies weapons, shares coins between players and     *
 *   works out class titles.  It also holds the room helpers (resetting    *
 *   monster generation, moving or erasing a room's items, running an      *
 *   exit's action script, forcing doors open), the one-time race and      *
 *   class change, the "a|b|c" component strings, DOS time conversion,     *
 *   the split-screen mode codes, and the WCCDMA.SYS check that a TCP/IP   *
 *   caller's address carries a valid access code for this BBS.            *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/*
File-local sizes.  They follow from the layout of the data segment (seg66),
and MAXALTS and COMPSIZ are also the loop limits of get_component_string()
(25:2195 stops collecting alternatives once MAXALTS are found, an unsigned
"cmp cl,5; jae"; 25:223B stops the copy at 0x27 characters, i.e. COMPSIZ-1).
*/
#define MAXALTS   5                /* most "|" alternatives in a component */
#define COMPSIZ   40               /* size of compbuf (39 chars + NUL)     */
#define TITLESIZ  130              /* size of titlebuf, the class title    */

/*
Game limits and codes that only this file needs.  Where another file uses
the same number it names it the same way (ATK_BACKSTAB in LJNACMB.C,
LEGAL_FIEND in LJNEVIL.C, EXOPEN, EXLOCKED and TRAP_HIDDEN in LJNEXITS.C,
SRCH_UNWORN in LJNFIND.C), because MAJORMUD.H has no constant for them.
*/
#define MINNAMELEN  5              /* narrowest name column of the lists   */
#define MAXNAMELEN  29             /* widest name: 10 + space + 18 letters */
#define LIGHT_DARK  (-150)         /* light below this: pitch dark         */
#define LIGHT_BLIND 900            /* light above this: blinding           */
#define ENC_HEAVY   66             /* encumbrance %: a heavy load          */
#define ENC_MEDIUM  33             /* encumbrance %: a medium load         */
#define MINPVPLEVEL 4              /* lowest level that may fight players  */
#define LEGAL_FIEND 5              /* legal level of 210+ evil points      */
#define MAXCLASS    17             /* highest class number (WCCCLASS)      */
#define MAXRACE     15             /* highest race number (WCCRACE)        */
#define RACECHG_VER 18             /* record version that has racechg    */
#define JAIL_BLOCK  1510L          /* WCCTEXT block that SYSOP JAIL runs   */
#define ATK_BACKSTAB 4             /* autocmb.atktype of a backstab        */
#define EXOPEN      0              /* door state: open                     */
#define EXLOCKED    2              /* door state: locked                   */
#define TRAP_HIDDEN 2              /* trap state 2: hidden (lever fires)   */
#define HOW_TRAP    7              /* move_user() how: walked into trap    */
#define SRCH_UNWORN 0x0008         /* item search: carried, not in use     */

/*
The list of alternatives that get_component_string() builds: alts[0] is
the start of the whole text, alts[n] the character after the n-th "|".
It is a struct only so that a ready-made empty list (noalts, below) can
be copied into the function's local list with one assignment.
*/
struct altlist {                   /* where each alternative starts        */
     char *alts[MAXALTS];          /*   start of alternative 0..4          */
};

/* online user list (rebuild_user_list); the second function is unused */
STATIC void rank_users_by_name(void);
#ifdef GCWINNT
STATIC signed char compare_names_nocase(char *s1,char *s2);
#else
STATIC char compare_names_nocase(char *s1,char *s2);
#endif

/* TCP/IP access check against WCCDMA.SYS (registration-related) */
STATIC char lookup_ip_in_wccdma_sys(char *ip,char *part,char *code);

/* "FU" pause text variables (call_fu_pause_vars, call_fu_unpause_vars) */
STATIC char *get_text_variable_value(char *name);

/*
The file's own variables (data segment seg66, 0x651 bytes).  Only four
things live here before the string literals, which start at seg66:00C2
("Area Reset - monsters will start generating ...", the first string of
reset_room_monster_gen()).  No other object refers to seg66, so all of
them are file-local.  Every one is used by a single function, and they
lie in the order of those functions in the code:

  ds66:0000  20 bytes  empty alternatives list  get_component_string 25:2127
  ds66:0014  40 bytes  result buffer            get_component_string 25:2127
  ds66:003C   4 bytes  "share_currency" pointer share_currency       25:2503
  ds66:0040 130 bytes  result buffer            get_class_title      25:2E3E

So in the original they were most likely data of those functions *(inferred)*:
BC 4.52 writes a function's static variables, and the hidden copy of an
initialised local array, into the data segment at the point where the
function is compiled, initialised or not (tested by compiling).
They are declared here at file scope, in
data-layout order.  The one exception is the pointer at ds66:003C: its
initialiser is the string "share_currency", and that string sits among
share_currency()'s own strings (seg66:0318), so it must be written inside
share_currency() (see the comment at its place below); declared here, the
string would move to the front of the string section.
*/

/*
ds66:0000 belongs to get_component_string() (its only user, 25:2138: the
copy of 0x14 bytes from ds:0000 into the local list at [bp-0x18]).  All
five pointers are NULL.  The original most likely declared an
initialised local array there, "char *alts[5]={NULL,...}", which BC
compiles to this hidden block plus the same _SCOPY@ call *(inferred)*.
This file writes "struct altlist alts; ... alts=noalts;" instead, which
compiles to identical code (tested).
*/
static struct altlist noalts={     /* empty list copied in at each call    */
     {NULL,NULL,NULL,NULL,NULL}
};

/*
ds66:0014 is the result buffer of get_component_string() (its only user:
25:215F copies "N/A" into it, 25:2220 stores the chosen alternative one
character at a time, 25:224B-224D returns its address).  The initialiser
only keeps the buffer in its original place: an uninitialised file-scope
array would be moved behind every initialised variable, i.e. after the
pointer at ds66:003C.
*/
#ifdef GCWINNT
static char compbuf[COMPSIZ];      /* the alternative chosen, as a string  */
#else
static char compbuf[COMPSIZ]="";   /* the alternative chosen, as a string  */
#endif

/*
ds66:003C is a static of share_currency(): a far pointer to the string
"share_currency" (seg66:0318; the segment's only relocation, at 003C).
share_currency() passes it to internal_error() in the default case of
each of its four switches on the currency type (25:253D, 25:2878,
25:29C0, 25:2C3D).  It is declared as the first thing in that function:
static char *fnname="share_currency";
*/

/*
ds66:0040 is the result buffer of get_class_title() (its only user:
sprintf/strcpy into ds:0x40 at 25:2E71, 25:2F62, 25:2F91, 25:2FF3, depad
at 25:2F7C, ..., and "mov dx,ds; mov ax,0x40" at 25:3018 returns it).
Its size is the room left before the string literals at seg66:00C2
*(inferred: no code shows the length)*.  Being uninitialised, it is
placed after all initialised data, which puts it right after
share_currency()'s pointer (ds66:003C-003F) once the whole file is
compiled (tested).
*/
static char titlebuf[TITLESIZ];    /* class title made by get_class_title  */

/*
Answers "is this channel playing MajorMUD right now?".  Many parts of the
game call it before they touch a channel's player record (87 callers).
A C/S client channel (the kernel's ISGCSU flag) keeps its progress in
uflags[].ingame (agent_enter_realm in LJNMISC4 sets UIG_REALM); it is
playing when that is UIG_REALM, or 4 (a value that nothing in the module
sets, but that is tested here).  A terminal channel is playing when its
kernel state is MajorMUD's (mudstt) and its substate has reached
SUBST_PLAYING (every substate from 130 up is "in the realm").  Returns 1
if the channel is playing, 0 if not.  No side effects.
*/
char
user_is_in_game(                   /* is the channel in the realm?         */
int unum)                          /*   channel (user number)              */
{
#ifdef GCWINNT
     if (usroff(unum)->flags&ISGCSU) {
#else
     if (user[unum].flags&ISGCSU) {
#endif
          /* C/S client: ask its own progress code                         */
          switch (uflags[unum].ingame) {
          case UIG_OUTSIDE:
          case UIG_MODULE:
#ifdef GCWINNT
          case UIG_VTMODULE:
               return(0);
#else
          case 3:                  /* no UIG_ name; nothing sets it        */
               break;
#endif
          case UIG_REALM:
#ifdef GCWINNT
          case UIG_VTREALM:        /* C/S terminal window: in the realm    */
#else
          case 4:                  /* no UIG_ name; nothing sets it        */
#endif
               return(1);
          }
     }
#ifdef GCWINNT
     else if (usroff(unum)->state == mudstt
           && usroff(unum)->substt >= SUBST_PLAYING) {
#else
     else if (user[unum].state == mudstt
           && user[unum].substt >= SUBST_PLAYING) {
#endif
          /* terminal user inside MajorMUD and past the menus              */
          return(1);
     }
     return(0);
}

/*
Like user_is_in_game(), but looser: is the channel anywhere inside the
MajorMUD module, menus included?  A C/S client counts when its progress
code is 1 to 4 (UIG_MODULE, UIG_REALM, or the unnamed 3 and 4); a
terminal user counts when the kernel state is MajorMUD's, whatever the
substate.  Used by the background inactivity and exempt-credit checks
(background_inactivity and deduct_exempt_credits, LJNBKGND).  Returns 1
or 0.  No side effects.
*/
char
user_is_in_module(                 /* is the channel in MajorMUD at all?   */
int unum)                          /*   channel (user number)              */
{
#ifdef GCWINNT
     if (usroff(unum)->flags&ISGCSU) {
#else
     if (user[unum].flags&ISGCSU) {
#endif
          /* C/S client: any progress code from 1 to 4 counts              */
          switch (uflags[unum].ingame) {
          case UIG_OUTSIDE:
#ifdef GCWINNT
               return(0);
#else
               break;
#endif
          case UIG_MODULE:
          case UIG_REALM:
          case 3:
          case 4:
               return(1);
          }
     }
#ifdef GCWINNT
     else if (usroff(unum)->state == mudstt) {
#else
     else if (user[unum].state == mudstt) {
#endif
          /* terminal user whose current module is MajorMUD                */
          return(1);
     }
     return(0);
}

/*
Rebuilds the online user list.  Every channel that is playing is marked
ULS_UNRANKED (and every other one ULS_NOTPLAYING) in uflags[].listslot,
and maxnamelen becomes the length of the longest "First Last" name on
line (at least MINNAMELEN, at most MAXNAMELEN), which the WHO-style
lists use to line up their columns.  rank_users_by_name() then gives each
player his place in alphabetical order.  Called whenever the set of
players in the realm changes: when a player enters or leaves it
(ljngame_sttrou, ljndun, ljngame_huprou, ljngame_validate_name_polling,
agent_enter_realm), from the background updates and credit checks
(LJNBKGND) and from cmd_sysop.  Side effects: maxnamelen and every
channel's listslot.
*/
void
rebuild_user_list(void)            /* re-rank the players who are on line  */
{
     int unum;
     struct player *plr;
     int flen,llen,len;

     /* the narrowest name column the lists ever use                       */
     maxnamelen=MINNAMELEN;
     for (unum=0 ; unum < nterms ; unum++) {
          if (user_is_in_game(unum)) {
               /* playing: to be ranked below; widen the column if needed  */
               uflags[unum].listslot=ULS_UNRANKED;
               plr=get_player(unum);
               if (plr != NULL) {
                    flen=strlen(plr->firstname);
                    llen=strlen(plr->lastname);
                    /* first name, a space, last name                      */
                    len=flen+llen+1;
                    if (maxnamelen < len) {
                         maxnamelen=len;
                    }
               }
          }
          else {
               uflags[unum].listslot=ULS_NOTPLAYING;
          }
     }
     /*
     Never wider than the longest name there can be: a 10-letter first
     name, a space and an 18-letter last name.  (A safety limit; the
     longest name already is that long, so it should never cut anything.)
     */
     if (maxnamelen > MAXNAMELEN) {
          maxnamelen=MAXNAMELEN;
     }
     rank_users_by_name();
}

/*
Gives every player who is on line (listslot is not ULS_NOTPLAYING) his
place in the alphabetical list of first names.  The names are copied
into recbuf, used here as a scratch array of string pointers, upper-cased
so that the sort ignores case, sorted with the GSBL's sortstgs(), and
then each player's listslot is set to the index of his name in the sorted
array (0 for the first name alphabetically).  The copies are freed again
at the end.  Called only by rebuild_user_list(), right after it has
marked the players ULS_UNRANKED.
*/
STATIC void
rank_users_by_name(void)           /* rank the players by first name       */
{
     char **names;
     int i;
     int unum;
     int cnt;
     struct player *plr;
     char *cp;

     /* collect an upper-case copy of each player's first name             */
     names=(char **)recbuf;
     cnt=0;
     for (i=0 ; i < nterms ; i++) {
          if (uflags[i].listslot == ULS_NOTPLAYING) {
               continue;
          }
          /* (the record is not tested for NULL here, unlike in the caller) */
          plr=get_player(i);
          names[cnt]=alczer(11);   /* 10 letters of first name and a NUL   */
          strcpy(names[cnt],plr->firstname);
          for (cp=names[cnt] ; cp != NULL && *cp != '\0' ; cp++) {
               *cp=toupper(*cp);
          }
          cnt++;
     }
     /* end the list and sort it alphabetically                            */
     names[cnt]=NULL;
     sortstgs(names,cnt);
     /*
     For each sorted name, find the unranked player it belongs to and give
     him that rank (the inner loop stops at the first match by jumping its
     counter to nterms), then free the copy.
     */
     for (i=0 ; i < cnt ; i++) {
          for (unum=0 ; unum < nterms ; unum++) {
               if (uflags[unum].listslot == ULS_UNRANKED) {
                    plr=get_player(unum);
                    if (sameas(names[i],plr->firstname)) {
                         uflags[unum].listslot=i;
                         unum=nterms;
                    }
               }
          }
          if (names[i] != NULL) {
               galfree(names[i]);
          }
     }
}

/*
Compares two names without regard to case, like a case-blind strcmp():
returns 1 when s1 sorts after s2, 0xFF (-1 as a signed char) when it
sorts before, 0 when they are equal.  Nothing in the module calls it
(dead code); rank_users_by_name() upper-cases the names and lets the
GSBL's sortstgs() compare them instead.
*/
#ifdef GCWINNT
STATIC signed char
#else
STATIC char
#endif
compare_names_nocase(              /* case-blind name comparison           */
char *s1,                          /*   first name                         */
char *s2)                          /*   second name                        */
{
     while (*s1 != '\0' && *s2 != '\0') {
          if (toupper(*s1) < toupper(*s2)) {
#ifdef GCWINNT
               return(-1);
#else
               return(0xFF);
#endif
          }
          if (toupper(*s1) > toupper(*s2)) {
               return(1);
          }
          s1++;
          s2++;
     }
     /* one string has ended: the longer one sorts last                    */
     if (*s1 != '\0') {
          return(1);
     }
     if (*s2 != '\0') {
#ifdef GCWINNT
          return(-1);
#else
          return(0xFF);
#endif
     }
     return(0);
}

/*
The sysop's "reset monster generation" for a room (cmd_sysop, LJNCMDB).
With area set, the room's controlling room (the one that counts the
monsters of the whole area) has its area count cleared; otherwise the
room's own count of generated monsters is cleared.  Either way the
cached room is marked changed, so that it is written back, and
needrecov is set, so that the recovery runs in the next shutdown
period, as the message tells the sysop.  Nothing is said when the area
has no controlling room.  Messages go to the sysop (usrnum).
*/
void
reset_room_monster_gen(            /* restart monster generation in a room */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
char area)                         /*   1 = the whole area, 0 = this room  */
{
     struct room *rm;

     /* no such room: nothing to do (and nothing said)                     */
     rm=get_room_data(room,map);
     if (rm == NULL) {
          return;
     }
     if (area) {
          /* the area count lives in the area's controlling room           */
          if (rm->ctlroom != 0L) {
               rm=get_room_data(rm->ctlroom,map);
               if (rm != NULL) {
                    rm->areacount=0;
                    rm->changed=1;
                    prf("Area Reset - monsters will start generating "
                        "appropriately.\r");
               }
          }
     }
     else {
          /* just this room: forget the monsters it has generated          */
          rm->nummonsters=0;
          rm->changed=1;
          prf("Room reset - monsters will start generating "
              "appropriately.\r");
     }
     /* flag the recovery for the next shutdown period                     */
     prf("Recovery will be done during next shutdown period.\r");
     needrecov=1;
     tell_user(usrnum);
}

/*
Is an item for sale in this shop?  Looks through the shop's NSHOPITEMS
item slots for the item number and returns 1 when it is there with a
quantity above zero, otherwise 0 (also for a NULL shop).  Used when a
shop's list is displayed (display_item_in_shop, LJNDISP).  No side
effects.
*/
char EXPORT
item_is_in_stock(                  /* does the shop have one to sell?      */
long itemnum,                      /*   item number                        */
struct shop *shop)                 /*   the shop record                    */
{
     int i;

#ifdef GCWINNT
     if (shop == NULL) {
          return(0);
     }
     for (i=0 ; i < NSHOPITEMS ; i++) {
          if (shop->items[i] == itemnum && shop->qty[i] > 0) {
               return(1);
#else
     if (shop != NULL) {
          for (i=0 ; i < NSHOPITEMS ; i++) {
               if (shop->items[i] == itemnum && shop->qty[i] > 0) {
                    return(1);
               }
#endif
          }
     }
     return(0);
}

/*
Returns the name of a currency in the right number: the singular form
from currname1[] for exactly one coin, otherwise the plural form from
currnames[] (also for 0 coins).  Used wherever an amount of money is
shown.
*/
char * EXPORT
proper_currency_name(              /* singular or plural currency name     */
long amount,                       /*   how many coins                     */
int type)                          /*   currency (CUR_ code)               */
{
     if (amount == 1L) {
          return(currname1[type]);
     }
     return(currnames[type]);
}

/*
Can the player see in the room he is in?  A blind player (ST_BLIND)
cannot.  Otherwise the room's light level is worked out with the
function get_light_level(), stored in *light, and its description in
*lightdesc: below -150 the room is too dark to see anything, above 900
the light is blinding (its description is shown, and the player sees
nothing either).  When the player cannot see, the reason is sent to him
and 0 is returned; otherwise 1.  With any NULL argument it simply
returns 1 and shows nothing.  Called when a room is described
(display_room_desc, LJNDISP), by LOOK, SEARCH and HIDE (cmd_look,
cmd_search, LJNCMDA; cmd_hide, LJNCMDB) and by the command dispatcher
(handle_commands, LJNCMDS).  Side effects: *light and *lightdesc are
set, and the reason is sent to the player when he cannot see.
*/
char EXPORT
can_see(                           /* can the player see in his room?      */
int unum,                          /*   channel (user number)              */
struct player *plr,                /*   his player record                  */
int *light,                        /*   out: the room's light level        */
char **lightdesc)                  /*   out: its description               */
{
#ifdef GCWINNT
     if (light == NULL || lightdesc == NULL || plr == NULL) {
          return(1);
     }
     /* a blind player sees nothing, whatever the light is            */
     if (plr->status&ST_BLIND) {
          prf("You are blind.\r");
          tell_user(unum);
          return(0);
     }
     /* the room's light level, and its description in words          */
     *light=get_light_level(unum,NULL,lightdesc);
     /* pitch dark: nothing can be seen                               */
     if (*light < LIGHT_DARK) {
          prf("The room is %s - you can't see anything\r",*lightdesc);
          tell_user(unum);
          return(0);
     }
     /* blinding light: say how bright it is                          */
     if (*light > LIGHT_BLIND) {
          prf("%s\r",*lightdesc);
          tell_user(unum);
          return(0);
#else
     if (light != NULL && lightdesc != NULL && plr != NULL) {
          /* a blind player sees nothing, whatever the light is            */
          if (plr->status&ST_BLIND) {
               prf("You are blind.\r");
               tell_user(unum);
               return(0);
          }
          /* the room's light level, and its description in words          */
          *light=get_light_level(unum,NULL,lightdesc);
          /* pitch dark: nothing can be seen                               */
          if (*light < LIGHT_DARK) {
               prf("The room is %s - you can't see anything\r",*lightdesc);
               tell_user(unum);
               return(0);
          }
          /* blinding light: say how bright it is                          */
          if (*light > LIGHT_BLIND) {
               prf("%s\r",*lightdesc);
               tell_user(unum);
               return(0);
          }
#endif
     }
     return(1);
}

/*
Can the player start sneaking (cmd_sneak, LJNCMDA)?  Not while another
player in the same room is fighting him, except by a backstab attack;
not while anything is engaging him (player.attackers); and not while a
monster in the room could attack him (monster_could_attack; its first
argument -1 tells it to use the player record given as the second, not
a channel).  Called by cmd_sneak (LJNCMDA).  Returns 1 when he may
sneak, 0 when not (also when there is no player record).  No side
effects.
*/
char EXPORT
can_sneak(                         /* may the player sneak now?            */
int unum)                          /*   channel (user number)              */
{
     struct player *plr;
#ifdef GCWINNT
     plr=NULL;
#else

#endif
     plr=get_player(unum);
     if (plr == NULL) {
          return(0);
     }
     /* a player fighting him in this room stops him, unless by backstab   */
     if (is_being_attacked(unum)
      && attacker_type(unum) != ATK_BACKSTAB
      && attacker_is_in_same_room(unum)) {
          return(0);
     }
     /* something is engaging him                                          */
     if (plr->attackers > 0L) {
          return(0);
     }
     /* a monster in the room could attack him                             */
     if (monster_could_attack(-1,plr)) {
          return(0);
     }
     return(1);
}

/*
Looks up a caller's IP address in WCCDMA.SYS, the list of TCP/IP
addresses that may play *(inferred from its use)*.  Each line of the
file reads "<ip address> <part> <code>": the address, a short word (the
"part", at most 8 characters) and the access code for that address.
The first line that begins with the address (tfspfx) is used: its part
is copied into part[] (8 characters at most) and the rest of the line,
trimmed of white space, into code[] (49 characters at most).  Both
outputs are emptied first.  Returns 1 when the address was found, 0
when not, when the file cannot be opened, or when any argument is NULL.
Its only caller is user_ip_is_authorized().  This is part of the
module's registration and access checks, recreated exactly as the
original.
*/
STATIC char
lookup_ip_in_wccdma_sys(           /* find an IP address in WCCDMA.SYS     */
char *ip,                          /*   the caller's IP address            */
char *part,                        /*   out: the word after it (9 bytes)   */
char *code)                        /*   out: the access code (50 bytes)    */
{
     int nfiles;
     char *cp;

     /* nothing to look up, or nowhere to put the answer                   */
     if (ip == NULL || part == NULL || code == NULL) {
          return(0);
     }
     /* empty answers, in case the address is not found                    */
     *part='\0';
     *code='\0';
     /* open the text file; 0 means it is not there                        */
     nfiles=tfsopn("WCCDMA.SYS");
     if (nfiles == 0) {
          return(0);
     }
     /* read the file a line at a time                                     */
     while (tfsrdl() != TFSDUN) {
          switch (tfstate) {
          case TFSLIN:             /* a line of the file is in tfsbuf      */
               if (tfspfx(ip)) {
                    /*
                    This line is for the address.  tfspst points just
                    past it: "part code...".  Cut the line after the part
                    and copy the rest (the code) into code[], without its
                    white space.
                    */
                    cp=skpwrd(tfspst);
                    if (*cp != '\0') {
                         *cp++='\0';
                         cp=skpwht(cp);
                         strncpy(code,cp,50);
                         code[49]='\0';
                         rmvwht(code);
                    }
                    /* tfspst now holds only the part (no white space)     */
                    rmvwht(tfspst);
                    strncpy(part,tfspst,8);
                    part[8]='\0';
                    /* stop reading the file; the address was found        */
                    tfsabt();
                    return(1);
               }
               break;
          }
     }
     /* end of the file without a line for this address                    */
     return(0);
}

/*
Is this caller allowed to play from his TCP/IP address?  The caller
(ljngame_sttrou in LJNGAME, 3:5F91-5FD4) asks only when the module runs
under the TCP/IP sub-BBS client (subbbs) and only for some channels (a
test on the kernel's uidarr[] there); on 0 it refuses entry with "We're
sorry but you may not play MajorMUD on this system."
The local sysop console (channel[unum] == 0) is always allowed.  For any
other channel the caller's address is read from the kernel's TCP_IP
text variable and looked up in WCCDMA.SYS (lookup_ip_in_wccdma_sys).
The access code written there must equal the code that the function
make_tcpip_code in LJNMISC2 works out from the address and the part
word of the same line (it is also passed the BBS registration number,
bturno, but does not use it).  Returns 1 when it does, 0 when it does
not, when the address is not in the file, or when there is no TCP_IP
variable.  For the last two a short reason goes into the output buffer
first, so the caller's refusal message follows it.  The kernel's current
user is switched to unum while the text variable is read, and switched
back before returning.  This is part of the module's registration and
access checks, recreated exactly.
*/
char
user_ip_is_authorized(             /* may this TCP/IP caller play?         */
int unum)                          /*   channel (user number)              */
{
     char *ip;
     char *gencode;
     char part[10];                /* 8 characters, NUL, and a spare byte  */
     int idx;
     int oldusr;
     char code[50];

     /* remember the current user, to put him back on every way out        */
     oldusr=usrnum;
     /* channel 0 is the local sysop console: nothing to check             */
     if (channel[unum] == 0) {
          return(1);
     }
     /* text variables give the values of the current user                 */
     curusr(unum);
     idx=findtvar("TCP_IP");
     if (idx != -1 && txtvars[idx].varrou != NULL) {
          /* the caller's IP address, as the TCP/IP software reports it    */
          ip=(*txtvars[idx].varrou)();
#ifndef GCWINNT
          /*
          (sic) Dead code, kept for the data layout.  The compiler drops
          this block, but the text "Failed first check" is entered in the
          string section at this point, ahead of the "Failed lookup ip"
          text below, as it is in the original module (seg66:01BD against
          seg66:01D0).  Only a use of the text between findtvar() and the
          lookup message reproduces that order; what the original wrote
          here is not known *(inferred: a leftover test)*.  It never runs
          and does not change one byte of code.
          */
          if (0) {
               prf("Failed first check");
          }
          /* no line for this address in WCCDMA.SYS: refused               */
          if (!lookup_ip_in_wccdma_sys(ip,part,code)) {
               prf("Failed lookup ip %s, %s, %s\r",ip,part,code);
               curusr(oldusr);
               return(0);
          }
#endif
     }
     else {
          /* no TCP_IP text variable (no TCP/IP software): refused         */
          prf("Failed first check");
          curusr(oldusr);
          return(0);
#ifdef GCWINNT
     }     /* no line for this address in WCCDMA.SYS: refused               */
     if (!lookup_ip_in_wccdma_sys(ip,part,code)) {
          prf("Failed lookup ip %s, %s, %s\r",ip,part,code);
          curusr(oldusr);
          return(0);
#endif
     }
#ifdef GCWINNT

#endif
     /*
     The code in the file must match the one made from the address.
     (bturno, the BBS registration number, is passed along but
     make_tcpip_code() does not use it.)
     */
     gencode=make_tcpip_code(bturno,ip,part);
     if (strcmp(gencode,code) == 0) {
          /* codes agree: allowed                                          */
          curusr(oldusr);
          return(1);
     }
     /* codes differ: refused                                              */
     curusr(oldusr);
     return(0);
}

/*
Tells the client that a full-screen editor is about to start (character
editor, sysop bulletin, MUD.INI editor, split-screen mode).  Only when
the module runs under the TCP/IP sub-BBS client (subbbs, from the
SUBBBS option of TCPLIBM.MSG): the byte 0x91 is sent, which the client
takes as "start of full screen" *(inferred from the callers)*.  Called by
edit_character_stats (LJNGAME), edit_sysop_bulletin (LJNBULL), edit_mud_ini
(LJNLOG) and start_screen_mode().  Nothing is returned.
*/
void
send_screen_start_code(            /* tell the client: full screen begins  */
int unum)                          /*   channel (user number)              */
{
     if (subbbs) {
          prf("\x91");
          tell_user(unum);
     }
}

/*
The counterpart of send_screen_start_code(): sends the byte 0x90 when
a full-screen editor ends, again only under the sub-BBS client
*(meaning inferred)*.  Called by edit_character_stats and ljndun (LJNGAME),
sysop_bulletin_done (LJNBULL), edit_ini_done (LJNLOG) and
end_screen_mode().
*/
void
send_screen_end_code(              /* tell the client: full screen ends    */
int unum)                          /*   channel (user number)              */
{
     if (subbbs) {
          prf("\x90");
          tell_user(unum);
     }
}

/*
Moves everything that lies on the floor of one room into another room
of the same map: first all coins, visible and hidden, then every item
that can be picked up (item.gettable), visible and hidden, with all its
extra copies.  Items that cannot be taken stay where they are.  Used by
a room spell effect (apply_room_spell_effect, LJNROOMC).  Each copy is
taken out of the limited-item records of the old room
(remove_logical_from_room) and put down in the new room
(dispose_of_item_in_room).  Returns 1, or 0 when either room does not
exist.
*/
char
move_room_contents(                /* move a room's floor to another room  */
long from_room,                    /*   room to empty                      */
long map,                          /*   map of both rooms                  */
long to_room)                      /*   room that receives it all          */
{
     struct item *itm;
     int j;
     struct room *fromrm;
     struct room *torm;
     int i;

     /* both rooms must exist                                              */
     fromrm=get_room_data(from_room,map);
     torm=get_room_data(to_room,map);
     if (fromrm == NULL || torm == NULL) {
          return(0);
     }
     /* the coins: add them to the other room ...                          */
     torm->copper+=fromrm->copper;
     torm->silver+=fromrm->silver;
     torm->gold+=fromrm->gold;
     torm->platinum+=fromrm->platinum;
     torm->runic+=fromrm->runic;
     torm->hidcopper+=fromrm->hidcopper;
     torm->hidsilver+=fromrm->hidsilver;
     torm->hidgold+=fromrm->hidgold;
     torm->hidplatinum+=fromrm->hidplatinum;
     torm->hidrunic+=fromrm->hidrunic;
     /* ... and take them away here                                        */
     fromrm->copper=0L;
     fromrm->silver=0L;
     fromrm->gold=0L;
     fromrm->platinum=0L;
     fromrm->runic=0L;
     fromrm->hidcopper=0L;
     fromrm->hidsilver=0L;
     fromrm->hidgold=0L;
     fromrm->hidplatinum=0L;
     fromrm->hidrunic=0L;
     /* the visible items that can be picked up                            */
     for (i=0 ; i < NROOMITEMS ; i++) {
          if (fromrm->items[i] != 0L) {
               itm=get_item_data(fromrm->items[i]);
               if (itm != NULL && itm->gettable != 0) {
                    /*
                    The slot holds the item plus itemcounts[i] extra
                    copies; move each one (itemuses[i] is the uses
                    left on the item).
                    */
                    for (j=0 ; j < fromrm->itemcounts[i]+1 ; j++) {
                         remove_logical_from_room(itm,map,from_room);
                         dispose_of_item_in_room(to_room,map,fromrm->items[i],
                                                 fromrm->itemuses[i]);
                    }
                    /* empty the slot                                      */
                    fromrm->changed=1;
                    fromrm->items[i]=0L;
                    fromrm->itemuses[i]=-1;
                    fromrm->itemcounts[i]=0;
               }
          }
     }
     /* the same for the hidden items                                      */
     for (i=0 ; i < NHIDITEMS ; i++) {
          if (fromrm->hiditems[i] != 0L) {
               itm=get_item_data(fromrm->hiditems[i]);
               if (itm != NULL && itm->gettable != 0) {
                    /* the item plus hidcounts[i] extra copies             */
                    for (j=0 ; j < fromrm->hidcounts[i]+1 ; j++) {
                         remove_logical_from_room(itm,map,from_room);
                         dispose_of_item_in_room(to_room,map,
                                                 fromrm->hiditems[i],
                                                 fromrm->hiduses[i]);
                    }
                    /* empty the hidden slot; the old room must be saved   */
                    fromrm->changed=1;
                    fromrm->hiditems[i]=0L;
                    fromrm->hiduses[i]=-1;
                    fromrm->hidcounts[i]=0;
               }
          }
     }
     /* both rooms exist: everything movable has been moved                */
     return(1);
}

/*
Removes an item from a room's floor, visible and hidden slots alike,
with all its extra copies.  Item number 0 means "every item": the
function then calls itself for each item in the room and returns 1.
For a limited item (item.limit != 0) each copy is also taken out of
the limited-item records (remove_logical_from_room).  Called by
spells and actions that destroy items on the floor (the cast_ and
monster_cast routines of LJNSPELL and LJNMONST, apply_room_spell_effect
in LJNROOMC, perform_matched_action in LJNSPEC).  Returns 1 when the
item was found (or for item 0), 0 when not, when the room does not
exist, or when the item number has no item record (the floor is then
left alone).
*/
char
erase_item_from_room(              /* destroy an item lying in a room      */
long room,                         /*   room number                        */
long map,                          /*   map number                         */
long itemnum)                      /*   item number, 0 = every item        */
{
     struct item *itm;
     int j;
     char found;
     struct room *rm;
     int i;

     /* nothing found yet                                                  */
     found=0;
     /* no such room: nothing to erase                                     */
     rm=get_room_data(room,map);
     if (rm == NULL) {
          return(0);
     }
     if (itemnum == 0L) {
          /* every item: erase each one in turn                            */
          for (i=0 ; i < NROOMITEMS ; i++) {
               if (rm->items[i] != 0L) {
                    erase_item_from_room(room,map,rm->items[i]);
               }
          }
          for (i=0 ; i < NHIDITEMS ; i++) {
               if (rm->hiditems[i] != 0L) {
                    erase_item_from_room(room,map,rm->hiditems[i]);
               }
          }
          found=1;
     }
     else {
          /* one item: its record says whether it is limited               */
          itm=get_item_data(itemnum);
          if (itm != NULL) {
               /* every visible slot that holds the item                   */
               for (i=0 ; i < NROOMITEMS ; i++) {
                    if (rm->items[i] == itemnum) {
                         found=1;
                         /* a limited item: release each copy's record     */
                         if (itm->limit != 0) {
                              for (j=0 ; j < rm->itemcounts[i]+1 ; j++) {
                                   remove_logical_from_room(itm,map,room);
                              }
                         }
                         /* empty the slot; the room must be saved         */
                         rm->changed=1;
                         rm->items[i]=0L;
                         rm->itemuses[i]=-1;
                         rm->itemcounts[i]=0;
                    }
               }
               /* every hidden slot that holds the item                    */
               for (i=0 ; i < NHIDITEMS ; i++) {
                    if (rm->hiditems[i] == itemnum) {
                         found=1;
                         /* a limited item: release each copy's record     */
                         if (itm->limit != 0) {
                              for (j=0 ; j < rm->hidcounts[i]+1 ; j++) {
                                   remove_logical_from_room(itm,map,room);
                              }
                         }
                         /* empty the hidden slot                          */
                         rm->changed=1;
                         rm->hiditems[i]=0L;
                         rm->hiduses[i]=-1;
                         rm->hidcounts[i]=0;
                    }
               }
          }
     }
     return(found);
}

/*
Converts a DOS file time (bits 15-11 hours, 10-5 minutes, 4-0 seconds
divided by 2) into minutes since midnight; the seconds are dropped.  Used
for the monsters' timers (check_kill_monster and generate_monster,
LJNMONST) and once at start-up (init__wccmmud, LJNGAME).  Pure
calculation, no side effects.
*/
#ifdef GCWINNT
SHORT
dos_time_to_minutes(               /* DOS time -> minutes after midnight   */
USHORT dostime)                  /*   time in DOS packed format          */
#else
int
dos_time_to_minutes(               /* DOS time -> minutes after midnight   */
unsigned dostime)                  /*   time in DOS packed format          */
#endif
{
#ifdef GCWINNT
     USHORT mins;
#else
     unsigned mins;

#endif
     /* the hours, taken out of the time                                   */
#ifdef GCWINNT
     mins=dostime/2048;
#else
     mins=dostime>>11;
#endif
     dostime-=mins<<11;
     /* hours into minutes, plus the minutes field (bits 10-5)             */
     mins*=60;
#ifdef GCWINNT
     mins+=dostime/32;
#else
     mins+=dostime>>5;
#endif
     return(mins);
}

/*
The reverse of dos_time_to_minutes(): packs minutes since midnight into
the DOS time format (seconds 0).  Used to show times in the sysop's
room statistics (display_debug_room_stats, LJNDISP).  Pure calculation,
no side effects.
*/
#ifdef GCWINNT
SHORT
minutes_to_dos_time(               /* minutes after midnight -> DOS time   */
USHORT minutes)                  /*   minutes since midnight             */
#else
unsigned
minutes_to_dos_time(               /* minutes after midnight -> DOS time   */
unsigned minutes)                  /*   minutes since midnight             */
#endif
{
#ifdef GCWINNT
     USHORT packed;
#else
     unsigned packed;

#endif
     /* split into hours and minutes past the hour                         */
     packed=minutes/60;
     minutes-=packed*60;
     /* hours go to bits 15-11, minutes to bits 10-5                       */
     packed*=0x800;
     packed+=minutes<<5;
     return(packed);
}

/*
May this player attack (or rob, or cast at) that one, as far as their
levels go?  The sysop's level-difference option (lvldiff, -1 = no
player-versus-player fighting at all) sets how far apart the two
levels may be, and nobody below level 4 can attack or be attacked.
The level rule is waived when the victim has already attacked or
robbed the attacker (already_evil(victim,attacker): the argument
order is CONFIRMED at 25:1154; that this means "retaliation is
allowed" is inferred) and when the victim is a FIEND (legal level 5).
Called when a spell is cast at a player (cast_user_target,
is_valid_target, LJNSPELL), when a player robs another (rob_user,
LJNUTIL) and when one player attacks another (attack_user_user,
LJNCOMBT).  Returns 1 when the attack may go ahead, 0 when not.  No side
effects.
*/
char
pvp_level_range_ok(                /* are the two levels close enough?     */
struct player *attacker,           /*   the one who attacks                */
struct player *victim,             /*   the one attacked                   */
int attacker_unum,                 /*   attacker's channel                 */
int victim_unum)                   /*   victim's channel                   */
{
     /* PvP switched off, or a newcomer on either side                     */
#ifdef GCWINNT
     if (lvldiff == -1) {
          return(0);
     }
     if (attacker->level < MINPVPLEVEL || victim->level < MINPVPLEVEL) {
#else
     if (lvldiff == -1 || attacker->level < MINPVPLEVEL
      || victim->level < MINPVPLEVEL) {
#endif
          return(0);
     }
     /* the victim hurt the attacker first: he may hit back                */
     if (already_evil(victim_unum,attacker_unum)) {
          return(1);
     }
     /* anybody may attack a FIEND                                         */
     if (get_legal_level(victim->evil) == LEGAL_FIEND) {
          return(1);
     }
     /*
     Otherwise the levels may differ by at most lvldiff either way.  The
     levels are unsigned, so each difference is cast to int: a negative
     difference must compare as negative (the original's "jg"/"jle").
     */
#ifdef GCWINNT
     if ((int)(attacker->level-victim->level) > lvldiff) {
          return(0);
     }
     if ((int)(victim->level-attacker->level) > lvldiff) {
#else
     if ((int)(attacker->level-victim->level) > lvldiff
      || (int)(victim->level-attacker->level) > lvldiff) {
#endif
          return(0);
     }
     return(1);
}

/*
Returns the current value of a kernel text variable (the kind that
appears as a token in .MSG text), by calling the variable's routine;
NULL when no such variable is registered.  Used here only to call the
"pause" variables of an add-on below; their values are ignored.  It
does not check the routine pointer (user_ip_is_authorized() does).
*/
STATIC char *
get_text_variable_value(           /* call a text variable's routine       */
char *name)                        /*   name of the variable               */
{
     int idx;

     idx=findtvar(name);
     if (idx != -1) {
          return((*txtvars[idx].varrou)());
     }
     return(NULL);
}

/*
Called when a player quits the game (cmd_quit).  Evaluates the text
variables PAUSE_FU and FU_PAUSE, if some other module has registered
them; the values are thrown away, so evaluating them must be what does
the work.  Which add-on provides them is not known *(inferred: an "FU"
add-on whose timer is paused while the player is out of the realm)*.
*/
void
call_fu_pause_vars(void)           /* evaluate the "FU" pause variables    */
{
     get_text_variable_value("PAUSE_FU");
     get_text_variable_value("FU_PAUSE");
}

/*
The counterpart of call_fu_pause_vars(): evaluates UNPAUSE_FU and
FU_UNPAUSE (from stop_users_exit and the fast background update).
*/
void
call_fu_unpause_vars(void)         /* evaluate the "FU" unpause variables  */
{
     get_text_variable_value("UNPAUSE_FU");
     get_text_variable_value("FU_UNPAUSE");
}

/*
Gives a player an ability (an entry of player.abils[], with its value
in abilvals[]).  If he already has the ability, its value is raised by
amount; every slot holding that ability number is raised.  Otherwise the
first free slot (number 0) gets the ability and amount.  "Give Spell"
(ABL_GIVESPELL) can never be given this way.  Used when old ability
data is converted (convert_old_abilities, LJNUTIL) and by a text-block
action that grants an ability (perform_matched_action, LJNSPEC).  Returns
1 when the ability was added or raised, 0 when not (no free slot, or Give
Spell).  Side effect: the player's abils[] and abilvals[] change; the
record is not saved here.
*/
char
#ifdef GCWINNT
add_user_ability(                  /* give a player an ability             */
struct player *plr,                /*   the player                         */
SHORT ability,                       /*   ability number (ABL_ code)         */
int amount)                        /*   value to give or add               */
#else
add_user_ability(                  /* give a player an ability             */
struct player *plr,                /*   the player                         */
int ability,                       /*   ability number (ABL_ code)         */
int amount)                        /*   value to give or add               */
#endif
{
     int i;
     char found;
#ifndef GCWINNT

#endif
     found=0;
     /* Give Spell needs a spell number, which this cannot supply          */
     if (ability == ABL_GIVESPELL) {
          return(0);
     }
     /* already has it: add to its value                                   */
     for (i=0 ; i < NABILITY ; i++) {
          if (plr->abils[i] == ability) {
               found=1;
               /*
               Written out in full: with "+=" the compiler would keep
               found in a register, and the original keeps it on the
               stack (how the original was matched, not a game rule).
               */
               plr->abilvals[i]=plr->abilvals[i]+amount;
          }
     }
     /* otherwise put it into the first free slot (ability number 0)       */
     if (!found) {
          for (i=0 ; !found && i < NABILITY ; i++) {
               if (plr->abils[i] == 0) {
                    found=1;
                    plr->abils[i]=ability;
                    plr->abilvals[i]=amount;
               }
          }
     }
     return(found);
}

/*
Carries out an "action" on one exit of a room: the effect of pulling a
lever, pressing a button or saying a word that the map maker tied to an
exit.  It is called by execute_input() (LJNPEND) for a "Remote Action"
exit, whose exitpar2s gives the action number (tens) and the exit number
(units), and by the "remoteaction" clause of a text block (LJNSPEC).

First the WCCMSG message msgnum, if any, is shown: its second text goes
to the other players in the acting player's room (with the player's
name), its first text to the player.  Then what happens depends on the
type of the target exit:

  * Door or Gate: it swaps between open and locked (exitpar1s EXOPEN
    and EXLOCKED, the states LJNEXITS.C describes), and the change is
    undone later by background_update_exits() (LJNEXITS) after
    exitpar3s ticks (at least 1).  If the room on the other side has a
    matching door or gate back to this room, that one is swapped too.
  * Trap or Spell Trap in the hidden state (exitpar2s TRAP_HIDDEN, the
    kind that is not listed among the visible exits): every player in
    the room, and then every monster, is thrown through the exit.  A
    trap in any other state ignores the action.
  * Hidden: actnum removes one of the exit's blocks (EXF_BLOCKED1 to
    EXF_BLOCKED10; action 0 removes all of them).  When exitpar2s is 0
    or more the blocks must be removed from the highest down: block n
    goes only once block n+1 is gone.  When the last block is gone the
    exit becomes a visible passage (EXF_VISBLOCKED), the room is told
    (the WCCMSG message in exitpar3s, or a standard text) and the exit
    is queued to be blocked again.

Except after a trap that was sprung, the player then gets a fresh
prompt, and the function calls rstmbk() on the caller's behalf, which
restores the message file that was in use before the caller's setmbk()
(after a sprung trap it does not).  In development mode a sysop with
SYSOP DEBUG BUFFERS sees the buffer statistics at the end.  The
"player" in all this is the current user (usrnum).  Side effects:
the room record is changed (and marked for saving), exits are queued
to change back, players and monsters may be moved, and messages are
sent.
*/
void
run_room_exit_action(              /* carry out an exit action in a room   */
struct room *rm,                   /*   room whose exit is acted on        */
long msgnum,                       /*   WCCMSG message to show, 0 = none   */
int actnum,                        /*   action: which block to remove      */
int exitnum)                       /*   exit (DIR_) the action works on    */
{
     char inorder;
     int par2;
     unsigned long flags;
     long roomnum,mapnum;
     struct room *trm;
     struct mudmsg *msg2;
     struct mudmsg *msg;
     struct player *plr;
     int i;

     /* the player who acted is the current user                           */
     msg=NULL;
     plr=get_player(usrnum);

     /* sysops with SYSOP DEBUG on see which action ran                    */
     if (uflags[usrnum].debug != DBG_OFF) {
          /* (sic) the room number is a long printed with %d: only its     */
          /* low 16 bits are shown                                         */
          prf("Action number: %d Exit: %d Room: %d\n",actnum,exitnum,
              rm->roomnum);
          tell_user(usrnum);
     }

     /* the message that goes with the action, if there is one             */
     if (msgnum != 0) {
          msg=get_message_data(msgnum);
     }
     if (msg != NULL) {
          /* second text: told to the others in the player's room          */
          if (msg->msgs[1][0] != '\0') {
               prf(ANSI_CLRLINE);
               prf(msg->msgs[1],plr->firstname);
               prf("\r");
               tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
          /* first text: told to the player who did it                     */
          if (msg->msgs[0][0] != '\0') {
               prf(ANSI_CLRLINE);
               prf("%s\r",msg->msgs[0]);
               tell_user(usrnum);
          }
     }

     /* what the action does depends on the type of the target exit        */
     switch (rm->exittypes[exitnum]) {
     default:
          /*
          Other exit types: nothing to do.  (The default label comes
          first in the original's switch; written in that order it
          compiles to the same code.)
          */
          break;
     case EXIT_DOOR:
     case EXIT_GATE:
          /* swap the door between open and locked, and save the room      */
          rm->changed=1;
          if (rm->exitpar1s[exitnum] == EXOPEN) {
               rm->exitpar1s[exitnum]=EXLOCKED;
          }
          else {
               rm->exitpar1s[exitnum]=EXOPEN;
          }
          /*
          Queue the change to be undone after exitpar3s ticks, at least
          one.  Only this function compares exitpar3s as an unsigned long
          (25:14C8 and 25:1653, "jb/ja"; no other site in the DLL), hence
          the cast; open_door_by_force() and LJNCMDA read it as an int.
          */
          add_exit_to_list(rm->roomnum,rm->mapnum,exitnum,
                           max((unsigned long)rm->exitpar3s[exitnum],1));

          /*
          The same door seen from the other side: the room the exit leads
          to, its exit in the opposite direction (revdir[]), which must
          lead back here and be a door or gate as well.
          */
          trm=get_room_data(rm->exits[exitnum],rm->mapnum);
          if (trm == NULL) {
               break;
          }
          if (trm->exits[revdir[exitnum]] != rm->roomnum) {
               break;
          }
          if (trm->exittypes[revdir[exitnum]] != EXIT_DOOR
           && trm->exittypes[revdir[exitnum]] != EXIT_GATE) {
               break;
          }
          /* swap it too, and queue it to be undone as well                */
          trm->changed=1;
          if (trm->exitpar1s[revdir[exitnum]] == EXOPEN) {
               trm->exitpar1s[revdir[exitnum]]=EXLOCKED;
          }
          else {
               trm->exitpar1s[revdir[exitnum]]=EXOPEN;
          }
          add_exit_to_list(trm->roomnum,trm->mapnum,revdir[exitnum],
                           max((unsigned long)trm->exitpar3s[revdir[exitnum]],
                               1));
          break;
     case EXIT_TRAP:
     case EXIT_SPELLTRAP:
          /*
          Remember where the room is: moving players and monsters can
          load other rooms into the cache, after which rm may point to a
          slot that holds a different room.
          */
          roomnum=rm->roomnum;
          mapnum=rm->mapnum;
          /*
          Only a trap in the hidden state (exitpar2s TRAP_HIDDEN) is sprung
          by an action; secret_visible_exit() (LJNDISP) does not list such
          a trap among the visible exits.  Why a hidden trap is the one an
          action springs is not known *(inferred: a lever-operated trap)*.
          */
          if (rm->exitpar2s[exitnum] != TRAP_HIDDEN) {
               break;
          }
          /* throw every player who is in this room through the exit       */
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i)) {
                    plr=get_player(i);
                    if (plr != NULL && plr->room == roomnum
                     && plr->map == mapnum) {
                         /* how HOW_TRAP: a trap is walked into (LJNUTIL)  */
                         move_user(i,exitnum,HOW_TRAP);
                    }
               }
          }
          /* reload the room if the cache slot was reused                  */
          if (rm->roomnum != roomnum || rm->mapnum != mapnum) {
               rm=get_room_data(roomnum,mapnum);
          }
          /* and every monster in the room as well                         */
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] != 0) {
                    /*
                    No player caused it (-1), and follow is set, as if
                    each monster moved because its leader did: group
                    members would otherwise stay with their leader
                    (see move_monster, LJNMONST) *(inferred)*.
                    */
                    move_monster(rm->monsters[i],exitnum,-1,1);
                    if (rm->roomnum != roomnum || rm->mapnum != mapnum) {
                         rm=get_room_data(roomnum,mapnum);
                    }
               }
          }
          /* no new prompt after a trap: the players have moved on         */
          if (devmode && uflags[usrnum].debug == DBG_BUFFERS) {
               display_buffer_statistics();
          }
          return;
     case EXIT_HIDDEN:
          /*
          A Hidden exit that is held shut by up to ten blocks (EXF_BLOCKED1
          to EXF_BLOCKED10 in exitpar1s).  exitpar2s 0 or more means the
          blocks must be removed in order, from the highest down.
          */
          par2=rm->exitpar2s[exitnum];
          flags=rm->exitpar1s[exitnum];
          /* a negative exitpar2s: the blocks may go in any order          */
          if (par2 < 0) {
               inorder=0;
          }
          else {
               inorder=1;
          }
          switch (actnum) {
          case 0:
               /* action 0 removes every block at once                     */
               flags&=~EXF_BLOCKED1;
               flags&=~EXF_BLOCKED2;
               flags&=~EXF_BLOCKED3;
               flags&=~EXF_BLOCKED4;
               flags&=~EXF_BLOCKED5;
               flags&=~EXF_BLOCKED6;
               flags&=~EXF_BLOCKED7;
               flags&=~EXF_BLOCKED8;
               flags&=~EXF_BLOCKED9;
#ifndef GCWINNT
               /* and the highest block as action 10 does: fall through    */
          case 10:
               /* the highest block can always be removed                  */
#endif
               flags&=~EXF_BLOCKED10;
               break;
          /*
          Actions 1 to 9 remove block n, but in order only once block n+1
          has gone.
          */
          case 1:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED2)) {
                         flags&=~EXF_BLOCKED1;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED2)) {
#endif
                    flags&=~EXF_BLOCKED1;
               }
               break;
          case 2:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED3)) {
                         flags&=~EXF_BLOCKED2;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED3)) {
#endif
                    flags&=~EXF_BLOCKED2;
               }
               break;
          case 3:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED4)) {
                         flags&=~EXF_BLOCKED3;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED4)) {
#endif
                    flags&=~EXF_BLOCKED3;
               }
               break;
          case 4:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED5)) {
                         flags&=~EXF_BLOCKED4;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED5)) {
#endif
                    flags&=~EXF_BLOCKED4;
               }
               break;
          case 5:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED6)) {
                         flags&=~EXF_BLOCKED5;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED6)) {
#endif
                    flags&=~EXF_BLOCKED5;
               }
               break;
          case 6:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED7)) {
                         flags&=~EXF_BLOCKED6;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED7)) {
#endif
                    flags&=~EXF_BLOCKED6;
               }
               break;
          case 7:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED8)) {
                         flags&=~EXF_BLOCKED7;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED8)) {
#endif
                    flags&=~EXF_BLOCKED7;
               }
               break;
          case 8:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED9)) {
                         flags&=~EXF_BLOCKED8;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED9)) {
#endif
                    flags&=~EXF_BLOCKED8;
               }
               break;
          case 9:
#ifdef GCWINNT
               if (inorder) {
                    if (!(flags&EXF_BLOCKED10)) {
                         flags&=~EXF_BLOCKED9;
                    }
               }
               else {
#else
               if (!inorder || !(flags&EXF_BLOCKED10)) {
#endif
                    flags&=~EXF_BLOCKED9;
               }
#ifdef GCWINNT
               break;
          case 10:
               /* the highest block can always be removed                  */
               flags&=~EXF_BLOCKED10;
#endif
               break;
          }
          /* all blocks gone: the passage opens                            */
          if (!(flags&EXF_BLOCKED1) && !(flags&EXF_BLOCKED2)
           && !(flags&EXF_BLOCKED3) && !(flags&EXF_BLOCKED4)
           && !(flags&EXF_BLOCKED5) && !(flags&EXF_BLOCKED6)
           && !(flags&EXF_BLOCKED7) && !(flags&EXF_BLOCKED8)
           && !(flags&EXF_BLOCKED9) && !(flags&EXF_BLOCKED10)) {
               /* now visible; blocked again when the queued change runs   */
               flags=EXF_VISBLOCKED;
               add_exit_to_list(rm->roomnum,rm->mapnum,exitnum,1);
               /* tell everybody in the room, in white                     */
               prf(ANSI_CLRLINE ANSI_WHITE);
               /* the map maker's own message (exitpar3s), if there is one */
               msg2=NULL;
               if (rm->exitpar3s[exitnum] != 0) {
                    msg2=get_message_data(rm->exitpar3s[exitnum]);
               }
               if (msg2 != NULL) {
                    if (msg2->msgs[0][0] != '\0') {
                         prf(msg2->msgs[0],dirnames[exitnum]);
                         prf("\r");
                    }
               }
               else {
                    /* no message record: the standard text                */
                    prf("A concealed passage opens to the %s.\r",
                        dirnames[exitnum]);
               }
               /* to everyone in the room (no one excluded)                */
               tell_room(rm->mapnum,rm->roomnum,-1,-1,TRN_ALWAYS,TRB_ALL,
                         TELL_PROMPT,TELL_NOCOLOR);
          }
          /* store the new flags; debugging sysops see them spelled out    */
          rm->changed=1;
          rm->exitpar1s[exitnum]=flags;
          if (uflags[usrnum].debug != DBG_OFF) {
               display_hidden_exit_status(flags);
          }
          break;
     }

     /* a fresh prompt for the player who did it                           */
     prf_prompt(usrnum);
     tell_user(usrnum);
     /* back to the message file in use before the caller's setmbk()       */
     rstmbk();
     /* development mode: a sysop with SYSOP DEBUG BUFFERS sees the counts */
     if (devmode && uflags[usrnum].debug == DBG_BUFFERS) {
          display_buffer_statistics();
     }
}

/*
Is classnum a valid class number?  Classes are numbered 1 to MAXCLASS
(17, the class file WCCCLASS).  Used by load_player() (LJNUTIL) to check
a character record.  Returns 1 or 0.
*/
#ifdef GCWINNT
SHORT
#else
int
#endif
is_valid_class(                    /* is this a class number (1..17)?      */
int classnum)                      /*   class number to check              */
{
     if (classnum < 1 || classnum > MAXCLASS) {
          return(0);
     }
     return(1);
}

/*
Is racenum a valid race number?  Races are numbered 1 to MAXRACE (15,
the race file WCCRACE).  Used by load_player() (LJNUTIL) to check a
character record.  Returns 1 or 0.
*/
#ifdef GCWINNT
SHORT
#else
int
#endif
is_valid_race(                     /* is this a race number (1..15)?       */
int racenum)                       /*   race number to check               */
{
     if (racenum < 1 || racenum > MAXRACE) {
          return(0);
     }
     return(1);
}

/*
Reports whether the game databases have a problem.  In 1.11p it always
returns 0, so the repair paths of its callers never run.  When a player
tries to enter the game with dbcorrupt set, ljngame_sttrou() (LJNGAME)
acts on a nonzero result by running the automatic update up to 100
times and then telling the user "There is a severe problem with the
databases on this system."; the other callers (init__wccmmud and the
update polling routines of LJNUPDT) ignore the result.  The name is
inferred from that use.  No side effects.
*/
#ifdef GCWINNT
SHORT
#else
int
#endif
check_database_problem(void)       /* databases need repair? (always 0)    */
{
     return(0);
}

/*
Works out a player's chance (in percent) of hiding or sneaking.  It
starts from the player's stealth and loses 10 for a heavy load (over 66%
encumbrance) or 5 for a medium one (over 33%), a third if the player was
spotted this round (ST_SPOTTED), and is capped at 100.  Then every other
player in the same room (except except_unum) and every monster in the
room takes off one point.  The result is limited to maxchance and to 0
at the bottom.  Used by move_user() (LJNUTIL) for sneaking, cmd_sneak()
(LJNCMDA) and cmd_hide() (LJNCMDB).
*/
int
calc_hide_sneak_chance(            /* percent chance to hide or sneak      */
struct player *plr,                /*   player who tries                   */
int maxchance,                     /*   highest chance allowed             */
int except_unum)                   /*   channel not counted as a watcher   */
{
     int chance,i;
     struct player *vplr;
     struct room *rm;

     /* the player's stealth, less a penalty for a heavy load              */
     chance=plr->stealth;
     if (plr->encumpct > 66) {
          chance-=10;
     }
     else if (plr->encumpct > 33) {
          chance-=5;
     }
     /* already spotted this round: only two thirds of the chance          */
     if (plr->status&ST_SPOTTED) {
          chance=chance*2/3;
     }
     if (chance > 100) {
          chance=100;
     }
     /* every other player in the room makes it one point harder           */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && i != except_unum) {
               vplr=get_player(i);
               if (vplr != NULL && vplr->room == plr->room
                && vplr->map == plr->map) {
                    chance--;
               }
          }
     }
     /* and so does every monster in the room                              */
     rm=get_room_data(plr->room,plr->map);
     if (rm != NULL) {
          for (i=0 ; i < NROOMMONS ; i++) {
               if (rm->monsters[i] != 0) {
                    chance--;
               }
          }
     }
     /* keep the result between 0 and maxchance                            */
     if (chance > maxchance) {
          chance=maxchance;
     }
     if (chance < 0) {
          chance=0;
     }
     return(chance);
}

/*
Runs WCCTEXT text block 1510 as a special command for channel unum.
The sysop command handler, cmd_sysop() (LJNCMDB), calls it for "SYSOP
JAIL", so block 1510 is presumably the script that sends a player to
jail *(inferred)*.
*/
void
perform_sysop_text_block(          /* run text block 1510 (sysop jail)     */
int unum)                          /*   channel it runs for                */
{
#ifdef GCWINNT
     perform_text_block_as_special_command(unum,1510L);
#else
     perform_text_block_as_special_co(unum,1510L);
#endif
}

/*
May this character still use the one-time race and class change?  The
character's record is read from the user file by user-id.  The change is
open to records of version 18 or later; a character who has not changed
yet always may.  A character who has changed may change again (undo it)
while no more than racechgdur minutes of play have passed since the
change (lifemins plus half of this session's sesstime, measured against
the value stored in racechg at the change).  If cost is not NULL it
receives racechgdur at once and, on success after a change, the minutes
that are left.  Returns 1 if the change is allowed, 0 if not (also when
the record cannot be read).  Called by ljngame_sttrou() (LJNGAME) and
by prf_menu() (LJNPRMPT).
*/
char EXPORT
can_user_change_race(              /* is the race change still open?       */
char *userid,                      /*   user-id of the character           */
int *cost)                         /*   gets the minutes left, or NULL     */
{
     struct player *plr;
     int rc;
     unsigned long elapsed;
#ifndef GCWINNT
     int dur;

#endif
     plr=userbuf;
     if (cost != NULL) {
          *cost=racechgdur;
     }
#ifdef GCWINNT
     /* read the character's record into the shared user buffer */
     dfaSetBlk(userbb);
     rc=dfaAcqEQ(plr,userid,0);
     dfaRstBlk();
     if (rc != 0) {
          /* only records of version 18 or later know about the change */
          if (plr->version < 18) {
               return(0);
#else
     /* read the character's record into the shared user buffer            */
     setbtv(userbb);
     rc=acqbtv(plr,userid,0);
     rstbtv();
     /* only records of version 18 or later know about the change          */
     if (rc != 0 && plr->version >= 18) {
          /* never changed: the change is open                             */
          if (!(plr->flags&PF_RACECHANGED)) {
               return(1);
#endif
          }
#ifdef GCWINNT
          if (plr->flags&PF_RACECHANGED) {
               if (plr->racechg == 0) {
                    return(0);
               }
               /* changed already: may still be undone for a while */
#else
          /* changed: an undo is allowed for racechgdur minutes of play    */
          if (plr->racechg != 0) {
               /* minutes played since the change (unsigned compare)       */
#endif
               elapsed=plr->sesstime/2+plr->lifemins-plr->racechg;
#ifdef GCWINNT
               if (elapsed <= racechgdur) {
#else
               if ((dur=racechgdur) >= elapsed) {
#endif
                    if (cost != NULL) {
#ifdef GCWINNT
                         *cost=racechgdur-elapsed;
#else
                         *cost=dur-elapsed;
#endif
                    }
                    return(1);
               }
#ifdef GCWINNT
               else {
                    return(0);
               }
          }
          else {
               return(1);
#endif
          }
     }
     return(0);
}

/*
Carries out the one-time race change: reads the character's record by
user-id, checks that the new race exists in the race file, and stores
it.  On the first change the moment of change (minutes played) is kept
in racechg, so that can_user_change_race() can allow an undo for a
while.  The character is marked as changed (PF_RACECHANGED) and cp is
set to -1 (inferred: the character points are then worked out again).
The record is written back to the user file.  Returns 1 on success, 0
if the record or the race cannot be read or the update fails.  Called
by ljngame_sttrou() (LJNGAME).
*/
char EXPORT
one_time_race_change(              /* give a character a new race          */
char *userid,                      /*   user-id of the character           */
int race)                          /*   new race number                    */
{
     struct player *plr;
     int rc;
     struct race rac;

     plr=userbuf;
     /* read the character's record into the shared user buffer            */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     rc=dfaAcqEQ(plr,userid,0);
     dfaRstBlk();
#else
     setbtv(userbb);
     rc=acqbtv(plr,userid,0);
     rstbtv();
#endif
     if (rc == 0) {
          return(0);
     }
     /* the new race must exist                                            */
#ifdef GCWINNT
     dfaSetBlk(racebb);
     rc=dfaAcqEQ(&rac,&race,0);
     dfaRstBlk();
#else
     setbtv(racebb);
     rc=acqbtv(&rac,&race,0);
     rstbtv();
#endif
     if (rc == 0) {
          return(0);
     }
     plr->race=race;
     /* first change: remember when it happened (minutes played)           */
     if (plr->racechg == 0 && !(plr->flags&PF_RACECHANGED)) {
          plr->racechg=plr->sesstime/2+plr->lifemins;
     }
     plr->flags|=PF_RACECHANGED;
     plr->cp=-1;
     /* write the record back: find it again by user-id and update it      */
#ifdef GCWINNT
     dfaSetBlk(userbb);
#else
     setbtv(userbb);
#endif
     rc=0;
#ifdef GCWINNT
     if (dfaQueryEQ(plr,0)) {
          dfaAbsRec(NULL,0);
          rc=dfaUpdateDup(plr);
#else
     if (qeqbtv(plr,0)) {
          gcrbtv(NULL,0);
          rc=dupdbtv(plr);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     if (rc == 0) {
          return(0);
     }
     return(1);
}

/*
Carries out the one-time class change: reads the character's record by
user-id, checks that the new class exists in the class file, and stores
it.  The character is marked as changed (PF_RACECHANGED, the flag the
race change uses too), cp is set to -1 and the random hit points
(randomhp) are cleared, presumably so that both are worked out again
for the new class *(inferred)*.  The record is written back to the user
file.  Returns 1 on success, 0 if the record or the class cannot be read
or the update fails.  Called by ljngame_sttrou() (LJNGAME).
*/
char EXPORT
one_time_class_change(             /* give a character a new class         */
char *userid,                      /*   user-id of the character           */
int classnum)                      /*   new class number                   */
{
     struct player *plr;
     int rc;
     struct class cls;

     plr=userbuf;
     /* read the character's record into the shared user buffer            */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     rc=dfaAcqEQ(plr,userid,0);
     dfaRstBlk();
#else
     setbtv(userbb);
     rc=acqbtv(plr,userid,0);
     rstbtv();
#endif
     if (rc == 0) {
          return(0);
     }
     /* the new class must exist                                           */
#ifdef GCWINNT
     dfaSetBlk(classbb);
     rc=dfaAcqEQ(&cls,&classnum,0);
     dfaRstBlk();
#else
     setbtv(classbb);
     rc=acqbtv(&cls,&classnum,0);
     rstbtv();
#endif
     if (rc == 0) {
          return(0);
     }
     plr->class=classnum;
     plr->flags|=PF_RACECHANGED;
     plr->cp=-1;
     plr->randomhp=0;
     /* write the record back: find it again by user-id and update it      */
#ifdef GCWINNT
     dfaSetBlk(userbb);
#else
     setbtv(userbb);
#endif
     rc=0;
#ifdef GCWINNT
     if (dfaQueryEQ(plr,0)) {
          dfaAbsRec(NULL,0);
          rc=dfaUpdateDup(plr);
#else
     if (qeqbtv(plr,0)) {
          gcrbtv(NULL,0);
          rc=dupdbtv(plr);
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     if (rc == 0) {
          return(0);
     }
     return(1);
}

/*
Picks one alternative out of a text of the form "first|second|third".
Map makers use such texts so that a message can vary (combat messages in
LJNCOMBT call this many times).  which says which alternative to take,
counting from 1; 0 picks one at random.  At most MAXALTS alternatives
count; any text after the fifth "|"-separated part can never be chosen
(the copy always stops at the next "|").  If chosen is not NULL it
receives the number of the alternative taken (1 up), so that a second
call can pick the matching part of another text.  The result is a copy
in compbuf, at most COMPSIZ-1 characters, which the next call
overwrites.  A NULL text gives "N/A".
*/
char * EXPORT
get_component_string(              /* pick one "a|b|c" alternative         */
char *text,                        /*   the alternatives, "|" between      */
unsigned char which,               /*   1 up = that one, 0 = at random     */
unsigned char *chosen)             /*   gets the number taken, or NULL     */
{
     struct altlist alts;
     char *cp;
     unsigned char cnt;
#ifndef GCWINNT

#endif
     /* start from an empty list of alternatives                           */
     alts=noalts;
     cnt=0;
     cp=text;
     if (text == NULL) {
          strcpy(compbuf,"N/A");
#ifdef GCWINNT
          return(compbuf);
#endif
     }
     else {
          /* the first alternative starts at the beginning of the text     */
          alts.alts[cnt++]=text;
          /* every "|" starts another one, up to MAXALTS in all            */
          while (*cp != '\0') {
               if (*cp == '|' && cnt < MAXALTS) {
                    alts.alts[cnt++]=cp+1;
               }
               cp++;
          }
          /* which counts from 1; 0 means pick one at random               */
          if (which != 0) {
               which--;
          }
          else {
               which=genrdn(0,cnt);          /* 0..cnt-1 (BBSUTILS.C)      */
          }
          if (chosen != NULL) {
               *chosen=which+1;
          }
          /*
          Copy the chosen alternative, up to the next "|" or the end.
          (sic) which is not checked against cnt: a which larger than the
          number of alternatives (for example the number chosen in a text
          with more parts, passed on for a text with fewer) takes an empty
          list slot, a NULL pointer, which is then read.  Only the map
          data decides this, not player input.
          */
          cp=alts.alts[which];
          cnt=0;
          while (*cp != '\0' && *cp != '|' && cnt < COMPSIZ-1) {
               compbuf[cnt]=*cp;
               cnt++;
               cp++;
          }
          compbuf[cnt]='\0';
#ifdef GCWINNT
          return(compbuf);
#endif
     }
#ifndef GCWINNT
     return(compbuf);
#endif
}

/*
A door or gate is forced open (by the BASH command, cmd_bash() in
LJNCMDA, or a spell that bashes exits, bash_room_exits() in LJNSPELL).
The exit is opened at once (exitpar1s EXOPEN) and queued to lock again
after exitpar3s ticks (at least 1); the type of this side's exit is not
checked here.  If the room on the other side has a
matching door or gate back to this room, that one is opened too, and
the players there are told that it just flew open (all except unum).
Side effects: the room records are changed and marked for saving, the
exits are queued to lock again, and the message is sent.  Nothing is
returned.
*/
void
open_door_by_force(                /* burst a door or gate open            */
struct room *rm,                   /*   room of the player who forced it   */
int exitnum,                       /*   exit (DIR_) of the door            */
int unum)                          /*   channel who did it, not told       */
{
     struct room *trm;

     /* open this side and queue it to lock again                          */
     rm->changed=1;
     rm->exitpar1s[exitnum]=EXOPEN;
     add_exit_to_list(rm->roomnum,rm->mapnum,exitnum,
                      max((int)rm->exitpar3s[exitnum],1));

     /*
     The same door seen from the other side: the room the exit leads to,
     its exit in the opposite direction (revdir[]), which must lead back
     here and be a door or gate as well.
     */
     trm=get_room_data(rm->exits[exitnum],rm->mapnum);
     /* the exit leads to no room that exists: nothing more to do          */
     if (trm == NULL) {
          return;
     }
     /* the far room's way back must lead to this room                     */
     if (trm->exits[revdir[exitnum]] != rm->roomnum) {
          return;
     }
     /* and it must be a door or gate too                                  */
     if (trm->exittypes[revdir[exitnum]] != EXIT_DOOR
      && trm->exittypes[revdir[exitnum]] != EXIT_GATE) {
          return;
     }
     /* open the other side too, queued to lock again                      */
     add_exit_to_list(trm->roomnum,trm->mapnum,revdir[exitnum],
                      max((int)trm->exitpar3s[revdir[exitnum]],1));
     trm->changed=1;
     trm->exitpar1s[revdir[exitnum]]=EXOPEN;

     /*
     Tell the players on the other side what they saw.  (sic) The words
     "above" and "below" look reversed: the door of a room reached by an
     exit up lies below the players there, not above them *(inferred)*.
     The sideways case uses the opposite direction, which is right.
     */
     prf(ANSI_CLRLINE);
     if (exitnum == DIR_UP) {
          prf("The %s above you just flew open.\r",
              rm->exittypes[exitnum] == EXIT_DOOR ? "door" : "gate");
     }
     else if (exitnum == DIR_DOWN) {
          prf("The %s below you just flew open.\r",
              rm->exittypes[exitnum] == EXIT_DOOR ? "door" : "gate");
     }
     else {
          prf("The %s to the %s just flew open.\r",
              rm->exittypes[exitnum] == EXIT_DOOR ? "door" : "gate",
              dirnames[revdir[exitnum]]);
     }
     /* to everyone in the far room except unum (the second exception, -1, */
     /* is no one)                                                         */
     tell_room(trm->mapnum,trm->roomnum,unum,-1,TRN_ALWAYS,TRB_ALL,
               TELL_PROMPT,TELL_NOCOLOR);
}

/*
Shares coins of one currency between a player and the people around
him.  This is the work behind the SHARE command (cmd_share in LJNCMDA,
19:A3E1).  The player puts up "amount" coins of currency "type" (a CUR_
value: copper, silver, gold, platinum or runic); if he has fewer, he
shares what he has.  The pot is split evenly between him and everyone
who qualifies:

  * in_room != 0: every other player in the same room;
  * in_room == 0: the members of his party (plr->group[]) who belong
    to the same party as he does (the party test is spelled out in the
    code below).

Hidden players only count when the sharer can see hidden (ST_SEEHIDDEN),
and players who have turned off receiving items (PS_NORECEIVE) are left
out.  Each receiver gets amount/count coins and is told so; the sharer
keeps his own share plus whatever does not divide evenly.  Every record
touched is saved.  Returns 0 when the sharer's record cannot be found,
otherwise 1 (also when there was nothing to share).  Side effects: the
purses of the sharer and the receivers change, the messages below are
sent, a party slot holding a player who has left the game is cleared
(set to -1), and an unknown currency type is logged with
internal_error().
*/
int EXPORT
share_currency(                    /* split coins among room or party      */
int unum,                          /*   channel of the player sharing      */
int amount,                        /*   coins he wants to share            */
int type,                          /*   currency, CUR_COPPER..CUR_RUNIC    */
char in_room)                      /*   1 = room, 0 = party                */
{
     static char *fnname="share_currency";    /* name for internal_error() */
     struct player *plr,*vplr;     /* the sharer, a receiver               */
     int share,cnt,i;              /* coins each, people sharing, index    */
     int left;                     /* remainder that stays with the sharer */

     /* find the sharer's record; without it there is nothing to do        */
     plr=get_player(unum);
     if (plr == NULL) {
          return(0);
     }
     /*
     Take the coins out of the sharer's purse first.  He cannot share
     more than he carries: the amount is cut down to what he has.  The
     comparison is unsigned (the purse is an unsigned long), so a
     negative amount would also be cut down to the whole purse.
     */
     switch (type) {
     default:                      /* not a currency: log the bad type     */
          internal_error(fnname,unum);
          break;
     case CUR_COPPER:
          if (amount > plr->copper) {
               amount=(int)plr->copper;
          }
          plr->copper-=amount;
          break;
     case CUR_SILVER:
          if (amount > plr->silver) {
               amount=(int)plr->silver;
          }
          plr->silver-=amount;
          break;
     case CUR_GOLD:
          if (amount > plr->gold) {
               amount=(int)plr->gold;
          }
          plr->gold-=amount;
          break;
     case CUR_PLATINUM:
          if (amount > plr->platinum) {
               amount=(int)plr->platinum;
          }
          plr->platinum-=amount;
          break;
     case CUR_RUNIC:
          if (amount > plr->runic) {
               amount=(int)plr->runic;
          }
          plr->runic-=amount;
     }
     if (amount == 0) {
          /* nothing to share: none of that currency, or 0 asked for       */
          prf(ANSI_CLRLINE);
          prf("You do not have enough to share!\r");
          tell_user(unum);
#ifdef GCWINNT
          return(1);
#endif
     }
     else {
          /*
          Count the people who will get a share.  The count starts at 1
          for the sharer himself.
          */
          if (in_room) {
               /* everyone else in the game who stands in the same room    */
               cnt=1;
               for (i=0 ; i < nterms ; i++) {
                    if (i != unum && user_is_in_game(i)) {
                         vplr=get_player(i);
#ifdef GCWINNT
                         if (vplr != NULL
                          && vplr->room == plr->room && vplr->map == plr->map
                          && !(vplr->hidden && !(plr->status&ST_SEEHIDDEN))
                          && !(vplr->settings&PS_NORECEIVE)) {
#else
                         if (vplr != NULL
                          && vplr->room == plr->room && vplr->map == plr->map
                          && (!vplr->hidden || (plr->status&ST_SEEHIDDEN))
                          && !(vplr->settings&PS_NORECEIVE)) {
#endif
                              cnt++;
                         }
                    }
               }
          }
          else {
               /* the members of the sharer's party                        */
               cnt=1;
               for (i=0 ; i < NGROUP ; i++) {
                    if (plr->group[i] != -1 && plr->group[i] != unum) {
                         vplr=get_player(plr->group[i]);
                         if (vplr != NULL && user_is_in_game(plr->group[i])) {
                              /*
                              The member must really be in the same
                              party: he follows the same leader, or he
                              follows the sharer, or he is the sharer's
                              leader; and at least one of the two has a
                              leader at all (-1 means none).
                              */
                              if (vplr->leader == plr->leader
                               || vplr->leader == unum
                               || plr->leader == plr->group[i]) {
                                   if (plr->leader == -1
                                    && vplr->leader == -1) {
                                        continue;
                                   }
#ifdef GCWINNT
                                   if (!(vplr->hidden
                                                                      && !(plr->status&ST_SEEHIDDEN))
                                    && !(vplr->settings&PS_NORECEIVE)) {
#else
                                   if ((!vplr->hidden
                                     || (plr->status&ST_SEEHIDDEN))
                                    && !(vplr->settings&PS_NORECEIVE)) {
#endif
                                        cnt++;
                                   }
                              }
                         }
                         else {
                              /* gone or out of the game: drop the slot    */
                              plr->group[i]=-1;
                         }
                    }
               }
          }
          /*
          Work out each share.  The remainder that does not divide evenly
          stays with the sharer, who gets it back with his own share.
          */
          if (cnt > 0) {
               share=amount/cnt;
          }
          else {
               share=0;
          }
          left=amount-share*cnt;
          /* the sharer gets his own share plus the remainder back         */
          switch (type) {
          default:
               internal_error(fnname,unum);
               break;
          case CUR_COPPER:
               plr->copper+=left+share;
               break;
          case CUR_SILVER:
               plr->silver+=left+share;
               break;
          case CUR_GOLD:
               plr->gold+=left+share;
               break;
          case CUR_PLATINUM:
               plr->platinum+=left+share;
               break;
          case CUR_RUNIC:
               plr->runic+=left+share;
          }
          /*
          Hand out the shares.  The receivers are picked by exactly the
          same tests as when they were counted.  Each one hears what he
          got (with his prompt redrawn), the sharer hears what he gave,
          and the rest of the room sees that coins changed hands.
          */
          if (in_room && cnt != 0) {
               for (i=0 ; i < nterms ; i++) {
                    if (i != unum && user_is_in_game(i)) {
                         vplr=get_player(i);
#ifdef GCWINNT
                         if (vplr != NULL
                          && vplr->room == plr->room && vplr->map == plr->map
                          && !(vplr->hidden && !(plr->status&ST_SEEHIDDEN))
                          && !(vplr->settings&PS_NORECEIVE)) {
#else
                         if (vplr != NULL
                          && vplr->room == plr->room && vplr->map == plr->map
                          && (!vplr->hidden || (plr->status&ST_SEEHIDDEN))
                          && !(vplr->settings&PS_NORECEIVE)) {
#endif
                              /* the receiver's purse                      */
                              switch (type) {
                              default:
                                   internal_error(fnname,unum);
                                   break;
                              case CUR_COPPER:
                                   vplr->copper+=share;
                                   break;
                              case CUR_SILVER:
                                   vplr->silver+=share;
                                   break;
                              case CUR_GOLD:
                                   vplr->gold+=share;
                                   break;
                              case CUR_PLATINUM:
                                   vplr->platinum+=share;
                                   break;
                              case CUR_RUNIC:
                                   vplr->runic+=share;
                              }
                              /* tell the giver                            */
                              prf(ANSI_CLRLINE);
                              prf("You gave %s %d %s\r",vplr->firstname,
                                  share,proper_currency_name(share,type));
                              tell_user(unum);
                              /* tell the receiver                         */
                              prf(ANSI_CLRLINE);
                              prf("%s gave you %d %s\r",plr->firstname,
                                  share,proper_currency_name(share,type));
                              prf_prompt(i);
                              tell_user(i);
                              /* tell everyone else in the room            */
                              prf(ANSI_CLRLINE);
                              prf("%s just gave %s some coins.\r",
                                  plr->firstname,vplr->firstname);
                              tell_room(plr->map,plr->room,unum,i,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              save_player(i);
                         }
                    }
               }
          }
          else if (cnt != 0) {
               for (i=0 ; i < NGROUP ; i++) {
                    if (plr->group[i] != -1 && plr->group[i] != unum) {
                         vplr=get_player(plr->group[i]);
                         if (vplr != NULL && user_is_in_game(plr->group[i])) {
                              /* the same party tests as in the count      */
                              if (vplr->leader == plr->leader
                               || vplr->leader == unum
                               || plr->leader == plr->group[i]) {
                                   if (plr->leader == -1
                                    && vplr->leader == -1) {
                                        continue;
                                   }
#ifdef GCWINNT
                                   if (!(vplr->hidden
                                                                      && !(plr->status&ST_SEEHIDDEN))
                                    && !(vplr->settings&PS_NORECEIVE)) {
#else
                                   if ((!vplr->hidden
                                     || (plr->status&ST_SEEHIDDEN))
                                    && !(vplr->settings&PS_NORECEIVE)) {
#endif
                                        /* the receiver's purse            */
                                        switch (type) {
                                        default:
                                             internal_error(fnname,unum);
                                             break;
                                        case CUR_COPPER:
                                             vplr->copper+=share;
                                             break;
                                        case CUR_SILVER:
                                             vplr->silver+=share;
                                             break;
                                        case CUR_GOLD:
                                             vplr->gold+=share;
                                             break;
                                        case CUR_PLATINUM:
                                             vplr->platinum+=share;
                                             break;
                                        case CUR_RUNIC:
                                             vplr->runic+=share;
                                        }
                                        /* tell the giver                  */
                                        prf(ANSI_CLRLINE);
                                        prf("You gave %s %d %s\r",
                                            vplr->firstname,share,
                                            proper_currency_name(share,
                                                                 type));
                                        tell_user(unum);
                                        /* tell the receiver               */
                                        prf(ANSI_CLRLINE);
                                        prf("%s gave you %d %s\r",
                                            plr->firstname,share,
                                            proper_currency_name(share,
                                                                 type));
                                        prf_prompt(plr->group[i]);
                                        tell_user(plr->group[i]);
                                        /* tell everyone else in the room  */
                                        prf(ANSI_CLRLINE);
                                        prf("%s just gave %s some coins.\r",
                                            plr->firstname,vplr->firstname);
                                        tell_room(plr->map,plr->room,unum,
                                                  plr->group[i],TRN_ALWAYS,
                                                  TRB_ALL,TELL_PROMPT,
                                                  TELL_NOCOLOR);
                                        save_player(plr->group[i]);
                                   }
                              }
                         }
                         else {
                              /* gone or out of the game: drop the slot    */
                              plr->group[i]=-1;
                         }
                    }
               }
          }
          /*
          (sic) cnt starts at 1 and only ever grows, so this message can
          never be shown; a sharer alone simply keeps all his coins.
          */
          if (cnt == 0) {
               prf("There is nobody to share with.\r");
               tell_user(unum);
          }
          save_player(unum);
     }
     return(1);
}

/*
Works out the title a character of a given class carries at a given
level, e.g. "Apprentice" or whatever the sysop has set up.  The class
record (WCCCLASS) may point to a WCCTEXT block of titles: one line per
level, "male title|female title" (the "|female" part is optional).
Line n is the title for level n.  When the class has no title block,
the block cannot be read, or it has no line for this level, a built-in
title is used instead: Apprentice (level 1), Adventurer (below 8),
Lord or Lady (8-11) and Master (12 and up).  sex is 'F' for the female
form; anything else gets the male form.  Called when a player is
loaded, rolled and trained (load_player, roll_stats, train_level in
LJNUTIL).  Returns titlebuf, which the next call overwrites.  Side
effects: titlebuf is overwritten; the text block used for reading is
allocated and freed again.
*/
char *
get_class_title(                   /* title for a class and level          */
int classnum,                      /*   class number (WCCCLASS)            */
int level,                         /*   character level                    */
char sex)                          /*   'F' female, anything else male     */
{
     struct class *cls;            /* the class record                     */
     struct textblk *blk;          /* buffer for the title text            */
     char *cp,*fcp;                /* the line (male title), female title  */
     int n;                        /* line number = level                  */

     /* the class record, and a buffer to read its title text into         */
     cls=get_class_data(classnum);
     blk=allocate_text_block();
     if (cls == NULL) {
          /* unknown class: everyone starts out as an apprentice           */
          sprintf(titlebuf,"Apprentice");
          free_text_block(blk);
          return(titlebuf);
     }
     if (cls->titles != 0L && get_text_block(cls->titles,0,blk)) {
          /* find line number "level" of the title text                    */
          n=1;
          cp=strtok(blk->text,"\r\n");
          while (n < level && cp != NULL) {
               n++;
               cp=strtok(NULL,"\r\n");
          }
          if (n == level && cp != NULL && *cp != '\0') {
               /*
               Split the line at "|".  A female character takes the
               part after it, if there is one; everyone else takes the
               part before it.
               */
               strtok(cp,"|");
               if (sex == 'F') {
                    fcp=strtok(NULL,"|");
                    if (fcp != NULL && *fcp != '\0') {
                         strcpy(titlebuf,fcp);
                         free_text_block(blk);
                         depad(titlebuf);
                         return(titlebuf);
                    }
               }
               strcpy(titlebuf,cp);
               free_text_block(blk);
               depad(titlebuf);
               return(titlebuf);
          }
     }
     /*
     No usable title text: fall back on the built-in titles.  The result
     is copied into titlebuf, the buffer is released and trailing blanks
     are trimmed, exactly as for a title from the text.
     */
     if (level == 1) {
          /* level 1: a beginner                                           */
          strcpy(titlebuf,"Apprentice");
     }
     else if (level < 8) {
          /* levels 2 to 7 (and anything below 1)                          */
          strcpy(titlebuf,"Adventurer");
     }
     else if (level > 7 && level < 12) {
          /* levels 8 to 11 (the test level > 7 can never fail here)       */
          if (sex == 'F') {
               strcpy(titlebuf,"Lady");
          }
          else {
               strcpy(titlebuf,"Lord");
          }
     }
     else {
          /* level 12 and up                                               */
          strcpy(titlebuf,"Master");
     }
     free_text_block(blk);
     depad(titlebuf);
     return(titlebuf);
}

/*
Readies (wields) a weapon, or puts the current one away.  Used by the
UNREADY command (handle_commands in LJNCMDS, which passes no name), by
cmd_equip in LJNCMDB (READY, WIELD, EQUIP, ...) and by remove_armour
(LJNUTIL).

  * A weapon carrying the Cursed or Major Curse ability cannot be put
    down at all, so nothing else can be readied either.
  * name == NULL: put the current weapon away (UNREADY).
  * Otherwise the weapon is "item", or, when item is NULL, the
    inventory item that matches "name".  It must be a weapon the
    player's class may use, and a two-handed weapon cannot be readied
    while something is worn in the off hand (a shield).  The old weapon
    is put away first.

Readying or unreadying breaks off any automatic combat and updates the
stats the weapon gives.  The player and the room are told what
happened.  Returns 1 when a weapon was readied or put away, 0 otherwise.
Side effects: plr->weapon changes (the record is not saved here), the
weapon's abilities are taken off or put on, autocombat is stopped, and
the derived stats are recalculated.  (sic) The messages of the UNREADY
case go to usrnum, the user whose command is running, not to unum; the
callers pass the current user, so the two are the same *(inferred)*.
*/
char EXPORT
ready_weapon(                      /* ready a weapon, or put it away       */
int unum,                          /*   channel of the player              */
char *name,                        /*   name typed, NULL to put away       */
struct item *item)                 /*   the weapon, or NULL to find "name" */
{
     struct item *itm;
     struct player *plr;
     int charges;                  /* find_item...(): uses left on the item */
     char rc;                      /* result: 1 = readied or put away      */
     int i;                        /* worn-item slot                       */
     unsigned long itemnum;        /* number of the weapon to wield        */
     int words;                    /* find_item...(): words of name used   */
     char slot;                    /* find_item...(): inventory slot       */
     int count;                    /* find_item...(): matches found        */

     /* nothing done yet                                                   */
     plr=get_player(unum);
     rc=0;
     if (plr == NULL) {
          return(0);
     }
     /* a cursed weapon sticks to the player's hand                        */
     if (plr->weapon != 0L) {
          itm=get_item_data(plr->weapon);
          if (item_has_ability(ABL_CURSED,0L,itm)
           || item_has_ability(ABL_MAJORCURSE,0L,itm)) {
               prf("You cannot remove %s!\r",spr(itm->name));
               tell_user(unum);
               return(0);
          }
     }
     if (name == NULL) {
          /* UNREADY: put the current weapon away, if there is one         */
          if (plr->weapon != 0L) {
               item=get_item_data(plr->weapon);
               if (item != NULL) {
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("You now have no weapon readied.\r");
                    tell_user(usrnum);
                    prf(ANSI_CLRLINE ANSI_BROWN);
                    prf("%s removes %s.\r",plr->firstname,item->name);
                    tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
                              TELL_PROMPT,TELL_NOCOLOR);
                    /* changing weapons ends automatic combat; the 1 also  */
                    /* tells the room that he breaks off the fight         */
                    if (is_inside_autocombat(unum)) {
                         display_autocombat_broken(unum,1);
                    }
                    kill_autocombat(unum,1);
                    /* take away what the weapon gave the player           */
                    unequip_apply_item_abilities(unum,plr,item);
               }
          }
          /* no weapon in hand; work out the stats again (2 = leave the    */
          /* current mana and hit points alone)                            */
          plr->weapon=0L;
          calculate_secondary_stats(unum,2);
          return(1);
     }
     /* find the weapon in the inventory when the caller did not give it   */
     if (item == NULL) {
          count=0;
          item=find_item_in_inventory(unum,name,&charges,&words,&slot,&count,
                                      SRCH_UNWORN);
          /* throw away any "which one do you mean?" list it built         */
          terminate_multiple_matches(1);
     }
     if (item != NULL) {
          if (item->type == ITEM_WEAPON) {
               itemnum=item->number;
               if (!user_can_use(plr,item)) {
                    /* user_can_use(): his class may not use this weapon   */
                    prf(ANSI_CLRLINE ANSI_LTRED);
                    prf("You may not use that weapon.\r");
               }
               else {
                    /*
                    A two-handed weapon needs both hands: refuse it while
                    anything is worn in the off hand.
                    */
                    item=get_item_data(itemnum);
                    if (item->wpntype == WPN_2HBLUNT
                     || item->wpntype == WPN_2HSHARP) {
                         for (i=0 ; i < NWORN ; i++) {
                              if (plr->worn[i] != 0L) {
                                   itm=get_item_data(plr->worn[i]);
                                   if (itm != NULL
                                    && itm->worn == WORN_OFFHAND) {
                                        prf(ANSI_CLRLINE ANSI_LTRED);
                                        prf("You may not ready a 2-handed "
                                            "weapon with your %s worn!\r",
                                            itm->name);
                                        tell_user(unum);
                                        return(rc);
                                   }
                              }
                         }
                    }
                    /* changing weapons ends automatic combat              */
                    if (is_inside_autocombat(unum)) {
                         display_autocombat_broken(unum,1);
                    }
                    kill_autocombat(unum,1);
                    /* put the old weapon away first                       */
                    if (plr->weapon != 0L) {
                         itm=get_item_data(plr->weapon);
                         if (itm != NULL) {
                              prf(ANSI_CLRLINE ANSI_BROWN);
                              prf("%s removes %s.\r",plr->firstname,
                                  itm->name);
                              tell_room(plr->map,plr->room,unum,-1,
                                        TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                        TELL_NOCOLOR);
                              unequip_apply_item_abilities(unum,plr,itm);
                         }
                    }
                    /* wield the new one                                   */
                    plr->weapon=itemnum;
                    item=get_item_data(itemnum);
                    if (item != NULL) {
                         rc=1;
                         prf(ANSI_CLRLINE ANSI_BROWN);
                         prf("%s wields %s!\r",plr->firstname,item->name);
                         tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                         prf(ANSI_CLRLINE);
                         prf("You are now holding %s.\r",item->name);
                         /* warn when the player is too weak for it        */
                         if (item->strreq > plr->str) {
                              prf("This weapon feels heavy in your hands.\r");
                         }
                         /* tell him when he is quick with it              */
                         if (is_weapon_too_fast_for_user(plr)
                          && item->strreq <= plr->str) {
                              prf("You are extremely quick and deadly with "
                                  "this weapon.\r");
                         }
                         /* add what the weapon gives the player           */
                         equip_apply_item_abilities(unum,plr,item);
                    }
                    else {
                         /* the item record is gone: wield nothing         */
                         plr->weapon=0L;
                    }
               }
          }
          else {
               prf(ANSI_CLRLINE);
               prf("%s is not a weapon!\r",item->name);
          }
     }
     else {
          prf(ANSI_CLRLINE);
          prf("You do not have a %s.\r",name);
     }
     /* send what was said, and work out the stats again (2 = leave the    */
     /* current mana and hit points alone)                                 */
     tell_user(unum);
     calculate_secondary_stats(unum,2);
     return(rc);
}

/*
Writes a player's record back to the user file (WCCUSERS).  Called
after almost every change to a character: 27 call sites in all.
Nothing is saved for an empty slot, for a character whose stats are
still the all-5 placeholders of a new record (load_player in LJNUTIL
sets every stat to 5; inferred to mean "not rolled yet"), or for a
character whose name has not been checked yet (PS_VALIDATED).

Before saving it removes three level-gated abilities the character
is not entitled to: Smash, Perfect Stealth and Meditate are kept only
by the class numbers listed below at or above the level given.  The
class numbers are fixed in the code; the class names live in WCCCLASS
and are not in the DLL, so which classes they are depends on the
installed class file.

Then the record is updated, or inserted when it is not in the file
yet.  Characters whose account lacks the paid "save" pass (PS_PAYING
clear) are not written at all and are told so.
*/
void EXPORT
save_player(                       /* write a character to WCCUSERS        */
int unum)                          /*   channel of the player              */
{
     struct player *plr;           /* the character to save                */
     int i;                        /* ability slot                         */

     /*
     Skip empty slots, records whose strength is still the new-character
     placeholder 5 (load_player sets every stat to 5; inferred) and names
     that have not been validated.
     */
     plr=get_player(unum);
     if (plr == NULL || plr->userid[0] == '\0' || plr->str == 5
      || !(plr->settings&PS_VALIDATED)) {
          return;
     }
     /* strip the level-gated abilities the character has not earned       */
     for (i=0 ; i < NABILITY ; i++) {
          /*
          Smash: class 1 from level 22, 2 from 20, 3 from 25, 4 and 11
          from 27, 14 from 22.
          */
          if (plr->abils[i] == ABL_SMASH) {
               if (!((plr->class == 1 && plr->level >= 22)
                  || (plr->class == 2 && plr->level >= 20)
                  || (plr->class == 3 && plr->level >= 25)
                  || (plr->class == 4 && plr->level >= 27)
                  || (plr->class == 11 && plr->level >= 27)
                  || (plr->class == 14 && plr->level >= 22))) {
                    plr->abils[i]=0;
               }
          }
          /*
          Perfect Stealth: class 6 from level 25, 7 and 8 from 20, 9
          and 10 from 25, 14 from 20, 15 from 27.
          */
          if (plr->abils[i] == ABL_PERFECTSTEALTH) {
               if (!((plr->class == 6 && plr->level >= 25)
                  || (plr->class == 7 && plr->level >= 20)
                  || (plr->class == 8 && plr->level >= 20)
                  || (plr->class == 9 && plr->level >= 25)
                  || (plr->class == 10 && plr->level >= 25)
                  || (plr->class == 14 && plr->level >= 20)
                  || (plr->class == 15 && plr->level >= 27))) {
                    plr->abils[i]=0;
               }
          }
          /*
          Meditate: class 3 from level 27, 4 from 23, 5 from 20, 6 from
          23, 9 from 27, 10 and 11 from 23, 12 and 13 from 20, 14 from
          27.
          */
          if (plr->abils[i] == ABL_MEDITATE) {
               if (!((plr->class == 3 && plr->level >= 27)
                  || (plr->class == 4 && plr->level >= 23)
                  || (plr->class == 5 && plr->level >= 20)
                  || (plr->class == 6 && plr->level >= 23)
                  || (plr->class == 9 && plr->level >= 27)
                  || (plr->class == 10 && plr->level >= 23)
                  || (plr->class == 11 && plr->level >= 23)
                  || (plr->class == 12 && plr->level >= 20)
                  || (plr->class == 13 && plr->level >= 20)
                  || (plr->class == 14 && plr->level >= 27))) {
                    plr->abils[i]=0;
               }
          }
     }
     /* only accounts with the paid pass may keep a character              */
     if (plr->settings&PS_PAYING) {
          /* look the record up by user-id (key 0)                         */
#ifdef GCWINNT
          dfaSetBlk(userbb);
          if (dfaQueryEQ(plr->userid,0)) {
#else
          setbtv(userbb);
          if (qeqbtv(plr->userid,0)) {
#endif
               /* already on file: rewrite it in place                     */
#ifdef GCWINNT
               dfaAbsRec(NULL,0);
#else
               gcrbtv(NULL,0);
#endif
               /* a failed update is logged in the error log               */
#ifdef GCWINNT
               if (!dfaUpdateDup(plr)) {
#else
               if (!dupdbtv(plr)) {
#endif
                    internal_error("Failed save player",unum);
               }
          }
#ifdef GCWINNT
          else if (!dfaInsertDup(plr)) {
#else
          else if (!dinsbtv(plr)) {
#endif
               /* not on file: add it (fails only on a duplicate key)      */
               internal_error("Duplicate user?",unum);
          }
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
     }
     else {
          /* no paid pass on this account: the character is not kept       */
          prf("Your player has not been saved.  Please contact your "
              "sysop\r");
          prf("to purchase an appropriate pass.\r");
          tell_user(unum);
     }
}

/*
Removes a player's character from the user file (WCCUSERS) for good.
Called when a character is killed for the last time (check_kill_user in
LJNUTIL) and when a player commits suicide (commit_suicide, LJNMISC5).
The record is found by its user-id (key 0) and deleted; nothing happens
when it is not on file.  (sic) Unlike save_player() it does not check
that the channel has a character: get_player() returning NULL would
pass a NULL key to the Btrieve query.
*/
void EXPORT
delete_player(                     /* delete a character from WCCUSERS     */
int unum)                          /*   channel of the player              */
{
     struct player *plr;

     plr=get_player(unum);
     /* find the record by user-id (key 0), read it and delete it          */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     if (dfaQueryEQ(plr->userid,0)) {
          dfaAbsRec(plr,0);
          dfaDelete();
#else
     setbtv(userbb);
     if (qeqbtv(plr->userid,0)) {
          gcrbtv(plr,0);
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
Tells whether a character with this first name exists in the user file
(WCCUSERS key 1, the first name).  Used when a player renames his
character (rename_user in LJNUTIL), so that two characters never share
a name.  Returns 1 when the name is taken, 0 when it is free.
*/
int EXPORT
find_player(                       /* is this character name on file?      */
char *charname)                    /*   first name to look for             */
{
     /* look the first name up in the user file (key 1)                    */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     if (dfaQueryEQ(charname,1)) {
          dfaRstBlk();
#else
     setbtv(userbb);
     if (qeqbtv(charname,1)) {
          rstbtv();
#endif
          return(1);
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(0);
}

/*
Switches a player's terminal into the ANSI split-screen mode, when the
player has asked for it (PF_SPLITSCREEN; nothing in this DLL sets that
flag).  The channel is put into binary input (20-byte blocks) and
character mode, the screen is cleared, and the scrolling region is set
to the bottom three lines (22-24), with the cursor moved down into it,
so that lines 1-21 stay where they are while game text scrolls below
them (what the fixed part shows is not established).  The output goes
straight to the channel with btuxct(), bypassing the normal output
path.  Before that, send_screen_start_code() tells a sub-BBS client
that a full screen begins.  Called when a player enters the game
(ljngame_sttrou, ljndun, ljngame_validate_name_polling in LJNGAME) and
from cmd_global (LJNCMDB).
*/
void
start_screen_mode(                 /* enter the split-screen mode          */
int unum)                          /*   channel of the player              */
{
     struct player *plr;
#ifndef GCWINNT

#endif
     plr=get_player(unum);
#ifdef GCWINNT
     if (plr != NULL && plr->flags&PF_SPLITSCREEN) {
          /* a sub-BBS client is told first that a full screen begins           */
          send_screen_start_code(unum);
          /*
          Binary input mode with a trigger of 20 bytes (btutrg; 0 would mean
          ordinary line input), and the module's own character-mode flag.
          */
          btutrg(unum,20);
          ustate[unum].flags|=USF_CHARMODE;
          /* clear the screen (ESC[2J) and send it straight away                */
          prf("\x1B[2J");
          btuxct(unum,strlen(prfbuf),prfbuf);
          clrprf();
          /*
          Standard ANSI codes.  Reset the scrolling region to lines 1-24
          (ESC[1;24r), go to the top left (ESC[1;1f) and send 21 new lines (20
          in one string, then one more) so that the fixed top part is
          scrolled clear.  Then reset the region again, put the cursor on line
          23 (ESC[23;1H), make lines 22-24 the scrolling region (ESC[22;24r)
          and move the cursor down (ESC[23B, which stops at the bottom line).
          */
          prf("\x1B[1;24r");
          prf("\x1B[%d;%df",1,1);
          prf("\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n");
          prf("\n");
          prf("\x1B[1;24r\x1B[23;1H\x1B[22;24r");
          prf("\x1B[23B");
          btuxct(unum,strlen(prfbuf),prfbuf);
          clrprf();
#else
     if (plr == NULL || !(plr->flags&PF_SPLITSCREEN)) {
          return;
#endif
     }
#ifndef GCWINNT
     /* a sub-BBS client is told first that a full screen begins           */
     send_screen_start_code(unum);
     /*
     Binary input mode with a trigger of 20 bytes (btutrg; 0 would mean
     ordinary line input), and the module's own character-mode flag.
     */
     btutrg(unum,20);
     ustate[unum].flags|=USF_CHARMODE;
     /* clear the screen (ESC[2J) and send it straight away                */
     prf("\x1B[2J");
     btuxct(unum,strlen(prfbuf),prfbuf);
     clrprf();
     /*
     Standard ANSI codes.  Reset the scrolling region to lines 1-24
     (ESC[1;24r), go to the top left (ESC[1;1f) and send 21 new lines (20
     in one string, then one more) so that the fixed top part is
     scrolled clear.  Then reset the region again, put the cursor on line
     23 (ESC[23;1H), make lines 22-24 the scrolling region (ESC[22;24r)
     and move the cursor down (ESC[23B, which stops at the bottom line).
     */
     prf("\x1B[1;24r");
     prf("\x1B[%d;%df",1,1);
     prf("\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n");
     prf("\n");
     prf("\x1B[1;24r\x1B[23;1H\x1B[22;24r");
     prf("\x1B[23B");
     btuxct(unum,strlen(prfbuf),prfbuf);
     clrprf();
#endif
}

/*
Takes a player's terminal out of the split-screen mode again (the
reverse of start_screen_mode()).  Input goes back to normal line mode,
anything still waiting to be sent is dropped, the scrolling region is
reset to the whole screen and the screen is cleared.  Called from
eight places, among them check_kill_user (LJNUTIL), ljngame_sttrou
(LJNGAME), the character updates in LJNBKGND, cmd_train (LJNCMDA),
cmd_global (LJNCMDB) and commit_suicide (LJNMISC5).
*/
void
end_screen_mode(                   /* leave the split-screen mode          */
int unum)                          /*   channel of the player              */
{
     struct player *plr;

     plr=get_player(unum);
     if (plr == NULL || !(plr->flags&PF_SPLITSCREEN)) {
          return;
     }
     /* back to normal line input (trigger 0), and drop any pending output */
     btutrg(unum,0);
     btuclo(unum);
     /* a sub-BBS client is told that the full screen ends                 */
     send_screen_end_code(unum);
     /* the input echo column starts again at 0; no character mode         */
     ustate[unum].echocol=0;
     ustate[unum].flags&=~USF_CHARMODE;
     /* whole screen (lines 1-24) scrolls again (ESC[1;24r); clear it      */
     prf("\x1B[1;24r\x1B[2J");
     /* send it, then empty the prf buffer by resetting its pointer.  The  */
     /* zero-length btuxct() is the original's; its purpose is not known.  */
     btuxmt(unum,prfbuf);
     btuxct(unum,0,"");
     prfptr=prfbuf;
}
