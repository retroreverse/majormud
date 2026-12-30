/***************************************************************************
 *                                                                         *
 *   LJNADDON.C                                                            *
 *                                                                         *
 *   The public interface that MajorMUD add-on DLLs use.  An add-on        *
 *   registers itself once with register_mud_addon(), handing over a       *
 *   block of hooks (struct mudaddon); the game then calls those hooks     *
 *   when it draws the main menu (LJNPRMPT), when a menu choice is not     *
 *   its own (LJNGAME), when a player looks at another player (LJNDISP)    *
 *   and after the INI settings are reloaded (LJNLOG).  The other          *
 *   exports here let an add-on give a character an extra life, take       *
 *   money from a character, read a MajorMUD INI setting and fetch the     *
 *   public details of any character, online or not, by channel or by      *
 *   first name.                                                           *
 *                                                                         *
 *   No registration or activation check is made in this file.  It         *
 *   accepts any block of the right interface version; whether an add-on   *
 *   product has been activated with a code is a separate question that    *
 *   the game settles elsewhere (is_addon_activated()).  The add-on DLLs   *
 *   themselves are not part of this module and were not examined.         *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Limits and codes used only by this file.  The add-on table has room for
three blocks; why three is not known (the game names many add-on
products for its activation codes, but whether each of them registers
through this interface was not examined).

FORCEDLAWFUL is the value the game stores in player.lawful for a
character who chose to be Lawful when it was created or who was made
lawful by the sysop (the LAWFUL command).  Such a character is shown as
"Lawful" in retrieve_public_userinfo(), whatever its evil points.
*/
#define MAXADDONS       3          /* most add-ons that can register       */
#define ADDONVERSION    3          /* interface version add-ons must use   */
#define NAMELEN         10         /* longest first name (field holds 11)  */
#define MAXLIVES        9          /* most lives a character can hold      */
#define FORCEDLAWFUL    (-10)      /* player.lawful of a lawful character  */
#define FIRSTNAMEKEY    1          /* WCCUSERS key number: first name      */

/* helper of retrieve_public_userinfo() */
STATIC int fetch_user_by_name(struct player *plr,char *name);

/*
The add-on table.  naddons counts the blocks registered so far and
addons[] holds the pointers the add-ons handed in (the blocks themselves
stay inside the add-on DLLs).  addonsready makes the first registration
empty the table before it is used (the data segment is probably zero at
load time anyway, so this is a safeguard; inferred).  Slots from naddons
on are never read.
*/
static int naddons=0;              /* add-ons registered so far            */
static char addonsready=FALSE;     /* addons[] has been cleared            */
static struct mudaddon *addons[MAXADDONS]; /* the registered add-ons       */

/*
Called by an add-on DLL to plug itself into the game (normally once,
from the add-on's own start-up code; inferred, no add-on was
examined).  The add-on passes a filled-in struct mudaddon: the interface
version, its title and the four hook functions that the game calls
later (see call_addon_menu_hooks() and the functions after it).

Up to MAXADDONS add-ons can register.  The block is refused (returns 0)
when it is missing, when the table is already full, or when the add-on
was written for another interface version; a refused add-on is simply
not hooked in and nothing is shown to the sysop.  Otherwise the add-on
is added to the table, "MajorMUD Addon Found" and its title are written
to the sysop's Audit Trail (shocst()), and the new number of registered
add-ons (1 to MAXADDONS) is returned.

The game keeps the caller's pointer, not a copy, so the block must stay
in memory while the module runs.  Nothing here checks an activation
code (see the box comment at the top of this file).  There is no way to
take an add-on out again, and registering the same block twice uses two
slots (its hooks would then be called twice).
*/
int EXPORT
register_mud_addon(                /* plug an add-on DLL into the game     */
struct mudaddon *addon)            /*   the add-on's hook block            */
{
     int i;                        /* slot being cleared                   */

     /* the first call (even a refused one) empties the table of add-ons  */
     if (!addonsready) {
          for (i=0 ; i < MAXADDONS ; i++) {
               addons[i]=NULL;
          }
          addonsready=TRUE;
     }
     /* refuse a missing block, a full table or the wrong version          */
#ifdef GCWINNT
     if (addon == NULL) {
          return(0);
     }
     if (naddons >= MAXADDONS) {
          return(0);
     }
     if (addon->version != ADDONVERSION) {
#else
     if (addon == NULL || naddons >= MAXADDONS
      || addon->version != ADDONVERSION) {
#endif
          return(0);
     }
     /* take the add-on into the next free slot                           */
     addons[naddons]=addon;
     naddons++;
     /* tell the sysop on the audit trail which add-on was loaded         */
     shocst("MajorMUD Addon Found","%s",addon->name);
     return(naddons);
}

/*
Called by an add-on to give a character one more life.  What an add-on
uses it for is up to the add-on (inferred; none was examined).  Lives
are the deaths a character can survive: a death (check_kill_user() in
LJNUTIL) and a suicide (commit_suicide() in LJNMISC5) each use one up,
and the character is deleted when the last is gone.  MAXLIVES is the
same cap of 9 that training and character creation use.

The character is the one belonging to the BBS user on channel unum.
The channel's in-memory record (get_player()) is empty, with an empty
user-id, when that user is not playing MajorMUD at the moment; it is
then read from WCCUSERS by load_player(), which looks the character up
by the BBS account's user-id, brings the record up to date as it does at
logon and resets the channel's list-paging state, and the record is
released again (clear_player()) at the end.  A player who is in the game
has a record in memory, which is changed in place, so the extra life
shows at once.  The life count never goes above MAXLIVES.  The record
is written with save_player(), which skips a character whose name is not
validated yet or whose stats are still the unrolled placeholders, and
which tells the player "Your player has not been saved" when the account
lacks the paid pass (PS_PAYING).

Returns 1 when the channel holds a character, even if it already had
MAXLIVES lives and nothing was added (original behaviour); returns 0 when
there is no character on that channel (bad channel number, no BBS
account or no character on file, or a record without a first name).  The
channel number is not checked here: get_player() refuses a bad one (and
logs an error), except that exactly one past the last channel is let
through (see the (sic) note in get_player()).
*/
int EXPORT
addon_adding_life_to_user(         /* give a character an extra life       */
int unum)                          /*   channel of the character           */
{
     struct player *plr;           /* the channel's in-memory record       */
     int rc;                       /* result handed back to the add-on     */
     char loaded;                  /* record was loaded here, so free it   */

     /* find the channel's record and assume failure until a life is given */
     plr=get_player(unum);
     rc=0;
     loaded=FALSE;
     if (plr != NULL) {
          /* an empty user-id means the record is not loaded: load it      */
          if (plr->userid[0] == '\0') {
               if (!load_player(unum)) {
                    return(rc);
               }
               loaded=TRUE;
          }
          /* a character exists only when it has a first name              */
          if (plr->firstname[0] != '\0') {
               /* one more life, but never more than the game allows      */
               plr->lives++;
               if (plr->lives > MAXLIVES) {
                    plr->lives=MAXLIVES;
               }
               /* write the character to WCCUSERS; success is reported    */
               /* even when save_player() skipped the write               */
               save_player(unum);
               rc=1;
          }
          /* give back the record if it was loaded only for this           */
          if (loaded) {
               clear_player(unum);
          }
     }
     return(rc);
}

/*
Called by an add-on to get the public details of the character on
channel unum (name, race, class, looks, wealth and so on: struct
pubuser).  Loads the record if needed, in the same way as the
extra-life call above (the same notes on load_player() and
clear_player() apply), and then looks the character up by first name
with retrieve_public_userinfo().  Note that the details therefore come
from the saved WCCUSERS record, not from the live copy of an online
player, so anything not yet saved is not seen.  Returns that function's
result (1 when found), or 0 when there is no character on the channel
(*info is then left as the caller had it).  Nothing is saved.
*/
int EXPORT
retrieve_public_usrnum_userinfo(   /* public details of a channel's player */
int unum,                          /*   channel of the character           */
struct pubuser *info)              /*   where to put the details           */
{
     struct player *plr;           /* the channel's in-memory record       */
     int rc;                       /* result handed back to the add-on     */
     char loaded;                  /* record was loaded here, so free it   */

     /* find the channel's record and assume failure until the lookup works */
     plr=get_player(unum);
     rc=0;
     loaded=FALSE;
     if (plr != NULL) {
          /* an empty user-id means the record is not loaded: load it      */
          if (plr->userid[0] == '\0') {
               if (!load_player(unum)) {
                    return(rc);
               }
               loaded=TRUE;
          }
          /* look the character up by its first name; the call may write   */
          /* the stored spelling back over this same field (same text)     */
          if (plr->firstname[0] != '\0') {
               rc=retrieve_public_userinfo(plr->firstname,info);
          }
          /* give back the record if it was loaded only for this           */
          if (loaded) {
               clear_player(unum);
          }
     }
     return(rc);
}

/*
Reads the WCCUSERS record whose first name (key 1) matches name, ignoring
upper and lower case.  The caller must have made userbb the current
Btrieve file.  The exact spelling is tried first; if there is none, the
records just after and just before that spelling in key order are read
and accepted when their first name matches without regard to case
(sameas()).  That retry suggests Btrieve compares this key with case:
the key flags in WCCUSERS.VIR (and in the shipped WCCUSERS.DAT) have no
case-folding flag and the file has no collating sequence, so key 1 does
compare with case (the live file on a BBS could differ).  The record
goes to *plr; when the lookup fails it holds whatever was read last and
must not be used.  Returns 1 when a matching character was found, 0 when
not.
*/
STATIC int
fetch_user_by_name(                /* read a character record by first name*/
struct player *plr,                /*   buffer for the record              */
char *name)                        /*   first name to look for             */
{
     int rc;                       /* 1 = record found, 0 = not found      */

     /* first try the name exactly as it is spelled (get equal)           */
#ifdef GCWINNT
     rc=dfaAcqEQ(plr,name,FIRSTNAMEKEY);
#else
     rc=acqbtv(plr,name,FIRSTNAMEKEY);
#endif
     if (rc == 0) {
          /* then the next first name above it, if it matches (get greater) */
#ifdef GCWINNT
          rc=dfaAcqGT(plr,name,FIRSTNAMEKEY);
#else
          rc=agtbtv(plr,name,FIRSTNAMEKEY);
#endif
          if (rc == 1 && !sameas(plr->firstname,name)) {
               rc=0;
          }
          /* and last the first name below it, if it matches (get less)   */
          if (rc == 0) {
#ifdef GCWINNT
               rc=dfaAcqLT(plr,name,FIRSTNAMEKEY);
#else
               rc=altbtv(plr,name,FIRSTNAMEKEY);
#endif
               if (rc == 1 && !sameas(plr->firstname,name)) {
                    rc=0;
               }
          }
     }
     return(rc);
}

#ifdef GCWINNT
/*
Called by an add-on (and by retrieve_public_usrnum_userinfo()) to get the
public details of any character, online or not, by first name.  The
name may be at most NAMELEN characters long.  The record is read from
WCCUSERS with fetch_user_by_name(); when that fails, the lookup is tried
again while the name is turned to capitals one letter at a time from
the left, and then while letters from the second one on are turned back
to lower case, so that "bob", "BOB" and "Bob" all find "Bob".  (A name
stored with capitals in the middle, such as "McBob", is found only when
it is typed exactly like that.)  A name that does not exist costs up to
twenty tries, each of them up to three Btrieve reads.

When the character is found, its first name as stored is copied back
into name (so the caller's string must have room for it; it holds at most
NAMELEN characters, which is what the length check allows), *info is
cleared and filled in (struct pubuser):
     - the user-id, first name, last name, title and gang name;
     - the race and class names, from WCCRACE and WCCCLASS (left empty
       when the race or class record does not exist);
     - the level;
     - the hair length, hair colour and eye colour as texts, and the sex;
     - the reputation: "Lawful" for a lawful character, otherwise the
       legal level of its evil points ("Neutral", "Outlaw", ...);
     - the session time, the minutes played in earlier sessions, the date
       of the last session, and the lives;
     - the coins carried, added up as one amount in copper farthings.
The pointer fields of *info (hair, eyes, reputation) point into the
game's own tables and must not be changed.  The hair and eye
numbers of the record index those tables without a range check; the
character-creation code presumably stores only valid numbers (inferred),
so a damaged record would be the only way to get a bad index.  The
other text fields are copied with strcpy(); each destination in *info is as
large as the field it is copied from, so a copy can overrun only if a
stored string fills its whole field with no terminating zero.

The WCCUSERS file is selected with dfaSetBlk(userbb) for the lookup and
put back with dfaRstBlk() afterwards, so the caller's own Btrieve position
is not disturbed.  Returns 1 when the character was found, 0 when not
(also when name or info is missing or the name is too long; *info is
then untouched).
*/
#else
/*
Called by an add-on (and by retrieve_public_usrnum_userinfo()) to get the
public details of any character, online or not, by first name.  The
name may be at most NAMELEN characters long.  The record is read from
WCCUSERS with fetch_user_by_name(); when that fails, the lookup is tried
again while the name is turned to capitals one letter at a time from
the left, and then while letters from the second one on are turned back
to lower case, so that "bob", "BOB" and "Bob" all find "Bob".  (A name
stored with capitals in the middle, such as "McBob", is found only when
it is typed exactly like that.)  A name that does not exist costs up to
twenty tries, each of them up to three Btrieve reads.

When the character is found, its first name as stored is copied back
into name (so the caller's string must have room for it; it holds at most
NAMELEN characters, which is what the length check allows), *info is
cleared and filled in (struct pubuser):
     - the user-id, first name, last name, title and gang name;
     - the race and class names, from WCCRACE and WCCCLASS (left empty
       when the race or class record does not exist);
     - the level;
     - the hair length, hair colour and eye colour as texts, and the sex;
     - the reputation: "Lawful" for a lawful character, otherwise the
       legal level of its evil points ("Neutral", "Outlaw", ...);
     - the session time, the minutes played in earlier sessions, the date
       of the last session, and the lives;
     - the coins carried, added up as one amount in copper farthings.
The pointer fields of *info (hair, eyes, reputation) point into the
game's own tables and must not be changed.  The hair and eye
numbers of the record index those tables without a range check; the
character-creation code presumably stores only valid numbers (inferred),
so a damaged record would be the only way to get a bad index.  The
other text fields are copied with strcpy(); each destination in *info is as
large as the field it is copied from, so a copy can overrun only if a
stored string fills its whole field with no terminating zero.

The WCCUSERS file is selected with setbtv(userbb) for the lookup and
put back with rstbtv() afterwards, so the caller's own Btrieve position
is not disturbed.  Returns 1 when the character was found, 0 when not
(also when name or info is missing or the name is too long; *info is
then untouched).
*/
#endif
int EXPORT
retrieve_public_userinfo(          /* public details of a player by name   */
char *name,                        /*   first name (may be updated)        */
struct pubuser *info)              /*   where to put the details           */
{
     struct race *rac;             /* the character's race record          */
     struct class *cls;            /* the character's class record         */
     int rc;                       /* 1 = character found                  */
#ifdef GCWINNT
     long i;                   /* letter being re-cased in lookup      */
#else
     unsigned i;                   /* letter being re-cased in lookup      */
#endif
     struct player plrbuf;         /* the record read from WCCUSERS        */
     char lookup[NAMELEN+1];       /* working copy of the name             */
#ifndef GCWINNT

#endif
     /* refuse a missing argument or a name longer than any first name    */
#ifdef GCWINNT
     if (name == NULL || info == NULL) {
          return(0);
     }
     if (strlen(name) > NAMELEN) {
#else
     if (name == NULL || info == NULL || strlen(name) > NAMELEN) {
#endif
          return(0);
     }
     /* work on a copy: the spelling is changed while searching           */
     strcpy(lookup,name);
     /* make WCCUSERS the current Btrieve file                            */
#ifdef GCWINNT
     dfaSetBlk(userbb);
#else
     setbtv(userbb);
#endif
     /* try the name as typed                                             */
     rc=fetch_user_by_name(&plrbuf,lookup);
     if (rc == 0) {
          /* not found: capitalise one more letter from the left at a      */
          /* time and try again ("bob", "Bob", "BOb", "BOB")               */
          for (i=0 ; rc == 0 && i < strlen(lookup) ; i++) {
               lookup[i]=toupper(lookup[i]);
               rc=fetch_user_by_name(&plrbuf,lookup);
          }
          /* still not found: now lower one more letter from the second   */
          /* on, keeping the first a capital ("BoB", "Bob")                */
          if (rc == 0) {
               for (i=1 ; rc == 0 && i < strlen(lookup) ; i++) {
                    lookup[i]=tolower(lookup[i]);
                    rc=fetch_user_by_name(&plrbuf,lookup);
               }
          }
     }
     if (rc == 1) {
          /* hand the stored spelling of the name back to the caller        */
          strcpy(name,plrbuf.firstname);
          /* the race and class records (cached by the game; NULL when     */
          /* the number is not in WCCRACE / WCCCLASS)                      */
          rac=get_race_data(plrbuf.race);
          cls=get_class_data(plrbuf.class);
          /* clear the whole result so that unset fields are empty, then   */
          /* copy the names and the texts the player chose                 */
          setmem(info,sizeof(struct pubuser),0);
          strcpy(info->userid,plrbuf.userid);
          strcpy(info->name,plrbuf.firstname);
          strcpy(info->lastname,plrbuf.lastname);
          strcpy(info->title,plrbuf.title);
          strcpy(info->gang,plrbuf.gang);
          /* race and class names, when the records exist (the fields     */
          /* stay empty from the clearing above otherwise)                */
          if (rac != NULL) {
               strcpy(info->race,rac->name);
          }
          if (cls != NULL) {
               strcpy(info->classname,cls->name);
          }
          info->level=plrbuf.level;
          /* looks: the stored numbers are turned into the game's texts    */
          /* from its name tables (hairlengths[], haircolors[], ...)       */
          info->hairlen=hairlengths[plrbuf.hairlen];
          info->haircolor=haircolors[plrbuf.haircol];
          /* two more bytes of the record that the add-on interface passes */
          /* on unchanged (what they hold is not known)                    */
#ifdef GCWINNT
          info->sparelook1=plrbuf.sparelook1;
#else
          info->unk_0xAA=plrbuf.unk_0x6cf;
#endif
          info->eyecolor=eyecolors[plrbuf.eyecol];
#ifdef GCWINNT
          info->sparelook2=plrbuf.sparelook2;
#else
          info->unk_0xAF=plrbuf.unk_0x6d1;
#endif
          info->sex=plrbuf.sex;
          /* reputation: a lawful character always shows "Lawful",        */
          /* everyone else the name of the legal level of their evil points */
          info->reputation=(plrbuf.lawful == FORCEDLAWFUL) ? "Lawful"
                           : legalnames[get_legal_level(plrbuf.evil)];
          /* time and date fields, copied as they are in the record: the   */
          /* ticks of the last session (about two per minute, inferred),  */
          /* the minutes played in the sessions before it and the date it  */
          /* was last played (a date as today() gives it, inferred)       */
          info->sesstime=plrbuf.sesstime;
          info->playtime=plrbuf.lifemins;
          info->lastdate=plrbuf.lastdate;
          info->lives=plrbuf.lives;
          /* everything the character carries, as one amount in copper     */
          /* farthings (the arguments run from runic coins to copper)      */
          info->wealth=convert_currency(plrbuf.runic,plrbuf.platinum,
                                        plrbuf.gold,plrbuf.silver,
                                        plrbuf.copper);
     }
     /* put the caller's previous Btrieve file back                       */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(rc);
}

/*
Called by an add-on to take money from the character on channel unum
(the price of something the add-on offers, inferred).  The amount
is in copper farthings, the smallest coin; deduct_currency() pays it
with the coins the character carries (largest coins first, breaking a
coin when needed), without a message to the player (its last argument,
show, is 0).  deduct_currency() first asks check_currency() whether the
character can pay, and gives up (nothing taken) when not.  The amount is
compared as an unsigned number there, so a negative amount looks like
billions of copper and is refused for any realistic purse (read in the
LJNUTIL reconstruction; the original was not run).  Loads the record if
needed (see addon_adding_life_to_user() for what that means), saves it
afterwards and releases it again if it was loaded only for this.
Despite its name the function never adds money: it passes the amount
straight to deduct_currency().  Returns deduct_currency()'s result (1
when the money was taken, 0 when it gave up), or 0 when there is no
character on the channel or the amount is 0.  The record is saved even
when nothing was taken (original behaviour; harmless).
*/
int EXPORT
addon_adjust_user_wealth(          /* take money from a character          */
int unum,                          /*   channel of the character           */
long amount)                       /*   amount in copper                   */
{
     struct player *plr;           /* the channel's in-memory record       */
     int rc;                       /* result handed back to the add-on     */
     char loaded;                  /* record was loaded here, so free it   */

     /* nothing to do without a record or for an amount of zero           */
     plr=get_player(unum);
     rc=0;
     loaded=FALSE;
     if (plr != NULL && amount != 0L) {
          /* an empty user-id means the record is not loaded: load it      */
          if (plr->userid[0] == '\0') {
               if (!load_player(unum)) {
                    return(rc);
               }
               loaded=TRUE;
          }
          /* take the copper from the carried coins, quietly, and save     */
          if (plr->firstname[0] != '\0') {
               /* arguments: runic, platinum, gold, silver, copper, then   */
               /* show = 0 so that the player is not told what was taken  */
               rc=deduct_currency(unum,0L,0L,0L,0L,amount,0);
               save_player(unum);
          }
          /* give back the record if it was loaded only for this           */
          if (loaded) {
               clear_player(unum);
          }
     }
     return(rc);
}

/*
Called by an add-on to read a setting from MajorMUD's INI file
(WCCMMUD.INI), which lets add-ons keep their own settings there.
Returns the value text (what follows the '=' on the first line that
begins with the key, ignoring case; a longer option name that starts
with the key also matches), or NULL when the key is not present (see
get_ini_value() in LJNLOG).  The file is read again on every call.
The text lies in a buffer inside the game that the next call
overwrites, so the add-on must copy it if it needs it later, and must
not change it.
*/
char * EXPORT
get_mud_ini_value(                 /* read a MajorMUD INI setting          */
char *key)                         /*   name of the setting                */
{
     return(get_ini_value(key));
}

/*
Called by prf_menu() (LJNPRMPT) while the game's main menu is drawn,
after the race-change line and before the sysop entry: each add-on's
menudisplay hook adds its own menu lines to the output buffer (inferred:
the hook takes no arguments, so it writes with prf() for the current
channel, and prf_menu() sends the buffer afterwards).  The hooks run in
the order the add-ons registered.  A registered add-on must supply this
hook: it is called without a NULL check (original behaviour; add-ons are
trusted code installed by the sysop).
*/
void
call_addon_menu_hooks(void)        /* let add-ons add their menu lines     */
{
     int i;                        /* add-on slot                          */

     /* ask every registered add-on, in registration order                */
     for (i=0 ; i < naddons ; i++) {
          if (addons[i] != NULL) {
               (*addons[i]->menudisplay)();
          }
     }
}

/*
Called by ljngame_sttrou() (LJNGAME, 3:6C13) when a player types
something at the main menu: only when the line is not empty (margc is not
0) and the game's own menu choices have not matched it.  The add-ons'
menucommand hooks are asked in turn; the first one that returns nonzero
has taken care of the input and the search stops (later add-ons are not
asked).  The hooks take no arguments, so an add-on reads the typed words
from the kernel's margc and margv (inferred).

When an add-on handles the input the game skips its own reply and its
"[MAJORMUD]:" prompt and goes straight to the end of the input handler
(3:778C: update_sysop_status(UST_IDLE) and return 1), so whatever the
player is to see next, such as a prompt, must come from the add-on
(inferred from that jump).  If no add-on takes the input the game goes on
to show "Invalid Option." (the string at seg36:693B, pushed at 3:6C4A) and
the prompt.  Returns 1 when an add-on handled it, 0 when none did.  Like
the menu hook, the command hook is called without a NULL check (original
behaviour).
*/
int
call_addon_command_hooks(void)     /* offer a menu choice to the add-ons   */
{
     int i;                        /* add-on slot                          */

     /* ask the add-ons in order until one says it used the input         */
     for (i=0 ; i < naddons ; i++) {
          if (addons[i] != NULL && (*addons[i]->menucommand)() != 0) {
               return(1);
          }
     }
     return(0);
}

/*
Called by load_mud_ini() (LJNLOG) after the INI settings have been read
again, so that each add-on can reload its own settings (reloadini hook;
an add-on would use get_mud_ini_value() for that, inferred).  Every
registered add-on is called, in registration order, with no arguments;
the hook is called without a NULL check (original behaviour).
*/
void
call_addon_ini_hooks(void)         /* tell add-ons the INI file was read   */
{
     int i;                        /* add-on slot                          */

     /* every add-on gets the news, whatever the others do                */
     for (i=0 ; i < naddons ; i++) {
          if (addons[i] != NULL) {
               (*addons[i]->reloadini)();
          }
     }
}

/*
Called by display_user_desc() (LJNDISP) when a player looks at another
player, after the description message and before the equipment list.
Each add-on with a userdesc hook (the only hook that may be NULL) is
given the channel of the player being looked at; when the hook puts
text in the output buffer and returns nonzero, that text is sent to the
looking player with tell_user().  A hook that returns 0 gets nothing sent
here (any text it wrote stays in the output buffer and goes out with the
game's next output; inferred).  All add-ons are asked, so several can
add a line each.  Always returns 0 (the caller ignores it).
*/
int
call_addon_desc_hooks(             /* let add-ons add to a player's looks  */
int target,                        /*   channel of the player looked at    */
int unum)                          /*   channel of the player looking      */
{
     int i;                        /* add-on slot                          */

     /* ask each add-on that has a description hook                       */
     for (i=0 ; i < naddons ; i++) {
          if (addons[i] != NULL && addons[i]->userdesc != NULL
           && (*addons[i]->userdesc)(target) != 0) {
               /* the hook wrote a line in the output buffer: show it     */
               /* to the player who is looking                            */
               tell_user(unum);
          }
     }
     return(0);
}
