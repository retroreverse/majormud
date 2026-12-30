/***************************************************************************
 *                                                                         *
 *   LJNTOP.C                                                              *
 *                                                                         *
 *   The experience "top list" behind the TOPTEN command.  The list is     *
 *   the global array topten[] (100 entries, defined in LJNGAME.C),        *
 *   sorted by experience, highest first; LJNDISP.C shows it               *
 *   (display_topten() and friends).  generate_top_list() builds the list  *
 *   from the whole WCCUSERS file when the module starts.  On the way it   *
 *   converts any character still on the pre-1.11 experience scheme        *
 *   (restructure_experience(), noted in "log.log") and saves the record.  *
 *   Characters the sysop has left out of TOPTEN are skipped, and an       *
 *   entry is marked "EDITED" when the character's immortal byte is set.   *
 *   update_top_list() puts one player into the list at the place the      *
 *   player's experience earns; it runs whenever a player's autocombat     *
 *   stops.  remove_reroll() takes a player out when the character is      *
 *   deleted (called by commit_suicide()).  update_edit() is meant to      *
 *   refresh the "EDITED" marks when the module's settings are reloaded,   *
 *   but in fact it never changes anything (see the function).             *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Data.  This file has no variables of its own and no file-local (STATIC)
functions: all four functions are exported.  The list they work on is
LJNGAME.C's topten[] (seg36:0F4E), which update_edit() and
generate_top_list() receive as a pointer and remove_reroll() and
update_top_list() use directly.

Every list entry is a struct topentry, and every one of them has an nrecs
field, but only entry 0's nrecs means anything: it is the number of
entries in use.  The functions below copy whole entries, which carries
the nrecs field along with the rest, so the field of any other entry
holds no usable value (see remove_reroll() and update_top_list() for
what that leads to).

The data segment of this file (seg80, 0x5F bytes, no relocations) holds
string literals only, starting at ds80:0000, in the order in which they
first appear in the file:

     ds80:0000  "%s"
     ds80:0002  ""          (the terminating zero of "%s", merged by -d)
     ds80:0003  "EDITED"
     ds80:000A  "log.log"
     ds80:0012  "w+"
     ds80:0015  "Restructured experience for %s\n"
     ds80:0035  "userid = %s  exp = %lu  new_Exp = %lu%lu\n"

The last literal ends at ds80:005E, the last byte of the segment, so
there is no uninitialised data and no function-static variable either.
*/

/*
Refreshes the "EDITED" marks of the experience top list after the sysop
reloads the module's settings (its one caller is reload__wccmmud(),
3:0EF5).  It reads every character in WCCUSERS from the first record to
the last, skips the ones left out of TOPTEN, and is meant to find each
remaining character's entry in the list and set the entry's mark to
"EDITED" when the character's immortal byte is set, or to "" otherwise.
The parameter is the list to refresh (topten[]); nothing is returned.
Side effects: WCCUSERS becomes the current Btrieve file and its record
position moves through the whole file; the list should be changed, but
see the next paragraph.

(sic) The test that should find the character's entry compares the two
user-id arrays as pointers (34:008E-00A8), not their text with strcmp().
The list lives in LJNGAME.C's data and the record copy on the stack, so
the two addresses are never equal and the function never changes any
mark.  The marks that generate_top_list() set when the module started
stay as they are.
*/
void EXPORT
update_edit(                       /* refresh the top list's EDITED marks  */
struct topentry *list)             /*   the list, topten[]                 */
{
     int i;                        /* record counter                       */
     int j;                        /* index into the list                  */
     int cnt;                      /* number of characters in WCCUSERS     */
     int nlist;                    /* number of entries in the list        */
     struct player rec;            /* the character read from WCCUSERS     */

     /* entry 0 of the list carries the number of entries in use */
     nlist=list->nrecs;
     /* make WCCUSERS the current file and count its characters */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     cnt=(int)dfaCountRec();
#else
     setbtv(userbb);
     cnt=(int)cntrbtv();
#endif
     /* nothing to do if the file is not open or is empty; otherwise go */
     /* to the first record in key 0 (user-id) order                    */
#ifdef GCWINNT
     if (userbb != NULL && dfaQueryLO(0)) {
#else
     if (userbb != NULL && qlobtv(0)) {
#endif
          for (i=0 ; i < cnt ; i++) {
               /* read the character at the current position */
#ifdef GCWINNT
               dfaAbsRec(&rec,0);
#else
               gcrbtv(&rec,0);
#endif
               /* characters the sysop left out of TOPTEN have no entry */
               if (!(rec.settings&PS_NOTOPTEN)) {
                    for (j=0 ; j < nlist ; j++) {
                         /*
                         (sic) meant to be strcmp(list[j].userid,
                         rec.userid) == 0; as written it compares two
                         addresses that are never equal, so the mark
                         below is never rewritten.
                         */
#ifdef GCWINNT
                         if (rec.userid == list[j].userid) {
#else
                         if (list[j].userid == rec.userid) {
#endif
                              /* mark immortal characters EDITED */
                              if (rec.immortal) {
                                   sprintf(list[j].edited,"%s","EDITED");
                              }
                              else {
                                   sprintf(list[j].edited,"%s","");
                              }
                         }
                    }
               }
               /* step to the next character in key order */
#ifdef GCWINNT
               dfaQueryNX();
#else
               qnxbtv();
#endif
          }
     }
}

/*
Builds the experience top list from scratch when the module starts (its
one caller is init__wccmmud(), 3:1E4D).  The parameter is the list to
build (topten[]); nothing is returned.  The list is first filled with
blank entries.  Then every character in WCCUSERS is read, from the first
record to the last:

  * A character the sysop has left out of TOPTEN is not listed, and the
    count kept in entry 0 is lowered by one.
  * A character still on the old experience scheme (flag PF_NEWEXP
    clear) is converted with restructure_experience(), the change is
    noted in the file "log.log", and the record is written back to
    WCCUSERS.
  * The character is then placed in the list by experience (billions
    first, then the remainder below a billion).  Walking down the list,
    wherever the character has more experience than an entry (or exactly
    as much), the character takes that slot and the entry that was there
    is carried on down in its place, so the list stays sorted, highest
    first.  An entry is marked "EDITED" when the character's immortal
    byte is set.

Entry 0's nrecs ends up as the number of characters listed, at most
NTOPLIST.  The very first record read takes the first slot it reaches
and the walk stops there (the rest of the list is still blank then);
every later record walks the whole list.  (The test is on the record
counter, so when the first record is one the sysop left out, no record
gets this shortcut; the blank entries are then just carried down the
list, which changes nothing; inferred from the code.)

The log file is opened "w+" (emptied) on every start and is never
closed; the result of fopen() is not checked.

(sic) The placing step is written out three times below, once for each
way of qualifying for a slot.  Only the third copy (exactly as much
experience) carries the pushed-out entry's own "EDITED" mark along: the
first two clear the flag when that entry is not marked but never set it
when it is.  A marked entry carried on by them takes the flag of the
entry carried before it, and so loses its mark when that flag was 0.

(sic) The blank entry copied into every slot has its nrecs field left
unset (whatever the stack held), so apart from entry 0, whose count is
stored straight afterwards, the entries start with a meaningless nrecs.
*/
void EXPORT
generate_top_list(                 /* build the top list from WCCUSERS     */
struct topentry *list)             /*   the list, topten[]                 */
{
     struct player *plr;           /* the character being placed (= &rec)  */
     int i;                        /* record counter                       */
     int j;                        /* index into the list                  */
     int cnt;                      /* number of characters in WCCUSERS     */
     int edited;                   /* TRUE = the entry being placed (*plr) */
                                   /*   gets the EDITED mark               */
     FILE *fp;                     /* the conversion log, "log.log"        */
     struct player rec;            /* the record read from WCCUSERS        */
     struct topentry tmp;          /* holds an entry pushed out of a slot  */
     struct topentry blank;        /* an empty entry                       */

     /* the conversion log; emptied on every start */
     fp=fopen("log.log","w+");
     /* start with clean buffers */
     setmem(&rec,sizeof(struct player),0);
     setmem(&tmp,sizeof(struct topentry),0);
     plr=&rec;
     /* a blank entry, used to clear the list and the holding entry */
     sprintf(blank.userid,"%s","");
     sprintf(blank.name,"%s","");
     sprintf(blank.lastname,"%s","");
     blank.classnum=0;             /* class 0 = empty entry                */
     sprintf(blank.gang,"%s","");
     blank.exphi=0L;
     blank.explo=0L;
     sprintf(blank.edited,"%s","");
     /* clear every entry of the list */
     for (i=0 ; i < NTOPLIST ; i++) {
          list[i]=blank;
     }
     /* make WCCUSERS the current file; entry 0 keeps the count of its */
     /* characters                                                      */
#ifdef GCWINNT
     dfaSetBlk(userbb);
     cnt=(int)dfaCountRec();
#else
     setbtv(userbb);
     cnt=(int)cntrbtv();
#endif
     list->nrecs=cnt;
     /* nothing more to do if the file is not open or is empty; otherwise */
     /* go to the first record in key 0 (user-id) order                    */
#ifdef GCWINNT
     if (userbb != NULL && dfaQueryLO(0)) {
#else
     if (userbb != NULL && qlobtv(0)) {
#endif
          for (i=0 ; i < cnt ; i++) {
               /* read the character at the current position */
#ifdef GCWINNT
               dfaAbsRec(plr,0);
#else
               gcrbtv(plr,0);
#endif
               if (!(plr->settings&PS_NOTOPTEN)) {
                    /* entries of immortal characters are marked EDITED */
                    if (plr->immortal) {
                         edited=TRUE;
                    }
                    else {
                         edited=FALSE;
                    }
                    /* write out whatever the log holds so far */
                    fflush(fp);
                    if (!(plr->flags&PF_NEWEXP)) {
                         /*
                         Still on the experience scheme of the versions
                         before 1.11: convert it, note it in the log
                         and save the converted record.
                         */
                         restructure_experience(plr);
                         fprintf(fp,"Restructured experience for %s\n",
                                 plr->firstname);
                         /*
                         The old total and the new billions/remainder
                         pair.  (sic) The pair is printed side by side
                         without zero padding, so the new figure only
                         reads right below one billion.
                         */
                         fprintf(fp,
                                 "userid = %s  exp = %lu  new_Exp = %lu%lu\n",
                                 plr->userid,plr->exp,plr->expbil,
                                 plr->exprem);
                         fflush(fp);
#ifdef GCWINNT
                         dfaUpdateDup(plr);
#else
                         dupdbtv(plr);
#endif
                    }
                    /*
                    Walk down the list.  Wherever this character has
                    more experience than an entry, or exactly as much,
                    the character takes the entry's slot and the entry
                    is carried on down.  The record buffer (*plr) holds
                    whatever is being carried; the record was saved above
                    when it needed saving, so overwriting the buffer is
                    safe.  Each slot is filled in three steps: (1) keep
                    the pushed-out entry in tmp, (2) write the carried
                    character into the slot, (3) load the pushed-out
                    entry into *plr to be carried on.
                    */
                    for (j=0 ; j < NTOPLIST ; j++) {
                         if (plr->expbil > list[j].exphi) {
                              /* more billions than this entry */
                              if (i == 0) {
                                   /* first record: fill slot j and stop */
                                   sprintf(list[j].userid,"%s",plr->userid);
                                   sprintf(list[j].name,"%s",plr->firstname);
                                   sprintf(list[j].lastname,"%s",
                                           plr->lastname);
                                   list[j].classnum=plr->class;
                                   sprintf(list[j].gang,"%s",plr->gang);
                                   list[j].exphi=plr->expbil;
                                   list[j].explo=plr->exprem;
                                   if (edited == TRUE) {
                                        sprintf(list[j].edited,"%s","EDITED");
                                        /* (no effect: sprintf ended it) */
                                        list[j].edited[strlen(list[j].edited)]=
                                             '\0';
                                   }
                                   else {
                                        sprintf(list[j].edited,"%s","");
                                   }
                                   break;
                              }
                              else {
                                   /* (1) keep the pushed-out entry */
                                   tmp=list[j];
                                   /* (2) fill slot j from *plr */
                                   sprintf(list[j].userid,"%s",plr->userid);
                                   sprintf(list[j].name,"%s",plr->firstname);
                                   sprintf(list[j].lastname,"%s",
                                           plr->lastname);
                                   list[j].classnum=plr->class;
                                   sprintf(list[j].gang,"%s",plr->gang);
                                   list[j].exphi=plr->expbil;
                                   list[j].explo=plr->exprem;
                                   if (edited == TRUE) {
                                        sprintf(list[j].edited,"%s","EDITED");
                                        /* (no effect: sprintf ended it) */
                                        list[j].edited[strlen(list[j].edited)]=
                                             '\0';
                                   }
                                   else {
                                        sprintf(list[j].edited,"%s","");
                                   }
                                   /* (3) carry the pushed-out entry on */
                                   /* down in *plr                      */
                                   sprintf(plr->userid,"%s",tmp.userid);
                                   sprintf(plr->firstname,"%s",tmp.name);
                                   sprintf(plr->lastname,"%s",tmp.lastname);
                                   plr->class=tmp.classnum;
                                   sprintf(plr->gang,"%s",tmp.gang);
                                   plr->expbil=tmp.exphi;
                                   plr->exprem=tmp.explo;
                                   /* (sic) never sets edited=TRUE for a */
                                   /* marked entry (see above)          */
                                   if (strcmp(tmp.edited,"EDITED") == 0) {
                                   }
                                   else {
                                        edited=FALSE;
                                   }
                                   /* clear the holding entry */
                                   tmp=blank;
                              }
                         }
                         else if (plr->expbil == list[j].exphi) {
                              if (plr->exprem > list[j].explo) {
                                   /* same billions, more remainder */
                                   if (i == 0) {
                                        /* first record: fill slot j and */
                                        /* stop                          */
                                        sprintf(list[j].userid,"%s",
                                                plr->userid);
                                        sprintf(list[j].name,"%s",
                                                plr->firstname);
                                        sprintf(list[j].lastname,"%s",
                                                plr->lastname);
                                        list[j].classnum=plr->class;
                                        sprintf(list[j].gang,"%s",plr->gang);
                                        list[j].exphi=plr->expbil;
                                        list[j].explo=plr->exprem;
                                        if (edited == TRUE) {
                                             sprintf(list[j].edited,"%s",
                                                     "EDITED");
                                             /* (no effect: sprintf ended */
                                             /* it)                       */
                                             list[j].edited[strlen(
                                                  list[j].edited)]='\0';
                                        }
                                        else {
                                             sprintf(list[j].edited,"%s","");
                                        }
                                        break;
                                   }
                                   else {
                                        /* (1) keep the pushed-out entry */
                                        tmp=list[j];
                                        /* (2) fill slot j from *plr */
                                        sprintf(list[j].userid,"%s",
                                                plr->userid);
                                        sprintf(list[j].name,"%s",
                                                plr->firstname);
                                        sprintf(list[j].lastname,"%s",
                                                plr->lastname);
                                        list[j].classnum=plr->class;
                                        sprintf(list[j].gang,"%s",plr->gang);
                                        list[j].exphi=plr->expbil;
                                        list[j].explo=plr->exprem;
                                        if (edited == TRUE) {
                                             sprintf(list[j].edited,"%s",
                                                     "EDITED");
                                             /* (no effect: sprintf ended */
                                             /* it)                       */
                                             list[j].edited[strlen(
                                                  list[j].edited)]='\0';
                                        }
                                        else {
                                             sprintf(list[j].edited,"%s","");
                                        }
                                        /* (3) carry the pushed-out entry */
                                        /* on down in *plr                */
                                        sprintf(plr->userid,"%s",tmp.userid);
                                        sprintf(plr->firstname,"%s",tmp.name);
                                        sprintf(plr->lastname,"%s",
                                                tmp.lastname);
                                        plr->class=tmp.classnum;
                                        sprintf(plr->gang,"%s",tmp.gang);
                                        plr->expbil=tmp.exphi;
                                        plr->exprem=tmp.explo;
                                        /* (sic) never sets edited=TRUE  */
                                        /* for a marked entry            */
                                        if (strcmp(tmp.edited,"EDITED") == 0) {
                                        }
                                        else {
                                             edited=FALSE;
                                        }
                                        /* clear the holding entry */
                                        tmp=blank;
                                   }
                              }
                              else if (plr->exprem == list[j].explo) {
                                   /* exactly as much experience */
                                   if (i == 0) {
                                        /* first record: fill slot j and */
                                        /* stop                          */
                                        sprintf(list[j].userid,"%s",
                                                plr->userid);
                                        sprintf(list[j].name,"%s",
                                                plr->firstname);
                                        sprintf(list[j].lastname,"%s",
                                                plr->lastname);
                                        list[j].classnum=plr->class;
                                        sprintf(list[j].gang,"%s",plr->gang);
                                        list[j].exphi=plr->expbil;
                                        list[j].explo=plr->exprem;
                                        if (edited == TRUE) {
                                             sprintf(list[j].edited,"%s",
                                                     "EDITED");
                                             /* (no effect: sprintf ended */
                                             /* it)                       */
                                             list[j].edited[strlen(
                                                  list[j].edited)]='\0';
                                        }
                                        else {
                                             sprintf(list[j].edited,"%s","");
                                        }
                                        break;
                                   }
                                   else {
                                        /* (1) keep the pushed-out entry */
                                        tmp=list[j];
                                        /* (2) fill slot j from *plr */
                                        sprintf(list[j].userid,"%s",
                                                plr->userid);
                                        sprintf(list[j].name,"%s",
                                                plr->firstname);
                                        sprintf(list[j].lastname,"%s",
                                                plr->lastname);
                                        list[j].classnum=plr->class;
                                        sprintf(list[j].gang,"%s",plr->gang);
                                        list[j].exphi=plr->expbil;
                                        list[j].explo=plr->exprem;
                                        if (edited == TRUE) {
                                             sprintf(list[j].edited,"%s",
                                                     "EDITED");
                                             /* (no effect: sprintf ended */
                                             /* it)                       */
                                             list[j].edited[strlen(
                                                  list[j].edited)]='\0';
                                        }
                                        else {
                                             sprintf(list[j].edited,"%s","");
                                        }
                                        /* (3) carry the pushed-out entry */
                                        /* on down in *plr                */
                                        sprintf(plr->userid,"%s",tmp.userid);
                                        sprintf(plr->firstname,"%s",tmp.name);
                                        sprintf(plr->lastname,"%s",
                                                tmp.lastname);
                                        plr->class=tmp.classnum;
                                        sprintf(plr->gang,"%s",tmp.gang);
                                        plr->expbil=tmp.exphi;
                                        plr->exprem=tmp.explo;
                                        /* this copy, unlike the two     */
                                        /* above, keeps the carried      */
                                        /* entry's own EDITED mark       */
                                        if (strcmp(tmp.edited,"EDITED") == 0) {
                                             edited=TRUE;
                                        }
                                        else {
                                             edited=FALSE;
                                        }
                                        /* clear the holding entry */
                                        tmp=blank;
                                   }
                              }
                         }
                    }
               }
               else {
                    /* left out of TOPTEN: one character fewer listed */
                    list->nrecs--;
               }
               /* step to the next character in key order */
#ifdef GCWINNT
               dfaQueryNX();
#else
               qnxbtv();
#endif
          }
     }
     /* the list holds at most NTOPLIST entries */
     if (list->nrecs > NTOPLIST) {
          list->nrecs=NTOPLIST;
     }
}

/*
Takes one player out of the experience top list.  Used when a character
is deleted (its one caller is commit_suicide(), 30:0ABC, on the last life
or after the SUICIDE command).  The parameter is the user number (channel)
of the player.  The player's entry is found by user-id; the entries below
it move up one place, the last one is cleared, and the count kept in
entry 0 is lowered by one.  Returns 0 (changing nothing) when the user
number is negative, the list count is negative or there is no player
record for the channel, otherwise 1 (also when the player was not in the
list).  The caller ignores the result.

(sic) Two side effects of copying whole entries (see the Data note above)
look unintended.  When the player holds entry 0, the move-up copies entry
1 over entry 0 and with it entry 1's nrecs, which then takes the place of
the count before it is lowered by one.  When the player is the only entry
in the list, entry 0 is overwritten by the blank entry, whose nrecs was
never set.  In both cases the count kept in entry 0 is a stale value
afterwards (inferred from the code; not tested against a live list).
*/
int EXPORT
remove_reroll(                     /* take a player off the top list       */
int unum)                          /*   channel of the player              */
{
     int i;                        /* index into the list                  */
     int cnt;                      /* number of entries in use             */
     int found;                    /* TRUE = the player has an entry       */
     int idx;                      /* index of the player's entry          */
     int j;                        /* index while moving entries up        */
     struct player *plr;           /* the player's record                  */
     struct topentry blank;        /* an empty entry                       */

     found=FALSE;
     idx=0;
     /* entry 0 of the list carries the number of entries in use */
     cnt=topten[0].nrecs;
     /* a blank entry, to clear the place left free at the end */
     sprintf(blank.userid,"%s","");
     sprintf(blank.name,"%s","");
     sprintf(blank.lastname,"%s","");
     blank.classnum=0;             /* class 0 = empty entry                */
     sprintf(blank.gang,"%s","");
     blank.exphi=0L;
     blank.explo=0L;
     sprintf(blank.edited,"%s","");
     /* refuse a bad user number or a damaged count */
     if (unum < 0 || cnt < 0) {
          return(0);
     }
     /* the player's record (NULL if there is no such player) */
     plr=get_player(unum);
     if (plr == NULL) {
          return(0);
     }
     /* find the player's entry (the last one, if there are two) */
     for (i=0 ; i < cnt ; i++) {
          if (strcmp(topten[i].userid,plr->userid) == 0) {
               found=TRUE;
               idx=i;
          }
     }
     if (found) {
          /* move the entries below it up one place */
          for (j=idx ; j < cnt-1 ; j++) {
               topten[j]=topten[j+1];
          }
          /* clear the last entry; one entry fewer in use */
          topten[cnt-1]=blank;
          topten[0].nrecs--;
     }
     return(1);
}

/*
Brings one player's entry in the experience top list (topten[], the
TOPTEN list, kept highest experience first) up to date.  The parameter
is the user number (channel) of the player.  Its only caller is
display_autocombat_broken() in LJNACMB (15:00BF), which runs whenever a
player's autocombat stops, so the list presumably follows the experience
won in combat (inferred from the caller's name).  The caller ignores the
result.

The list holds topten[0].nrecs entries.  At start-up generate_top_list()
first fills all NTOPLIST (100) slots with a blank entry (empty names, no
class, no experience), then the list, and caps the count at NTOPLIST.
Experience is kept in two parts, billions (exphi) and the remainder
below a billion (explo), and every comparison below looks at the
billions first and at the remainder only when the billions are equal.
The function works in two passes:

  * If the player is already on the list, the first loop refreshes the
    entry's names, experience and "EDITED" mark.  Each pass then lets
    the entry "bubble" towards its new place: upwards, one swap at a
    time, while the entry above it has less experience, or downwards
    while the entry below it has more.

  * If the player is not on the list, the player is compared with the
    slot just past the last entry, topten[count] (normally an empty
    entry).  With more experience than that slot, the player is written
    into it.  While the list has fewer than NTOPLIST-1 entries it grows
    by one and the old contents of the slot move one place down;
    otherwise the slot is just overwritten.  Either way the player now
    counts as found, so the second pass bubbles the new entry up to its
    place.

The count, which may have grown, is stored back in topten[0].nrecs at
the end (swaps move entry 0's nrecs field around with the entries, and
this store puts it right).  Returns 1 when the list was processed, or 0
(and changes nothing) when the user number or the list count is negative
or when there is no such player (get_player() returns NULL).  This
function does not look at the player's PS_NOTOPTEN setting, which the
start-up build in generate_top_list() honours.

The original's quirks are kept as they are (marked (sic) below):
  * the downward move stops early, because its "stop" test is the
    reverse of the upward one;
  * one downward swap copies entry 1 over the player's entry instead
    of moving that entry, so the player's entry is lost and entry 1 is
    doubled;
  * the "stop" and "down" flags are never cleared between loops or
    passes;
  * the bubbling reads topten[i-2] and topten[i+2] without checking
    that they lie inside the array (topten[-1] when i is 1, and
    topten[100] or beyond near a full list).
*/
int EXPORT
update_top_list(                   /* move a player to the TOPTEN place    */
int unum)                          /*   player's user number               */
{
     int i;                        /* index into topten[]                  */
     int pass;                     /* which of the two passes              */
     int cnt;                      /* number of entries in the list        */
     int found;                    /* TRUE = the player has an entry       */
     int stop;                     /* TRUE = this swap is the last one     */
     int down;                     /* TRUE = the entry has to move down    */
     struct player *plr;           /* the player's record                  */
     struct topentry tmp;          /* holds one entry during a swap        */

     /* nothing found or decided yet */
     found=FALSE;
     stop=FALSE;
     down=FALSE;
     /* the number of entries is kept in the first entry's nrecs field */
     cnt=topten[0].nrecs;
     /* (sic?) never read: tmp is always filled by a whole-entry copy */
     /* before it is used                                              */
     tmp.nrecs=cnt;
     /* refuse a bad user number or a damaged count */
     if (unum < 0 || cnt < 0) {
          return(0);
     }
     /* the player's record (NULL if there is no such player) */
     plr=get_player(unum);
     if (plr == NULL) {
          return(0);
     }
     /*
     Look for the player's entry by user-id.  If there is one, copy the
     player's current names and experience into it, and mark it "EDITED"
     when the immortal byte of the record is set (blank otherwise).
     */
     for (i=0 ; i < cnt ; i++) {
          if (strcmp(topten[i].userid,plr->userid) == 0) {
               sprintf(topten[i].name,"%s",plr->firstname);
               sprintf(topten[i].lastname,"%s",plr->lastname);
               topten[i].exphi=plr->expbil;
               topten[i].explo=plr->exprem;
               if (plr->immortal) {
                    sprintf(topten[i].edited,"%s","EDITED");
               }
               else {
                    sprintf(topten[i].edited,"%s","");
               }
               found=TRUE;
               break;
          }
     }
     /* two passes: the second one finishes what the first started */
     for (pass=0 ; pass < 2 ; pass++) {
          if (found == TRUE) {
               /*
               The player is on the list.  Walk it from the slot past the
               end towards the top.  At the player's entry, swap it with
               the entry above while that one has less experience; the
               walk then meets the entry again one place higher and goes
               on.  If the player turns out to have less experience than
               the entry below, the entry has to move down instead: note
               that and stop.
               */
               for (i=cnt ; i > 0 ; i--) {
                    if (strcmp(topten[i].userid,plr->userid) == 0) {
#ifdef GCWINNT
                         if (topten[i].exphi > topten[i-1].exphi) {
#else
                         if (topten[i-1].exphi < topten[i].exphi) {
#endif
                              /* more billions than the entry above */
#ifdef GCWINNT
                              if (topten[i].exphi < topten[i-2].exphi) {
#else
                              if (topten[i-2].exphi > topten[i].exphi) {
#endif
                                   /* the entry 2 above has more: done */
                                   /* after this swap                  */
                                   stop=TRUE;
                              }
                              /* swap with the entry above */
                              tmp=topten[i-1];
                              topten[i-1]=topten[i];
                              topten[i]=tmp;
                              if (stop == TRUE) {
                                   break;
                              }
                         }
                         else if (topten[i].exphi < topten[i+1].exphi) {
                              /* fewer billions than the entry below */
                              down=TRUE;
                              break;
                         }
#ifdef GCWINNT
                         else if (topten[i].exphi == topten[i-1].exphi) {
#else
                         else if (topten[i-1].exphi == topten[i].exphi) {
#endif
                              /* same billions as above: the remainder */
                              /* decides                                */
#ifdef GCWINNT
                              if (topten[i].explo > topten[i-1].explo) {
#else
                              if (topten[i-1].explo < topten[i].explo) {
#endif
                                   /* more remainder than the entry     */
                                   /* above; the entry 2 above is judged */
                                   /* by its remainder alone             */
#ifdef GCWINNT
                                   if (topten[i].explo < topten[i-2].explo) {
#else
                                   if (topten[i-2].explo > topten[i].explo) {
#endif
                                        /* larger remainder 2 above: */
                                        /* done after this swap       */
                                        stop=TRUE;
                                   }
                                   /* swap with the entry above */
                                   tmp=topten[i-1];
                                   topten[i-1]=topten[i];
                                   topten[i]=tmp;
                                   if (stop == TRUE) {
                                        break;
                                   }
                              }
                              else if (topten[i].explo < topten[i+1].explo) {
                                   /* smaller remainder than the entry */
                                   /* below                             */
                                   down=TRUE;
                                   break;
                              }
                         }
                    }
               }
               if (down == TRUE) {
                    /*
                    The entry has to move down.  Walk the list from the
                    top and, at the player's entry, swap it with the
                    entry below while that one has more experience.
                    */
                    for (i=0 ; i < cnt ; i++) {
                         if (strcmp(topten[i].userid,plr->userid) == 0) {
                              if (topten[i].exphi < topten[i+1].exphi) {
                                   /* fewer billions than the entry   */
                                   /* below                            */
                                   /* (sic) the upward walk stops once  */
                                   /* the entry is in place; this stops */
                                   /* while it still has less than the  */
                                   /* entry two below, so it moves one  */
                                   /* place only                        */
                                   if (topten[i].exphi < topten[i+2].exphi) {
                                        stop=TRUE;
                                   }
                                   /* swap with the entry below */
                                   tmp=topten[i+1];
                                   topten[i+1]=topten[i];
                                   topten[i]=tmp;
                                   if (stop == TRUE) {
                                        break;
                                   }
                              }
                              else if (topten[i].exphi == topten[i+1].exphi) {
                                   /* same billions: the remainder */
                                   /* decides                       */
                                   if (topten[i].explo < topten[i+1].explo) {
                                        /* (sic) the same reversed test */
                                        if (topten[i].explo
                                          < topten[i+2].explo) {
                                             stop=TRUE;
                                        }
                                        /*
                                        (sic) meant to swap the entry
                                        with the one below, but the
                                        middle copy takes entry 1
                                        instead of entry i (evidently a
                                        typing slip): the player's entry
                                        is overwritten and entry 1
                                        appears twice
                                        */
                                        tmp=topten[i+1];
                                        topten[i+1]=topten[1];
                                        topten[i]=tmp;
                                        if (stop == TRUE) {
                                             break;
                                        }
                                   }
                              }
                         }
                    }
               }
          }
          else {
               /*
               The player is not on the list.  Compare the player with
               the slot just past the last entry, topten[cnt].
               */
#ifdef GCWINNT
               if (plr->expbil > topten[cnt].exphi) {
#else
               if (topten[cnt].exphi < plr->expbil) {
#endif
                    /* more billions than that slot: the player gets it */
                    if (cnt < NTOPLIST-1) {
                         /*
                         There is room: keep the slot's old contents,
                         write the player into the slot, count the new
                         entry, and put the old contents into the next
                         slot.
                         */
                         tmp=topten[cnt];
                         sprintf(topten[cnt].userid,"%s",plr->userid);
                         sprintf(topten[cnt].name,"%s",plr->firstname);
                         sprintf(topten[cnt].lastname,"%s",plr->lastname);
                         topten[cnt].classnum=plr->class;
                         sprintf(topten[cnt].gang,"%s",plr->gang);
                         topten[cnt].exphi=plr->expbil;
                         topten[cnt].explo=plr->exprem;
                         if (plr->immortal) {
                              sprintf(topten[cnt].edited,"%s","EDITED");
                         }
                         else {
                              sprintf(topten[cnt].edited,"%s","");
                         }
                         cnt++;
                         topten[cnt]=tmp;
                         topten[0].nrecs=cnt;
                    }
                    else {
                         /* no room to grow: overwrite the slot */
                         sprintf(topten[cnt].userid,"%s",plr->userid);
                         sprintf(topten[cnt].name,"%s",plr->firstname);
                         sprintf(topten[cnt].lastname,"%s",plr->lastname);
                         topten[cnt].classnum=plr->class;
                         sprintf(topten[cnt].gang,"%s",plr->gang);
                         topten[cnt].exphi=plr->expbil;
                         topten[cnt].explo=plr->exprem;
                         if (plr->immortal) {
                              sprintf(topten[cnt].edited,"%s","EDITED");
                         }
                         else {
                              sprintf(topten[cnt].edited,"%s","");
                         }
                    }
                    /* the next pass moves the new entry up */
                    found=TRUE;
               }
#ifdef GCWINNT
               else if (plr->expbil == topten[cnt].exphi) {
#else
               else if (topten[cnt].exphi == plr->expbil) {
#endif
                    /* same billions: the player gets the slot if the */
                    /* remainder is larger; the steps are those above   */
#ifdef GCWINNT
                    if (plr->exprem > topten[cnt].explo) {
#else
                    if (topten[cnt].explo < plr->exprem) {
#endif
                         if (cnt < NTOPLIST-1) {
                              tmp=topten[cnt];
                              sprintf(topten[cnt].userid,"%s",plr->userid);
                              sprintf(topten[cnt].name,"%s",plr->firstname);
                              sprintf(topten[cnt].lastname,"%s",
                                      plr->lastname);
                              topten[cnt].classnum=plr->class;
                              sprintf(topten[cnt].gang,"%s",plr->gang);
                              topten[cnt].exphi=plr->expbil;
                              if (plr->immortal) {
                                   sprintf(topten[cnt].edited,"%s","EDITED");
                              }
                              else {
                                   sprintf(topten[cnt].edited,"%s","");
                              }
                              topten[cnt].explo=plr->exprem;
                              cnt++;
                              topten[cnt]=tmp;
                              /* (nrecs is updated after the passes) */
                         }
                         else {
                              sprintf(topten[cnt].userid,"%s",plr->userid);
                              sprintf(topten[cnt].name,"%s",plr->firstname);
                              sprintf(topten[cnt].lastname,"%s",
                                      plr->lastname);
                              topten[cnt].classnum=plr->class;
                              sprintf(topten[cnt].gang,"%s",plr->gang);
                              topten[cnt].exphi=plr->expbil;
                              topten[cnt].explo=plr->exprem;
                              if (plr->immortal) {
                                   sprintf(topten[cnt].edited,"%s","EDITED");
                              }
                              else {
                                   sprintf(topten[cnt].edited,"%s","");
                              }
                         }
                    }
                    /*
                    Set even when the player did not get the slot; the next
                    pass then finds no entry for the player and changes
                    nothing.
                    */
                    found=TRUE;
               }
          }
     }
     /* store the count, which may have grown, back in the first entry */
     topten[0].nrecs=cnt;
     return(1);
}
