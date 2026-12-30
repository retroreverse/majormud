/***************************************************************************
 *                                                                         *
 *   LJNGANG.C                                                             *
 *                                                                         *
 *   MajorMUD gang membership: invitations, joining and leaving.  A gang   *
 *   leader's INVITE puts a pending invitation on a list that lives only   *
 *   in memory (it is lost when the BBS restarts); JOIN consumes one and   *
 *   makes the player a member; LEAVE, UNINVITE, suicide, the leader       *
 *   disbanding the gang and deletion of a character take a member out     *
 *   again, on line or (for UNINVITE of a player who is not in the game)   *
 *   directly in the WCCUSERS file.  A player's membership is nothing more *
 *   than the gang name stored in the character record (player.gang); the  *
 *   gang's own record keeps the member count.  Members who are off line   *
 *   when their gang is disbanded are cleaned up later, when they next     *
 *   enter the game (load_player in LJNUTIL.C).  The commands themselves   *
 *   are in LJNCMDA.C and LJNCMDB.C; gang records are cached by LJNBUFF.C  *
 *   (get_gang_data) and gang messages go out through tell_gang() in       *
 *   LJNTELL.C.                                                            *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Safety limit for every walk along the invitation list.  The list is never
expected to get this long; the cap only makes sure that a damaged list
(a loop in the "next" pointers) cannot hang the BBS.
*/
#define MAXINVWALK    1000         /* most invitations looked at per walk  */

/*
The pending invitations, oldest first, as a singly linked list of
struct ganginv nodes (MAJORMUD.H) allocated with alczer().  The file
keeps both ends: new invitations are appended at the tail.
*/
#ifdef GCWINNT
static struct ganginv *ganginvs=NULL; /* first pending invitation, or NULL    */
static struct ganginv *lastganginv=NULL;/* last one (where the next is added)   */
#else
static struct ganginv *ganginvs;   /* first pending invitation, or NULL    */
static struct ganginv *lastganginv;/* last one (where the next is added)   */
#endif

/*
Records an invitation for player unum to join the gang gangname.  Called
by INVITE MEMBER {user name} (cmd_invite in LJNCMDA.C), which only a gang
leader or lieutenant may use, for a player who is in the game (the target
is looked for in the inviter's room first, then by the action-target
search).  cmd_invite tells the invited player only when this function
returns TRUE; the inviter is told "You have invited ..." in either case.
The gang name passed is the inviter's own (player.gang).

The invitation is appended to the in-memory list unless the same player
already holds an invitation to the same gang.  Returns TRUE when a new
invitation was added, FALSE when the gang does not exist, memory ran out,
or the invitation was a duplicate.

Quirk of the original: the duplicate search starts at the newest
invitation (the tail of the list), not at the first one, and the loop
only runs while there is a node after it, which normally there is not.
So in practice only the newest invitation is compared, and an older
identical invitation is not noticed.  The extra node is harmless: join_gang()
uses the first match and then clears all of the player's invitations.
*/
char EXPORT                        /*   returns TRUE if invitation added   */
invite_to_gang(                    /* invite a player to join a gang       */
int unum,                          /*   channel of the invited player      */
char *gangname)                    /*   gang the invitation is for         */
{
     struct gang *gng;
     struct ganginv *inv,*cur;
     int cnt;

     /* the gang must exist (get_gang_data loads it into the cache) */
     gng=get_gang_data(gangname);
     cnt=0;                           /* nodes looked at so far (cap)      */
     if (gng == NULL) {
          return(FALSE);
     }

     /* build the new invitation node: who, and for which gang */
     inv=(struct ganginv *)alczer(sizeof(struct ganginv));
     if (inv == NULL) {
          return(FALSE);              /* out of memory: no invitation      */
     }
     inv->unum=unum;
     /*
     At most 19 characters are copied; alczer() zeroed the node, so the
     20-byte gang name always ends with a NUL.
     */
     strncpy(inv->gang,gangname,sizeof(inv->gang)-1);
     inv->next=NULL;                  /* it will be the last node          */

     if (ganginvs == NULL) {
#ifndef GCWINNT
          /* the list was empty: the new node is the whole list */
#endif
          ganginvs=inv;
#ifdef GCWINNT
          lastganginv=inv;
#endif
     }
     else {
          /*
          Look for an identical invitation before adding this one.  The
          walk starts at the tail (see the description above), so it
          normally compares just that one node.
          */
          for (cur=lastganginv ; cur->next != NULL && cnt < MAXINVWALK
               ; cur=cur->next) {
               cnt++;
               if (cur->unum == unum && sameas(cur->gang,gangname)) {
                    galfree(inv);     /* already invited: drop the copy    */
                    return(FALSE);
               }
          }
          /* the node the walk stopped on is checked as well (the tail) */
          if (cur->unum == unum && sameas(cur->gang,gangname)) {
               galfree(inv);
               return(FALSE);
          }
          /* no duplicate: link the new invitation in after the last node */
          cur->next=inv;
#ifdef GCWINNT
                    lastganginv=inv;
               }
#else
     }
     /* the new invitation is now the tail of the list */
     lastganginv=inv;
#endif
     return(TRUE);
}

/*
Withdraws pending invitations of player unum: all of them when gangname
is NULL, otherwise only those for that gang.  Called when the player
leaves the game (cleanup_when_user_leaves in LJNUTIL.C, cmd_quit in
LJNCMDB.C, both with NULL), by remove_from_gang() for the gang the player
is leaving, and by join_gang() once the player has joined a gang.

The work is done in two passes.  The first takes matching invitations off
the front of the list, moving the list head along.  The second walks the
rest of the list, unlinking matching nodes from behind their predecessor.
At the end the last node visited becomes the remembered tail.

The first pass stops at the first node that belongs to another player
or another gang; matching nodes further down are left to the second pass.
Quirk of the original: if the second walk is cut short by the MAXINVWALK
cap, the remembered tail is not the real end of the list, and the next
call of invite_to_gang() would link its node in there, cutting off the
nodes after it (they would then never be freed).
*/
void EXPORT
clear_gang_invitations(            /* drop a player's pending invitations  */
int unum,                          /*   channel of the player              */
char *gangname)                    /*   only this gang, or NULL for all    */
{
     struct ganginv *cur,*prev;
     int cnt;

     /* pass 1: remove matching invitations from the head of the list */
     cnt=0;                           /* nodes looked at so far (cap)      */
     while (ganginvs != NULL && cnt < MAXINVWALK && ganginvs->unum == unum) {
          cnt++;
          if (gangname != NULL && !sameas(gangname,ganginvs->gang)) {
               break;               /* this player's, but for another gang */
          }
          cur=ganginvs->next;
          galfree(ganginvs);
          ganginvs=cur;
     }

     /*
     pass 2: prev trails one node behind cur through the rest of the list,
     starting at the second node (the head, if any is left, was kept).
     */
     if (ganginvs != NULL) {
          cur=ganginvs->next;
     }
     else {
          cur=NULL;
     }
     prev=ganginvs;                   /* NULL when the list is now empty   */
     cnt=0;
     while (cur != NULL && cnt < MAXINVWALK) {
          cnt++;
          if (cur->unum == unum
           && (gangname == NULL || sameas(gangname,cur->gang))) {
               /* unlink cur from behind prev and free it */
               prev->next=cur->next;
               galfree(cur);
               cur=prev->next;
          }
          else {
               /* keep this one and move both pointers along */
               prev=cur;
               cur=cur->next;
          }
     }

     /* the last node kept is the new tail (NULL when the list is empty) */
     lastganginv=prev;
}

/*
Takes on-line player unum out of the gang gangname.  Called for LEAVE
GANG (cmd_leave) and for UNINVITE MEMBER of a player who is on line
(cmd_uninvite, both in LJNCMDA.C), when a character is killed off for good
(check_kill_user in LJNUTIL.C), when a character commits suicide
(commit_suicide in LJNMISC5.C), and from ljngame_sttrou in LJNGAME.C,
where a leader confirms with Y that the gang is to be disbanded (it has
just shown "The gang %s has now been disbanded." and "The name may not be
used again until all members have entered the game!", and has told every
member with tell_gang()).

The player's pending invitations to that gang are dropped in any case.
If the player really is a member, the gang name is cleared, any
lieutenant rank is taken away and the gang's member count goes down.  If
the player was the gang's leader, the gang is marked disbanded and every
other member who is on line at the moment is taken out of it too (the
member count goes down for each of them as well).  The leader can reach
this point only by disbanding, by being killed off for good or by suicide:
LEAVE GANG and UNINVITE MEMBER both refuse to work on the leader.

Members who are off line keep the gang name in their record for now.  The
disbanded flag is what cleans them up (CONFIRMED, load_player in LJNUTIL,
2:0CF7-0DC8): when such a member next enters the game, load_player() sees
the flag, takes away the lieutenant rank, lowers the member count, tells
the player "Your gang, %s, has been disbanded!" and clears the gang name.
(If the gang record is already gone, load_player() tells the member "You
are no longer in the gang %s." and clears the name in the same way.)  A
gang with no members left is deleted by the cleanup walk of the gang file
(3:A1B6-A1FF).  Until then the name stays taken, because cmd_create
refuses a name that still has a gang record.

The player record is changed only in memory; the callers save it where it
matters (cmd_leave calls save_player() afterwards; commit_suicide goes on
to delete the character, so it needs no save).  The record of a player
removed by UNINVITE is not saved here either; it is written out in the
normal way (inferred: when that player leaves the game).
Returns TRUE when the player was a member and has been removed, FALSE
when the player, the membership or the gang could not be found.
*/
char EXPORT                        /*   returns TRUE if player removed     */
remove_from_gang(                  /* remove an on-line player from a gang */
int unum,                          /*   channel of the player              */
char *gangname)                    /*   gang the player is leaving         */
{
     struct gang *gng;
     struct player *plr;
     int i;
#ifndef GCWINNT

#endif
     /* the player's in-memory character record */
     plr=get_player(unum);
#ifdef GCWINNT
     if (plr == NULL) {
          return(FALSE);
     }
     /* outstanding invitations to this gang no longer make sense */
     clear_gang_invitations(unum,gangname);
     /* the player must belong to the gang named, and it must exist */
     if (sameas(plr->gang,gangname)) {
          gng=get_gang_data(plr->gang);
          if (gng != NULL) {
               /* out: no gang, no lieutenant rank, one member less */
               plr->gang[0]='\0';
               plr->flags&=~PF_LIEUTENANT;
               gng->members--;
               gng->modified=1;  /* gang cache slot must be saved     */
               /* the leader leaving breaks up the whole gang */
               if (sameas(plr->firstname,gng->leader)) {
                    gng->flags|=GF_DISBANDED;
                    /*
                    Remove every other member who is in the game now
                    (i is a channel number; plr is reused for each
                    channel).  The leader was cleared above, so the
                    leader is skipped by the gang name test.
                    */
                    for (i=0 ; i < nterms ; i++) {
                         if (user_is_in_game(i)) {
                              plr=get_player(i);
                              if (plr != NULL && plr->gang[0] != '\0'
                               && sameas(plr->gang,gng->name)) {
                                   /* same three steps as above */
                                   gng->members--;
                                   plr->gang[0]='\0';
                                   plr->flags&=~PF_LIEUTENANT;
#else
     if (plr != NULL) {
          /* outstanding invitations to this gang no longer make sense */
          clear_gang_invitations(unum,gangname);

          /* the player must belong to the gang named, and it must exist */
          if (sameas(plr->gang,gangname)) {
               gng=get_gang_data(plr->gang);
               if (gng != NULL) {
                    /* out: no gang, no lieutenant rank, one member less */
                    plr->gang[0]='\0';
                    plr->flags&=~PF_LIEUTENANT;
                    gng->members--;
                    gng->modified=1;  /* gang cache slot must be saved     */

                    /* the leader leaving breaks up the whole gang */
                    if (sameas(plr->firstname,gng->leader)) {
                         gng->flags|=GF_DISBANDED;

                         /*
                         Remove every other member who is in the game now
                         (i is a channel number; plr is reused for each
                         channel).  The leader was cleared above, so the
                         leader is skipped by the gang name test.
                         */
                         for (i=0 ; i < nterms ; i++) {
                              if (user_is_in_game(i)) {
                                   plr=get_player(i);
                                   if (plr != NULL && plr->gang[0] != '\0'
                                    && sameas(plr->gang,gng->name)) {
                                        /* same three steps as above */
                                        gng->members--;
                                        plr->gang[0]='\0';
                                        plr->flags&=~PF_LIEUTENANT;
                                   }
#endif
                              }
                         }
                    }
#ifndef GCWINNT
                    return(TRUE);
#endif
               }
#ifdef GCWINNT
               return(TRUE);
#endif
          }
#ifdef GCWINNT
          /* no such player, not a member, or no such gang */
          return(FALSE);
#endif
     }
#ifdef GCWINNT
     else {
          return(FALSE);
     }
#else
     /* no such player, not a member, or no such gang */
     return(FALSE);
#endif
}

/*
Takes a player who is not in the game out of the gang gangname, working
directly on the player's record in the WCCUSERS file.  Called by
UNINVITE MEMBER {user name} (cmd_uninvite in LJNCMDA.C) when the name
typed matches no player in the game (or matches a monster's name); name is
the name typed, gangname the gang of the leader or lieutenant giving the
command.  cmd_uninvite shows "You removed %s from your gang." when this
returns TRUE and "You don't see %s here!" when it returns FALSE.

The record is looked up by first name (key 1 of WCCUSERS) into the
shared record buffer recbuf.  If the name as typed is not found exactly,
it is rewritten the way names are stored (first letter upper case, the
rest lower case) and looked up again, first with "greater or equal" and
then with "less or equal", accepting a record only if its first name
matches (sameas ignores case).  Note that name is changed in place by
this, even when the first lookup succeeds (its first letter is made
upper case).

If the record is found and belongs to a member of the gang, the gang
name and lieutenant rank are cleared in the record, the gang loses a
member, and the record is written back to WCCUSERS.  Removing a
leader this way does not disband the gang (remove_from_gang() does).
Returns TRUE when the player was removed, FALSE otherwise.
*/
char EXPORT                        /*   returns TRUE if player removed     */
remove_offline_user_from_gang(     /* remove an off-line player from gang  */
char *name,                        /*   first name of the player           */
char *gangname)                    /*   gang to remove the player from     */
{
     struct gang *gng;
     struct player *plr;
     int rc;
     char *cp;
#ifndef GCWINNT

#endif
     /* the record is read into the shared Btrieve record buffer (recbuf) */
     plr=(struct player *)recbuf;
#ifdef GCWINNT
     if (plr == NULL || name == NULL || gangname == NULL) {
          return(FALSE);
     }
     /* find the player's record by first name (key 1) in WCCUSERS */
     dfaSetBlk(userbb);
     *name=toupper(*name);
     rc=dfaAcqEQ(plr,name,1);      /* exact match; rc 0 = not found     */
     if (rc == 0) {
          /* not found as typed: retry as "Name" (stored form) */
          for (cp=name ; *cp != '\0' ; cp++) {
               *cp=tolower(*cp);
          }
#else
     if (plr != NULL && name != NULL && gangname != NULL) {
          /* find the player's record by first name (key 1) in WCCUSERS */
          setbtv(userbb);
#endif
          *name=toupper(*name);
#ifdef GCWINNT
          rc=dfaAcqGE(plr,name,1);     /* first name >= the typed one   */
          if (rc != 0) {
               /* something at or above: is it the name? if not,
                  try the next one down */
               if (!sameas(plr->firstname,name)) {
                    rc=dfaAcqLE(plr,name,1); /* first name <= the typed */
                    if (rc != 0 && !sameas(plr->firstname,name)) {
                         rc=0;     /* neither neighbour matches       */
                    }
#else
          rc=acqbtv(plr,name,1);      /* exact match; rc 0 = not found     */
          if (rc == 0) {
               /* not found as typed: retry as "Name" (stored form) */
               for (cp=name ; *cp != '\0' ; cp++) {
                    *cp=tolower(*cp);
#endif
               }
#ifdef GCWINNT
          }
          else {
               /* nothing at or above the name: try the next down */
               rc=dfaAcqLE(plr,name,1);      /* first name <= the typed */
               if (rc != 0 && !sameas(plr->firstname,name)) {
                    rc=0;
               }
          }
     }
     dfaRstBlk();                   /* give the Btrieve state back       */
     /* found, a member of this gang, and the gang exists? */
     if (rc == 0) {
          return(FALSE);
     }
     if (sameas(plr->gang,gangname)) {
          gng=get_gang_data(plr->gang);
          if (gng != NULL) {
               /* out: no gang, no lieutenant, one member less */
               plr->gang[0]='\0';
               plr->flags&=~PF_LIEUTENANT;
               gng->members--;
               gng->modified=1;   /* gang slot must be saved     */
               /*
               Write the record back.  The user-id (key 0, the
               first field of the record) is looked up again to
               position on the record and update it; if it has
               vanished in the meantime the record is inserted
               instead.  Failures are reported with
               internal_error(), the module's error report;
               its second argument -1 means that no player is
               involved, so nothing is shown to a player
               (CONFIRMED, internal_error at 3:A65D-A670).
               */
               dfaSetBlk(userbb);
               if (dfaQueryEQ(plr,0)) {
                    /* re-read it so that it is the current
                       record: an update must follow a get, a
                       query is not enough (Developer's Guide,
                       dfaUpdateDup and dfaAbsRec); the copy read goes
                       to the file's own buffer, not to plr */
                    dfaAbsRec(NULL,0);
                    if (!dfaUpdateDup(plr)) {
                         internal_error(
                            "Failed (offgang) save player",-1);
#else
               *name=toupper(*name);
               rc=agebtv(plr,name,1);     /* first name >= the typed one   */
               if (rc != 0) {
                    /* something at or above: is it the name? if not,
                       try the next one down */
                    if (!sameas(plr->firstname,name)) {
                         rc=alebtv(plr,name,1); /* first name <= the typed */
                         if (rc != 0 && !sameas(plr->firstname,name)) {
                              rc=0;     /* neither neighbour matches       */
                         }
#endif
                    }
               }
               else {
#ifdef GCWINNT
                    if (!dfaInsertDup(plr)) {
                         internal_error(
                            "Duplicate user (offgang)?",-1);
#else
                    /* nothing at or above the name: try the next down */
                    rc=alebtv(plr,name,1);      /* first name <= the typed */
                    if (rc != 0 && !sameas(plr->firstname,name)) {
                         rc=0;
#endif
                    }
               }
#ifdef GCWINNT
               dfaRstBlk();
               return(TRUE);  /* removed and saved               */
#endif
          }
#ifdef GCWINNT
          /* bad arguments, no such player, not a member, or no such gang */
          return(FALSE);
#else
          rstbtv();                   /* give the Btrieve state back       */

          /* found, a member of this gang, and the gang exists? */
          if (rc != 0) {
               if (sameas(plr->gang,gangname)) {
                    gng=get_gang_data(plr->gang);
                    if (gng != NULL) {
                         /* out: no gang, no lieutenant, one member less */
                         plr->gang[0]='\0';
                         plr->flags&=~PF_LIEUTENANT;
                         gng->members--;
                         gng->modified=1;   /* gang slot must be saved     */

                         /*
                         Write the record back.  The user-id (key 0, the
                         first field of the record) is looked up again to
                         position on the record and update it; if it has
                         vanished in the meantime the record is inserted
                         instead.  Failures are reported with
                         internal_error(), the module's error report;
                         its second argument -1 means that no player is
                         involved, so nothing is shown to a player
                         (CONFIRMED, internal_error at 3:A65D-A670).
                         */
                         setbtv(userbb);
                         if (qeqbtv(plr,0)) {
                              /* re-read it so that it is the current
                                 record: an update must follow a get, a
                                 query is not enough (Developer's Guide,
                                 dupdbtv and gcrbtv); the copy read goes
                                 to the file's own buffer, not to plr */
                              gcrbtv(NULL,0);
                              if (!dupdbtv(plr)) {
                                   internal_error(
                                      "Failed (offgang) save player",-1);
                              }
                         }
                         else {
                              if (!dinsbtv(plr)) {
                                   internal_error(
                                      "Duplicate user (offgang)?",-1);
                              }
                         }
                         rstbtv();
                         return(TRUE);  /* removed and saved               */
                    }
               }
          }
#endif
     }
#ifdef GCWINNT
     else {
          return(FALSE);
     }
#else
     /* bad arguments, no such player, not a member, or no such gang */
     return(FALSE);
#endif
}

/*
Makes player unum a member of the gang gangname, if the player holds an
invitation to it.  Called by the JOIN command (cmd_join in LJNCMDA.C).

Looks through the pending invitations for one for this player and gang.
When found, the gang gains a member, the gang's name (as the gang writes
it) is copied into the player's record, and the player and the gang's
members on line are told.  The new member is already in the gang by then,
and tell_gang() reaches every on-line member including the speaker, so
the player sees "You have joined the gang" and then also "<name> just
joined your gang".  If there is no such invitation the player is told so.
Whether or not an invitation was found, the player record is saved and
all of the player's remaining invitations are withdrawn, so a JOIN for
the wrong gang also throws away invitations to other gangs.  (The one
exception is a gang or player record that cannot be found: that case
shows the "doesn't exist" message and returns at once, without saving.)

This function does not check whether the player is already in a gang:
cmd_join (JOIN GANG {gangname}) refuses such players before calling it.
cmd_join then calls save_player() once more itself, so the record is
written twice (harmless).
The "doesn't exist" message is also what a player without a loaded
record would see.
*/
void EXPORT
join_gang(                         /* join a gang after an invitation      */
int unum,                          /*   channel of the player joining      */
char *gangname)                    /*   gang to join                       */
{
     struct gang *gng;
     struct ganginv *inv;
#ifdef GCWINNT
     int cnt;
#endif
     struct player *plr;
     char found;
#ifdef GCWINNT
     cnt=0;
     cnt=0;
     cnt=0;
     found=0;
     found=0;
     found=0;
     plr=NULL;
     plr=NULL;
     plr=NULL;
#else
     int cnt;

#endif
     /* the gang's record and the joining player's record */
     gng=get_gang_data(gangname);
     plr=get_player(unum);
     found=FALSE;
     cnt=0;                           /* nodes looked at so far (cap)      */
     if (gng == NULL || plr == NULL) {
          /* no such gang (or no player record): nothing is changed */
          prf("That gang doesn't exist!\r");
          tell_user(unum);
          return;
     }
#ifndef GCWINNT

#endif
     /* look for this player's invitation to this gang */
     for (inv=ganginvs ; inv != NULL && !found && cnt < MAXINVWALK
          ; inv=inv->next) {
          cnt++;
          if (inv->unum == unum && sameas(gangname,inv->gang)) {
               /* invited: become a member */
               gng->members++;
               gng->modified=1;       /* gang cache slot must be saved     */
               found=TRUE;            /* also ends the search loop         */
               /* membership is just the gang name in the character */
               strcpy(plr->gang,gng->name);
#ifndef GCWINNT

#endif
               /*
               Tell the new member, then the gang (in bright blue; the
               colour string clears the line first).  The second message
               is sent by tell_gang() to everyone in the gang, which now
               includes the new member (its second argument is unused).
               */
               prf(ANSI_CLRLINE ANSI_LTBLUE);
               prf("You have joined the gang %s.\r",gng->name);
               tell_user(unum);
               prf(ANSI_CLRLINE ANSI_LTBLUE);
               prf("%s just joined your gang.\r",plr->firstname);
               tell_gang(plr->gang,unum);
          }
     }
     if (!found) {
          /* no invitation for this player and gang */
          prf("You have not been invited to join that gang!\r");
          tell_user(unum);
     }
#ifndef GCWINNT

#endif
     /* save the record and drop every invitation this player still has */
     save_player(unum);
     clear_gang_invitations(unum,NULL);
}
