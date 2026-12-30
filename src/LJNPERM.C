/***************************************************************************
 *                                                                         *
 *   LJNPERM.C                                                             *
 *                                                                         *
 *   Permanent character info (the player's "saved profile").  When a      *
 *   character dies its last life or is ended with the SUICIDE command (a  *
 *   reroll), the game keeps the player's profile settings, names, custom  *
 *   stat line and, if the player and the KEEPEXP option allow it, part of *
 *   the experience in a "WCC PERMANENT USER" record of the BBS's generic  *
 *   user database (genbb, BBSGEN.DAT).  The next character the same user  *
 *   creates gets them back.  The record is also rewritten while the       *
 *   character lives, whenever the player sets a custom stat line, which   *
 *   is kept only there.  This file saves, restores and deletes that       *
 *   record, and runs the sysop menu's CP command ("Clear all saved        *
 *   profiles"), which deletes every such record, one per polling cycle.   *
 *   Its callers are the character code in LJNUTIL (create, load, death),  *
 *   SET STATLINE CUSTOM (LJNCMDA), SUICIDE (LJNMISC5) and the sysop menu  *
 *   (LJNGAME).                                                            *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

#define PERMKEY "WCC PERMANENT USER" /* genbb module name of our records   */

#ifdef GCWINNT
static long clrpos=0;              /* CP walk: position of the next record */
static long prvpos=0;              /* CP walk: last record kept, 0 = none  */
#else
static long clrpos;                /* CP walk: position of the next record */
static long prvpos;                /* CP walk: last record kept, 0 = none  */
#endif

/*
Saves the permanent info of the character on channel unum in genbb.
Called just before a character is deleted, when it dies its last life
(check_kill_user, 2:6D3B) or ends itself with SUICIDE (commit_suicide,
30:0AB1; that caller sets plr->deathdate to today() first), and also
while it lives, after SET STATLINE CUSTOM has stored a new custom stat
line (cmd_set, 19:981E), because the custom stat line is kept only in
this record.

The record keeps the player's profile settings (palette, message level,
option flags, flood limits, talk and display modes), looks, first and last
name, custom stat line and the date of death.  When keepsome is set and
the character is above level 1, it also keeps part of the experience: the
larger of "just past the experience needed for half the level" and "a
tenth of the experience".  Otherwise the next character starts at 0.  All
three callers pass keepsome as the player's "Keep Some Experience" setting
(PS_KEEPEXP) and-ed with the sysop's KEEPEXP option (keepexp), so the
setting at the moment of death is the one that counts, as WCCMMUD.RLN
says.

Any older record of the same user is replaced.  Nothing is returned, and
nothing is saved when the character, its class or race record, or memory
for the record buffers cannot be had.
*/
void EXPORT
save_permanent_info(               /* save a character's permanent info    */
int unum,                          /*   channel of the character           */
char keepsome)                     /*   keep part of the experience?       */
{
     struct player *plr;
     struct class *cls;
     struct race *rac;
     struct permrec *perm;
     struct permrec *oldrec;
     struct bigexp *needed;
     struct bigexp *tenth;
#ifndef GCWINNT

#endif
     /* the character, and a work buffer for a tenth of its experience     */
     plr=get_player(unum);
     tenth=(struct bigexp *)alczer(sizeof(struct bigexp));
     if (plr == NULL) {
          return;                  /* (sic) early returns leak tenth       */
     }
     /* class and race add up to the character's experience percentage     */
     cls=get_class_data(plr->class);
     if (cls == NULL) {
          return;
     }
     rac=get_race_data(plr->race);
     if (rac == NULL) {
          return;
     }
     /* the new record, and a buffer for reading an older one              */
     perm=(struct permrec *)alczer(sizeof(struct permrec));
     if (perm == NULL) {
          return;
     }
     oldrec=(struct permrec *)alczer(sizeof(struct permrec));
     if (oldrec == NULL) {
          galfree(perm);
          return;
     }
     /* key: the BBS user-id plus our module name, as genbb requires       */
     setmem(perm,sizeof(struct permrec),0);
     strcpy(perm->userid,plr->userid);
     strcpy(perm->modnam,PERMKEY);
     /* the profile settings and looks the player chose                    */
     perm->deathdate=plr->deathdate;
     perm->palette=plr->palette;
     perm->msglevel=plr->msglevel;
     perm->settings=plr->settings;
     perm->flags=plr->flags;
     perm->pagemax=plr->pagemax;
     perm->gossmax=plr->gossmax;
     perm->auctmax=plr->auctmax;
     perm->hairlen=plr->hairlen;
     perm->haircol=plr->haircol;
#ifdef GCWINNT
     perm->sparelook1=plr->sparelook1; /* appearance byte, meaning unknown    */
#else
     perm->unk_0x40=plr->unk_0x6cf; /* appearance byte, meaning unknown    */
#endif
     perm->eyecol=plr->eyecol;
#ifdef GCWINNT
     perm->sparelook2=plr->sparelook2; /* appearance byte, meaning unknown    */
#else
     perm->unk_0x42=plr->unk_0x6d1; /* appearance byte, meaning unknown    */
#endif
     perm->statline=plr->statline;
     perm->fasttalk=plr->fasttalk;
     perm->verbose=plr->verbose;
#ifdef GCWINNT
     perm->spareflag=plr->spareflag; /* 0/1 toggle, meaning unknown         */
#else
     perm->unk_0x46=plr->unk_0x0d4; /* 0/1 toggle, meaning unknown         */
#endif
     /* experience: kept only when allowed and above level 1               */
     if (keepsome && plr->level > 1) {
          /*
          (sic) The test was meant as !(plr->flags&PF_NEWEXP): "the
          character is still on the old 32-bit experience chart".  As
          written, !plr->flags is 0 or 1, so the & is always 0 and this
          old-chart branch never runs (28:0204-0213; Ghidra drops it as
          unreachable).  Every character takes the 1.11 branch below.
          */
          if (!plr->flags&PF_NEWEXP) {
               /* old chart: just past the exp needed for half the level   */
               perm->exp=calc_exp_needed((int)(plr->level/2L),
                                         cls->exp+rac->exp)+1;
               /* or a tenth of the old experience, if that is more        */
               if (plr->exp/10 > perm->exp) {
                    perm->exp=plr->exp/10;
               }
          }
          else {
               /*
               1.11 chart: experience is a pair of numbers, the count of
               billions and the remainder below a billion (struct bigexp).
               First the experience needed for half the level, plus 1.
               */
               needed=new_calc_exp_needed(plr->level/2,cls->exp+rac->exp);
               needed->exprem+=1;
               /*
               Then a tenth of the old experience.  Dividing the pair by
               10: the last digit of the billions moves into the top of
               the remainder (worth 100,000,000 there).
               */
               tenth->exprem=plr->exprem;
#ifdef GCWINNT
               tenth->exprem=tenth->exprem/10;
#else
               tenth->exprem/=10;
#endif
               tenth->exprem+=(plr->expbil%10)*100000000L;
               tenth->expbil=plr->expbil/10;
               /* keep the larger of the two                               */
               if (needed->expbil == tenth->expbil) {
                    if (needed->exprem < tenth->exprem) {
                         perm->expbil=tenth->expbil;
                         perm->exprem=tenth->exprem;
                         galfree(needed);
                    }
                    else {
                         perm->expbil=needed->expbil;
                         perm->exprem=needed->exprem;
                    }              /* (sic) needed is not freed here       */
               }
               else if (needed->expbil < tenth->expbil) {
                    perm->expbil=tenth->expbil;
                    perm->exprem=tenth->exprem;
                    galfree(needed);
               }
               else {
                    perm->expbil=needed->expbil;
                    perm->exprem=needed->exprem;
                    galfree(needed);
               }
          }
     }
     else {
          /* no experience kept: the next character starts from scratch    */
          perm->exp=0L;
          perm->exprem=0L;
          perm->expbil=0L;
     }
     /* names, the custom stat line and the per-channel day byte           */
     strcpy(perm->firstname,plr->firstname);
     strcpy(perm->lastname,plr->lastname);
     strcpy(perm->statfmt,ustate[unum].statline);
     perm->daybyte=ustate[unum].daybyte;
#ifdef GCWINNT
     perm->sparestat1=plr->sparestat1; /* word of unknown meaning             */
     perm->sparestat2=plr->sparestat2; /* word of unknown meaning             */
#else
     perm->unk_0xab=plr->unk_0x7c2; /* word of unknown meaning             */
     perm->unk_0xad=plr->unk_0x7c4; /* word of unknown meaning             */
#endif
     /* replace the user's older record (key 0 = user-id + module name)    */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(oldrec,perm,0)) {
          dfaDelete();
#else
     setbtv(genbb);
     if (acqbtv(oldrec,perm,0)) {
          delbtv();
#endif
     }
#ifdef GCWINNT
     dfaInsertV(perm,sizeof(struct permrec));
     dfaRstBlk();
#else
     invbtv(perm,sizeof(struct permrec));
     rstbtv();
#endif
     /* release the work buffers                                           */
     galfree(perm);
     galfree(oldrec);
     galfree(tenth);
}

/*
Deletes the permanent info record of a character's user, if there is one.
The record is found by the user-id alone, so plr only has to supply
plr->userid.  Nothing in MajorMUD 1.11p calls this function; it is
exported, so an add-on or a later version may.
*/
void EXPORT
delete_permanent_info(             /* delete a character's permanent info  */
struct player *plr)                /*   the character (only userid used)   */
{
     struct permrec *key;
     struct permrec *rec;

     if (plr == NULL) {
          return;
     }
     /* a key buffer and a buffer for the record that is found             */
     key=(struct permrec *)alczer(sizeof(struct permrec));
     if (key == NULL) {
          return;
     }
     rec=(struct permrec *)alczer(sizeof(struct permrec));
     if (rec == NULL) {
          galfree(key);
          return;
     }
     /* key 0 of genbb: the user-id followed by our module name            */
     setmem(key,sizeof(struct permrec),0);
     strcpy(key->userid,plr->userid);
     strcpy(key->modnam,PERMKEY);
     /* find the record and delete it                                      */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(rec,key,0)) {
          dfaDelete();
#else
     setbtv(genbb);
     if (acqbtv(rec,key,0)) {
          delbtv();
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     galfree(key);
     galfree(rec);
}

/*
Gives a newly created character the permanent info its user saved with an
earlier character (create_player, 2:2477).  The profile settings, looks,
names, stat line and the kept experience are copied into plr, and the
custom stat line into the current channel's ustate[usrnum] (the kernel's
usrnum, so plr must be the character of the user being served).  The new
character also gets the old first and last name.  Two settings are not
carried over: PS_VALIDATED ("name checked; record may be saved"), so the
name is checked again for the new character, and PS_NOTOPTEN, the sysop's
"leave out of TOPTEN" (both reasons inferred from the constants' meaning).
The day byte is restored only when the new character is made on the day
the old one died.

Returns 1 when a record was found and applied, 0 when there was none (or
no memory).  The record itself stays in genbb.
*/
char EXPORT
update_user_with_permanent_info(   /* restore permanent info into new char */
struct player *plr)                /*   the new character                  */
{
     struct permrec *key;
     struct permrec *rec;

     if (plr == NULL) {
          return(0);
     }
     /* a key buffer and a buffer for the record that is found             */
     key=(struct permrec *)alczer(sizeof(struct permrec));
     if (key == NULL) {
          return(0);
     }
     rec=(struct permrec *)alczer(sizeof(struct permrec));
     if (rec == NULL) {
          galfree(key);
          return(0);
     }
     /* key 0 of genbb: the user-id followed by our module name            */
     setmem(key,sizeof(struct permrec),0);
     strcpy(key->userid,plr->userid);
     strcpy(key->modnam,PERMKEY);
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(rec,key,0)) {
          dfaRstBlk();
#else
     setbtv(genbb);
     if (acqbtv(rec,key,0)) {
          rstbtv();
#endif
          /* the profile settings, without the two per-character bits      */
          plr->deathdate=rec->deathdate;
          plr->palette=rec->palette;
          plr->msglevel=rec->msglevel;
          plr->settings=rec->settings;
          plr->settings&=~(PS_VALIDATED|PS_NOTOPTEN); /* &=0x9FFF          */
          plr->flags=rec->flags;
          plr->pagemax=rec->pagemax;
          plr->gossmax=rec->gossmax;
          plr->auctmax=rec->auctmax;
          /* looks and talk and display modes                              */
          plr->hairlen=rec->hairlen;
          plr->haircol=rec->haircol;
#ifdef GCWINNT
          plr->sparelook1=rec->sparelook1;
#else
          plr->unk_0x6cf=rec->unk_0x40;
#endif
          plr->eyecol=rec->eyecol;
#ifdef GCWINNT
          plr->sparelook2=rec->sparelook2;
#else
          plr->unk_0x6d1=rec->unk_0x42;
#endif
          plr->statline=rec->statline;
          plr->fasttalk=rec->fasttalk;
          plr->verbose=rec->verbose;
#ifdef GCWINNT
          plr->spareflag=rec->spareflag;
#else
          plr->unk_0x0d4=rec->unk_0x46;
#endif
          /* the kept experience (all 0 when none was kept)                */
          plr->expbil=rec->expbil;
          plr->exprem=rec->exprem;
          plr->exp=rec->exp;
          /* names and the custom stat line                                */
          strcpy(plr->firstname,rec->firstname);
          strcpy(plr->lastname,rec->lastname);
          strcpy(ustate[usrnum].statline,rec->statfmt);
          /* the day byte survives only into a character made the same day */
          if (today() == plr->deathdate) {
               ustate[usrnum].daybyte=rec->daybyte;
          }
          else {
               ustate[usrnum].daybyte=0;
          }
#ifdef GCWINNT
          plr->sparestat1=rec->sparestat1;
          plr->sparestat2=rec->sparestat2;
#else
          plr->unk_0x7c2=rec->unk_0xab;
          plr->unk_0x7c4=rec->unk_0xad;
#endif
          galfree(key);
          galfree(rec);
          return(1);
     }
     /* no saved record for this user                                      */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     galfree(key);
     galfree(rec);
     return(0);
}

/*
Restores only the custom stat line from the permanent info record, into
the current channel's ustate[usrnum] (the kernel's usrnum).  Called when
an existing character is loaded (load_player, 2:1CC7).  The text of a
custom stat line is not part of the character's WCCUSERS record (that
holds only the statline mode byte); SET STATLINE CUSTOM keeps it in
ustate[] and saves it here through save_permanent_info() (19:981E), so
this is where it comes back from.  Nothing happens when the user has no
record.
*/
void
load_permanent_statline(           /* restore only the custom stat line    */
struct player *plr)                /*   the character (only userid used)   */
{
     struct permrec *key;
     struct permrec *rec;

     if (plr == NULL) {
          return;
     }
     /* a key buffer and a buffer for the record that is found             */
     key=(struct permrec *)alczer(sizeof(struct permrec));
     if (key == NULL) {
          return;
     }
     rec=(struct permrec *)alczer(sizeof(struct permrec));
     if (rec == NULL) {
          galfree(key);
          return;
     }
     /* key 0 of genbb: the user-id followed by our module name            */
     setmem(key,sizeof(struct permrec),0);
     strcpy(key->userid,plr->userid);
     strcpy(key->modnam,PERMKEY);
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(rec,key,0)) {
#else
     setbtv(genbb);
     if (acqbtv(rec,key,0)) {
#endif
          /* found: copy the stat line                                     */
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          strcpy(ustate[usrnum].statline,rec->statfmt);
          galfree(key);
          galfree(rec);
     }
     else {
          /*
          Not found.  This branch's explicit return is needed for the
          original's code layout (28:0B2D-0B32), see src_LJNPERM.md.
          */
#ifdef GCWINNT
          dfaRstBlk();
#else
          rstbtv();
#endif
          galfree(key);
          galfree(rec);
          return;
     }
}

/*
Polling routine of the sysop menu's CP command ("Clear all saved
profiles"), started by begin_clearing_permanent_info().  The kernel calls
it again and again for the sysop's channel while the channel waits in
SUBST_CLEARING.  Each call looks at one record of genbb, walking the file
in physical order:

  - a "WCC PERMANENT USER" record is shown ("Cleared Profile: <user-id>")
    and deleted.  Its position no longer exists, so the walk goes back to
    the last record that was kept (prvpos), or to the first record of the
    file if none was kept yet;
  - any other module's record is kept, remembered in prvpos, and the walk
    steps to the next record.

When there is no record at clrpos, or no next record, the walk is over:
polling stops, "Done" and the sysop menu prompt are shown and the channel
goes back to the sysop menu.  The \b at the start of each message erases
the spinner character that the call to prf_wait_cycle() draws after
"Clearing:  " (one of "\b-", "\b\\", "\b|", "\b/", seg44:0221).
*/
void EXPORT
clear_permanent_routine(void)      /* polling routine: one genbb record    */
{
     struct permrec *rec;
#ifndef GCWINNT

#endif
     /* turn the "working" spinner and send it                             */
     prf_wait_cycle();
     tell_user(usrnum);
     /* read the record at the walk's position (key 1 established)         */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqAbs(NULL,clrpos,1)) {
#else
     setbtv(genbb);
     if (aabbtv(NULL,clrpos,1)) {
#endif
          /* look at it in genbb's data buffer, with the names cut short   */
          rec=(struct permrec *)genbb->data;
          rec->userid[UIDSIZ-1]='\0';
          /*
          (sic) modnam is only MNMSIZ (25) bytes long, so index
          UIDSIZ-1 (29) is 5 places past its last byte: this clears the
          low byte of the record's settings field (+0x3B, 28:0BB0).  The
          original evidently meant modnam[MNMSIZ-1].  Harmless: the
          buffer is never written back to the file.
          */
          rec->modnam[UIDSIZ-1]='\0';
          if (sameas(rec->modnam,PERMKEY)) {
               /* one of ours: tell the sysop and delete it                */
               prf("\bCleared Profile: %s\r",rec->userid);
               prf("Clearing:  ");
               tell_user(usrnum);
#ifdef GCWINNT
               dfaAbsRec(NULL,1);     /* re-read it so dfaDelete() may delete it */
               dfaDelete();
#else
               gcrbtv(NULL,1);     /* re-read it so delbtv() may delete it */
               delbtv();
#endif
               /* resume at the last record kept, or at the file's start   */
               if (prvpos != 0L) {
                    clrpos=prvpos;
               }
#ifdef GCWINNT
               else if (dfaStepLO(NULL)) {
                    clrpos=dfaAbs();
#else
               else if (slobtv(NULL)) {
                    clrpos=absbtv();
#endif
               }
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               return;
          }
          /* another module's record: keep it and step to the next one     */
          prvpos=clrpos;
#ifdef GCWINNT
          if (dfaStepNX(NULL)) {
               clrpos=dfaAbs();
          }
          else {
               /* end of the file: stop and return to the sysop menu                 */
               stop_polling(usrnum);
               prf("\bDone\r");
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
#else
          if (snxbtv(NULL)) {
               clrpos=absbtv();
               rstbtv();
               return;
#endif
          }
     }
#ifdef GCWINNT
     else {
          stop_polling(usrnum);
          prf("\bDone\r");
          prf("\r" PROMPT_SYSOP);
          prf(ANSI_NORMAL);
          tell_user(usrnum);
          usrptr->substt=SUBST_SYSOP_MENU;
     }
     dfaRstBlk();
#else
     /* end of the file: stop and return to the sysop menu                 */
     stop_polling(usrnum);
     prf("\bDone\r");
     prf("\r" PROMPT_SYSOP);
     prf(ANSI_NORMAL);
     tell_user(usrnum);
     usrptr->substt=SUBST_SYSOP_MENU;
     rstbtv();
#endif
}

/*
Starts the sysop menu's CP command ("Clear all saved profiles"; the menu
code in ljngame_sttrou calls it when the sysop types CP, 3:5C9E).  It
finds the first record of genbb, starts the walk there with no record kept
yet, and registers clear_permanent_routine() as the channel's polling
routine.  Returns 1 when the walk has started (the caller then prints
"Clearing:  " and moves the channel to SUBST_CLEARING, 3:5CB6-5CCC) and 0
when genbb is empty (the caller prints "Error - no clearing performed.").
*/
char EXPORT
begin_clearing_permanent_info(void) /* start the CP command                */
{
     /* position on the physically first record of genbb                   */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaStepLO(NULL)) {
#else
     setbtv(genbb);
     if (slobtv(NULL)) {
#endif
          prvpos=0L;
#ifdef GCWINNT
          clrpos=dfaAbs();
          dfaRstBlk();
#else
          clrpos=absbtv();
          rstbtv();
#endif
          /* the kernel now calls the routine for this channel each cycle  */
          begin_polling(usrnum,clear_permanent_routine);
          return(1);
     }
     /* nothing in the file                                                */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(0);
}
