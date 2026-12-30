/***************************************************************************
 *                                                                         *
 *   LJNEVIL.C                                                             *
 *                                                                         *
 *   MajorMUD's evil points and legal standing.  Every attack on another   *
 *   player, every robbery and every harmful spell cast at a player comes  *
 *   through add_evil_points(), which may refuse the act (evil warnings    *
 *   on, too evil already, or a lawful character), charges the evil        *
 *   points and starts an "evil timer" for the pair.  While a timer runs,  *
 *   the victim may strike back without earning points (retaliation) and   *
 *   sees the attacker marked in the room display.  The timers are a list  *
 *   in memory, counted down by the background cycle (LJNBKGND) and        *
 *   cancelled by FORGIVE (LJNCMDA).  get_legal_level() turns a point      *
 *   total into the reputation that LJNDISP, LJNUTIL and others show and   *
 *   test (Saint to FIEND).  When a character dies for good, a share of    *
 *   its points (option EVILKEEP) is kept in the BBS's generic user file   *
 *   for the user's next character, and the sysop menu (LJNGAME) can       *
 *   clear all of those kept records in the background.                    *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Dark grey text (bright black), an if-ANSI string like the ANSI_ strings
of majormud.h.  Only a few objects use it, so it is not in the header.
*/
#define ANSI_DKGRAY "\x1B[[\x1B[1;30m| \b \b \b \b]"

#define EVILMODNAM "WCC MAJOR MUD EVIL" /* evilrec.modnam (key part 2)     */
#define TOURN_ON      2            /* tournament: tournament play is on    */

#define ET_ROBBED     0x0001       /* eviltimer.flags: a robbery, not an   */
                                   /*   attack                             */
#define ET_NOSTAR     0x0002       /*   victim is not shown the evil star  */

#define KIND_ATTACK   0            /* kind argument of add_evil_points()   */
                                   /*   and add_evil_timer(): an attack    */
#define KIND_ROBBERY  1            /*   a robbery the victim noticed (inf) */
#define KIND_NOSTAR   2            /*   a robbery without the evil star    */

#define EV_ATTACK     1            /* already_evil() (0: no timer): attack */
#define EV_ROBBERY    2            /*   robbery                            */
#define EV_ROBNOSTAR  3            /*   robbery without the evil star      */

/*
Legal levels: the return value of get_legal_level(), and the index into
legalnames[] and legalcolors[].  The evil-point ranges are listed above
get_legal_level().
*/
#define LEGAL_NEUTRAL  0           /* -50 to 29 evil points                */
#define LEGAL_SEEDY    1           /* 30 to 39                             */
#define LEGAL_OUTLAW   2           /* 40 to 79: guards attack and jail     */
#define LEGAL_CRIMINAL 3           /* 80 to 119                            */
#define LEGAL_VILLAIN  4           /* 120 to 209                           */
#define LEGAL_FIEND    5           /* 210 and more                         */
#define LEGAL_GOOD     6           /* -200 to -51                          */
#define LEGAL_SAINT    7           /* below -200                           */

#define EVIL_VICTIM_LIMIT 30       /* a victim this evil (Seedy) is free   */
#define EVIL_ATTACKER_MAX 300      /* attacker above this may not act      */
#define EVIL_POINTS_MAX   30000    /* player.evil is not raised past this  */
#define EVIL_MIN_AFTER    10       /* a good character who does evil falls */
                                   /*   to at least this many points       */
#define SCALE_LIMIT       32000    /* overflow guard of the scaled points  */
#define LAWFUL_FORCED     (-10)    /* player.lawful of a lawful character  */
#define LAWFUL_POINTS     10       /* a free act against a lawful victim   */
#define MAX_TIMER_VISITS  1000     /* loop guard for the timer list walks  */

STATIC struct eviltimer *alloc_evil_timer(void);
STATIC void remove_expired_evil_timers(void);

/*
The file's variables, in the order they lie in its data segment (seg52).
eviltimers is initialised (seg52:0000), then come the two tables
(0004, 0024); clearpos and keptpos are uninitialised (0044, 0048); the
string literals start at seg52:004C.
*/
#ifdef GCWINNT
static struct eviltimer *eviltimers=NULL; /* timers, oldest first          */
#else
STATIC struct eviltimer *eviltimers=NULL; /* timers, oldest first          */
#endif

char *legalcolors[8]={             /* colour of each legal level's name    */
     ANSI_FGCYAN,                  /* LEGAL_NEUTRAL: cyan                  */
     ANSI_FGGREY,                  /* LEGAL_SEEDY: grey                    */
     ANSI_FGRED,                   /* LEGAL_OUTLAW: red                    */
     ANSI_FGBROWN,                 /* LEGAL_CRIMINAL: brown                */
     ANSI_YELLOW,                  /* LEGAL_VILLAIN: yellow                */
     ANSI_LTRED,                   /* LEGAL_FIEND: bright red              */
     ANSI_WHITE,                   /* LEGAL_GOOD: bright white             */
     ANSI_WHITE                    /* LEGAL_SAINT: bright white            */
};

char *legalnames[8]={              /* name of each legal level             */
     "Neutral","Seedy","Outlaw","Criminal","Villain","FIEND","Good","Saint"
};

#ifdef GCWINNT
static long clearpos=0;            /* clearing: next genbb record to read  */
static long keptpos=0;             /* clearing: last record kept, or 0L    */
#else
STATIC long clearpos;              /* clearing: next genbb record to read  */
STATIC long keptpos;               /* clearing: last record kept, or 0L    */
#endif

/*
Turns an evil point total (player.evil) into the character's legal
level, the reputation shown in the user lists.  The ranges, from the
lowest total up:

     below -200      Saint      LEGAL_SAINT     (7)
     -200 to -51     Good       LEGAL_GOOD      (6)
     -50 to 29       Neutral    LEGAL_NEUTRAL   (0)
     30 to 39        Seedy      LEGAL_SEEDY     (1)
     40 to 79        Outlaw     LEGAL_OUTLAW    (2)
     80 to 119       Criminal   LEGAL_CRIMINAL  (3)
     120 to 209      Villain    LEGAL_VILLAIN   (4)
     210 and more    FIEND      LEGAL_FIEND     (5)

These are the ranges of section 7.1 of WCCMMUD.RLN.  The value is an
index into legalnames[] and legalcolors[].  Called from many places
(user lists, item and spell restrictions, the background cycle).
*/
char EXPORT                        /*   returns a LEGAL_ value             */
get_legal_level(                   /* legal level for an evil point total  */
int evilpts)                       /*   evil points (player.evil)          */
{
     if (evilpts < -200) {
          return(LEGAL_SAINT);
     }
     else if (evilpts < -50) {
          return(LEGAL_GOOD);
     }
     else if (evilpts < 30) {
          return(LEGAL_NEUTRAL);
     }
     else if (evilpts < 40) {
          return(LEGAL_SEEDY);
     }
     else if (evilpts < 80) {
          return(LEGAL_OUTLAW);
     }
     else if (evilpts < 120) {
          return(LEGAL_CRIMINAL);
     }
     else if (evilpts < 210) {
          return(LEGAL_VILLAIN);
     }
     return(LEGAL_FIEND);
}

/*
Removes the evil timer that the attacker holds on the victim, so that a
new one can replace it (add_evil_points() renews a timer this way).
Every matching timer is unlinked and freed, although add_evil_timer()
never creates two for the same pair.  Nothing happens for an attacker
number out of range or when no timers run.
*/
void EXPORT
remove_single_timer(               /* drop the timer attacker -> victim    */
int attacker,                      /*   usrnum who earned the points       */
int victim)                        /*   usrnum attacked or robbed          */
{
     struct eviltimer *prev,*dead;

     /*
     Ignore impossible channel numbers.  The test lets attacker == nterms
     through, which is harmless: the number is only compared below.
     */
     if (nterms < attacker || attacker < 0 || eviltimers == NULL) {
          return;
     }
     /* the first timer of the list: unlink it by moving the list head */
     prev=eviltimers;
     if (eviltimers->victim == victim && eviltimers->attacker == attacker) {
          eviltimers=eviltimers->next;
          galfree(prev);
          return;
     }
     /* any later timer: unlink it from the timer before it */
     while (prev->next != NULL) {
          if (prev->next->victim == victim
           && prev->next->attacker == attacker) {
               dead=prev->next;
               prev->next=dead->next;
               galfree(dead);
          }
          else {
               prev=prev->next;
          }
     }
}

/*
Decides how an attack by one player on another is charged.  Returns 0
when no evil points are due: either the victim holds a timer on the
attacker (the attacker is striking back) or the attacker already holds
an attack timer on this victim (the fight goes on, already charged).
Returns 1 when the attacker holds a robbery timer on the victim, which
the attack timer replaces ("renew"), and 2 when there is no timer
either way, so a new one is started.  Used by add_evil_points() and,
for offensive spells, by is_valid_target() (LJNSPELL).
*/
char EXPORT                        /*   returns 0 none, 1 renew, 2 new     */
should_give_evil(                  /* is an attack evil, and how?          */
int attacker,                      /*   usrnum about to attack             */
int victim)                        /*   usrnum attacked                    */
{
     char theirs,mine;

     /* the victim attacked or robbed the attacker first: retaliation */
     theirs=already_evil(victim,attacker);
     if (theirs != 0) {
          return(0);
     }
     /* the attacker already holds a timer on this victim */
     mine=already_evil(attacker,victim);
     if (mine != 0) {
          if (mine != EV_ATTACK) { /* a robbery timer: replace it          */
               return(1);
          }
          return(0);               /* an attack timer: already charged     */
     }
     return(2);
}

/*
Charges the evil points for an evil act and starts the evil timer for
it.  Called for player attacks (attack_user_user and
attack_user_monster in LJNCOMBT), robberies (rob_user in LJNUTIL) and
harmful spells (LJNSPELL).  victim is the player hurt, or -1 for an act
without a player victim (no timer then).  points is the base cost (the
callers pass 10 for an attack and 1 for a robbery), ticks the number of
rounds the timer runs (they pass 11), and kind a KIND_ value.  (These
are the arguments at 9:2628, 2:DD99, 2:DE41 and 13:19F8.)

A victim with 30 or more points (Seedy or worse) is fair game: nothing
is checked or charged, but a timer with 0 points is still started.
Against any other victim, and for an act without a victim, the act is
refused, with a message to the attacker, when the attacker has "warn on
evil" set (PS_EVILWARN), already has more than 300 points, or is a
lawful character (lawful == -10, with option ENABLAWF on).  Then 1 is
returned and the caller must not go through with the act.  Otherwise
the attacker sees "A dark cloud passes over you" and the points are
added.  A lawful victim (with ENABLAWF on) costs three times the points
(10 for an act that normally costs nothing), a Saint three times and a
Good character twice (WCCMMUD.RLN gives x2 for Saints; the code says
x3).  When the legal level changes, the attacker's worn items are
checked again, since some items require a legal level.  In tournament
play nothing is checked or charged.  Returns 0 when the act may go
ahead.
*/
char EXPORT                        /*   returns 1 if the act is refused    */
add_evil_points(                   /* charge evil points for an evil act   */
int attacker,                      /*   usrnum doing it                    */
int victim,                        /*   usrnum attacked/robbed, <0 none    */
int points,                        /*   evil points to charge              */
signed char ticks,                 /*   rounds the timer runs              */
char kind)                         /*   a KIND_ value                      */
{
     struct player *tplr,*plr;
     char renew;
     char oldlevel;
     char give;
     int scaled;
#ifndef GCWINNT

#endif
     plr=get_player(attacker);
     renew=0;
     if (plr == NULL) {
          return(0);
     }
     /* no evil points are charged in tournament play */
     if (tournament == TOURN_ON) {
          return(0);
     }
     /* remember the legal level, to see later whether it changed */
     oldlevel=get_legal_level(plr->evil);
     if (victim >= 0) {
          tplr=get_player(victim);
          if (tplr == NULL) {
               return(0);
          }
          if (kind == KIND_ATTACK) {
               /* an attack: retaliation and running fights are free */
               give=should_give_evil(attacker,victim);
               if (give == 0) {
                    return(0);
               }
               else if (give == 1) { /* replaces a robbery timer           */
                    renew=1;
               }
          }
          else {
               /*
               A robbery always replaces the timer on this victim.  When
               the victim already saw the attacker rob them (a robbery
               timer with the star), the new timer keeps the star.
               */
               if (already_evil(attacker,victim) == EV_ROBBERY) {
                    kind=KIND_ROBBERY;
               }
               renew=1;
          }
          /* only a victim who is not evil costs points */
#ifdef GCWINNT
          if ((int)tplr->evil < EVIL_VICTIM_LIMIT) {
#else
          if (tplr->evil < EVIL_VICTIM_LIMIT) {
#endif
               /* refused: the attacker asked to be stopped */
               if (plr->settings&PS_EVILWARN) {
                    prf(ANSI_CLRLINE ANSI_YELLOW);
                    prf("To do this action, you must turn off your evil "
                        "warnings.\r");
                    tell_user(attacker);
                    return(1);
               }
               /* refused: too evil already (over 300 points) */
               if (plr->evil > EVIL_ATTACKER_MAX) {
                    prf(ANSI_CLRLINE ANSI_YELLOW);
                    prf("You have progressed too far to the evil side to "
                        "do this action.\r");
                    tell_user(attacker);
                    return(1);
               }
               /* refused: a lawful character may never do evil */
               if (plr->lawful == LAWFUL_FORCED && enablawf) {
                    prf(ANSI_CLRLINE ANSI_YELLOW);
                    prf("You have chosen a way of life which does not "
                        "allow this action.\r");
                    tell_user(attacker);
                    return(1);
               }
               /* the act goes ahead: tell the attacker it was evil */
               prf(ANSI_DKGRAY);
               prf("A dark cloud passes over you\r");
               tell_user(attacker);
               /*
               Scale the points for a lawful, Saint or Good victim.
               (sic) The overflow guard is meant to cap the product at
               32000, but it multiplies by 32000 instead when the
               product would be too large.
               */
               if (tplr->lawful == LAWFUL_FORCED && enablawf) {
                    if (points == 0) {
                         points=LAWFUL_POINTS;
                    }
                    else {
                         scaled=points*3;
#ifdef GCWINNT
                         if (scaled > SCALE_LIMIT || scaled < -SCALE_LIMIT) {
                              points*=SCALE_LIMIT;
                         }
                         else {
                              points*=3;
                         }
#else
                         points*=(scaled > SCALE_LIMIT
                                  || scaled < -SCALE_LIMIT) ? SCALE_LIMIT : 3;
#endif
                    }
               }
               else if (tplr->evil < -200) { /* a Saint: three times       */
                    scaled=points*3;
#ifdef GCWINNT
                    if (scaled > SCALE_LIMIT || scaled < -SCALE_LIMIT) {
                         points*=SCALE_LIMIT;
                    }
                    else {
                         points*=3;
                    }
#else
                    points*=(scaled > SCALE_LIMIT
                             || scaled < -SCALE_LIMIT) ? SCALE_LIMIT : 3;
#endif
               }
               else if (tplr->evil < -50) { /* Good: twice the points      */
                    scaled=points*2;
#ifdef GCWINNT
                    if (scaled > SCALE_LIMIT || scaled < -SCALE_LIMIT) {
                         points*=SCALE_LIMIT;
                    }
                    else {
                         points*=2;
                    }
#else
                    points*=(scaled > SCALE_LIMIT
                             || scaled < -SCALE_LIMIT) ? SCALE_LIMIT : 2;
#endif
               }
               /* a good character who does evil falls to neutral at once */
               if (plr->evil < 0 && plr->evil+points < EVIL_MIN_AFTER) {
                    points=EVIL_MIN_AFTER-plr->evil;
               }
               /* add the points: below 30000 only, and never lower them */
               if (plr->evil < EVIL_POINTS_MAX
                && plr->evil+points > plr->evil) {
                    plr->evil+=points;
               }
               plr->settings|=PS_EVILADDED;
          }
          else {
               points=0;           /* an evil victim: free, timer only     */
          }
          /* start the timer for the pair, replacing an older one */
          if (renew) {
               remove_single_timer(attacker,victim);
          }
          add_evil_timer(attacker,victim,ticks,points,kind);
     }
     else {
          /*
          No player victim: the same refusals and the same charge, but
          no scaling and no timer.
          */
          if (plr->settings&PS_EVILWARN) {
               prf(ANSI_CLRLINE ANSI_YELLOW);
               prf("To do this action, you must turn off your evil "
                   "warnings.\r");
               tell_user(attacker);
               return(1);
          }
          if (plr->evil > EVIL_ATTACKER_MAX) {
               prf(ANSI_CLRLINE ANSI_YELLOW);
               prf("You have progressed too far to the evil side to "
                   "do this action.\r");
               tell_user(attacker);
               return(1);
          }
          if (plr->lawful == LAWFUL_FORCED && enablawf) {
               prf(ANSI_CLRLINE ANSI_YELLOW);
               prf("You have chosen a way of life which does not "
                   "allow this action.\r");
               tell_user(attacker);
               return(1);
          }
          prf(ANSI_DKGRAY);
          prf("A dark cloud passes over you\r");
          tell_user(attacker);
          if (plr->evil < 0 && plr->evil+points < EVIL_MIN_AFTER) {
               points=EVIL_MIN_AFTER-plr->evil;
          }
          if (plr->evil < EVIL_POINTS_MAX && plr->evil+points > plr->evil) {
               plr->evil+=points;
          }
          plr->settings|=PS_EVILADDED;
     }
     /* a new legal level may forbid (or allow) some worn items */
     if (get_legal_level(plr->evil) != oldlevel) {
          update_allowed_worn_items(plr,attacker);
     }
     return(0);
}

/*
Tells whether the attacker holds an evil timer on the victim, and of
which kind: 0 no timer, EV_ATTACK, EV_ROBBERY, or EV_ROBNOSTAR (a
robbery the victim is not shown).  Used here, by the room display
(LJNDISP: a player with a timer either way is marked) and by
pvp_level_range_ok (LJNSUPP).
*/
char EXPORT                        /*   returns 0 or an EV_ value          */
already_evil(                      /* which timer attacker -> victim?      */
int attacker,                      /*   usrnum who earned the points       */
int victim)                        /*   usrnum attacked or robbed          */
{
     struct eviltimer *tmr;

     tmr=eviltimers;
     if (tmr == NULL) {
          return(0);
     }
     /* look for the pair's timer and report its kind */
     while (tmr != NULL) {
          if (tmr->victim == victim && tmr->attacker == attacker) {
               if (tmr->flags&ET_ROBBED) {
                    if (tmr->flags&ET_NOSTAR) {
                         return(EV_ROBNOSTAR);
                    }
                    return(EV_ROBBERY);
               }
               return(EV_ATTACK);
          }
          tmr=tmr->next;
     }
     return(0);
}

/*
Tells whether the attacker holds a robbery timer on the victim.  Nothing
in the DLL calls it (no callers were found); it is exported,
so an add-on could.
*/
char EXPORT                        /*   returns 1 if a robbery timer runs  */
evil_for_robbing(                  /* is there a robbery timer?            */
int attacker,                      /*   usrnum who robbed                  */
int victim)                        /*   usrnum robbed                      */
{
     struct eviltimer *tmr;

     tmr=eviltimers;
     if (tmr == NULL) {
          return(0);
     }
     while (tmr != NULL) {
          if (tmr->victim == victim && tmr->attacker == attacker
           && (tmr->flags&ET_ROBBED)) {
               return(1);
          }
          tmr=tmr->next;
     }
     return(0);
}

/*
Tells the room display whether to show the evil star (a "*",
seg44:096E) after the attacker's name to the player looking at the
room.  display_room_desc (LJNDISP) shows it for a player who has a
timer either way with the viewer, or who is an Outlaw or worse, and
asks this function last.  The star is withheld only when the attacker
robbed this viewer with a KIND_NOSTAR robbery, so a thief the victim
did not catch stays unknown (inferred: rob_user passes KIND_ROBBERY on
the path that tells the victim "... tries to rob you!", 2:DD99, and
KIND_NOSTAR on its two other paths).  Returns 1 in every other case,
including when no timers run.
*/
char EXPORT                        /*   returns 1 to show the star         */
display_evil_star(                 /* show the attacker's evil star?       */
int attacker,                      /*   usrnum who earned the points       */
int victim)                        /*   usrnum looking at the room         */
{
     struct eviltimer *tmr;

     tmr=eviltimers;
     if (tmr == NULL) {
          return(1);
     }
     while (tmr != NULL) {
          if (tmr->victim == victim && tmr->attacker == attacker
           && (tmr->flags&ET_NOSTAR)) {
               return(0);
          }
          tmr=tmr->next;
     }
     return(1);
}

/*
Allocates one evil timer, zero-filled.  alczer() never returns NULL (it
stops the BBS with a memory error instead, Developer's Guide p. 52), so
the NULL tests after it, here and in the evilrec functions, never fire.
*/
STATIC struct eviltimer *          /*   returns the new timer              */
alloc_evil_timer(void)             /* allocate a zeroed evil timer         */
{
     struct eviltimer *tmr;

     tmr=(struct eviltimer *)alczer(sizeof(struct eviltimer));
     return(tmr);
}

/*
Starts an evil timer: the attacker has attacked or robbed the victim,
and for ticks rounds the victim may strike back for free.  Nothing
happens when the pair already has a timer (add_evil_points() removes the
old one first when it must be replaced).  A robbery (kind not
KIND_ATTACK) sets ET_ROBBED, and KIND_NOSTAR also ET_NOSTAR.  The new
timer goes at the end of the list, which is therefore oldest first.
*/
void EXPORT
add_evil_timer(                    /* append a timer attacker -> victim    */
int attacker,                      /*   usrnum who earned the points       */
int victim,                        /*   usrnum attacked or robbed          */
signed char ticks,                 /*   rounds the timer runs              */
int points,                        /*   evil points charged for the act    */
char kind)                         /*   a KIND_ value                      */
{
     struct eviltimer *last,*tmr;

     /* one timer per pair at most */
     if (already_evil(attacker,victim)) {
          return;
     }
     tmr=alloc_evil_timer();
     if (tmr == NULL) {
          return;
     }
     /* fill it in */
     tmr->attacker=attacker;
     tmr->victim=victim;
     tmr->rounds=ticks;
     tmr->points=points;
     tmr->flags=0;
     tmr->next=NULL;
     if (kind != KIND_ATTACK) {
          tmr->flags|=ET_ROBBED;
          if (kind == KIND_NOSTAR) {
               tmr->flags|=ET_NOSTAR;
          }
     }
     /* append it: as the list head, or after the last timer */
     last=eviltimers;
     if (last == NULL) {
          eviltimers=tmr;
          return;
     }
     while (last->next != NULL) {
          last=last->next;
     }
     last->next=tmr;
}

/*
Frees the timers whose rounds have run out (rounds 0 or less).  Called
by decrement_evil_timers() after each count-down.

(sic) The first timer of the list is only checked when it is the only
one: the loop looks at prev->next, starting from the head.  An expired
first timer therefore stays until every later timer has gone, and
keeps counting down meanwhile: its signed byte of rounds (dec byte ptr,
17:0831) wraps from -128 to 127, after which the timer runs again.
The original evidently meant to check the head too.
*/
STATIC void
remove_expired_evil_timers(void)   /* free timers whose rounds ran out     */
{
     struct eviltimer *prev,*dead;

     if (eviltimers == NULL) {
          return;
     }
     /* a single timer: free it if it has run out */
     if (eviltimers->next == NULL) {
          if (eviltimers->rounds <= 0) {
               dead=eviltimers;
               eviltimers=NULL;
               galfree(dead);
          }
          return;
     }
     /* several: unlink and free every expired timer after the first */
     prev=eviltimers;
     while (prev->next != NULL) {
          if (prev->next->rounds <= 0) {
               dead=prev->next;
               prev->next=dead->next;
               galfree(dead);
          }
          else {
               prev=prev->next;
          }
     }
}

/*
Counts down by one round every timer the attacker holds, then frees
the timers that have run out.  Called for each player from
slow_update_character (LJNBKGND), so a timer's "rounds" are rounds of
that slower background update.  At most 1000 timers are visited, a
guard against a damaged (looped) list.
*/
void EXPORT
decrement_evil_timers(             /* count down an attacker's timers      */
int attacker)                      /*   usrnum                             */
{
     int count;
     struct eviltimer *tmr;

     count=0;
     if (eviltimers != NULL) {
          for (tmr=eviltimers ; tmr != NULL
           && count < MAX_TIMER_VISITS ; tmr=tmr->next) {
               count++;
               if (tmr->attacker == attacker) {
                    tmr->rounds--;
               }
          }
          remove_expired_evil_timers();
     }
}

/*
Lists the evil timers the attacker holds, one line each:
"<name> attacked <victim> 11 rounds to go."  Called by
display_scan_of_users (LJNDISP, 11:6EC2).

(sic) The loop only moves on to the next timer when the current one
belongs to this attacker.  At another player's timer it spins on the
same node until the 1000-visit guard ends it, so nothing after that
timer is listed.  It also tests tplr != NULL again inside the test for
it, so "Unknown user!" is never printed.  Both are kept as compiled.
*/
void EXPORT
display_evil_timers(               /* list an attacker's evil timers       */
struct player *plr,                /*   attacker's character               */
int attacker)                      /*   attacker's usrnum                  */
{
     struct eviltimer *tmr;
     struct player *tplr;
     int count;

     count=0;
     if (plr == NULL) {
          return;
     }
     tmr=eviltimers;
     while (tmr != NULL && count < MAX_TIMER_VISITS) {
          count++;
          if (tmr->attacker == attacker) {
               tplr=get_player(tmr->victim);
               if (tplr != NULL) {
                    prf("%s %s %s %d rounds to go.\r",plr->firstname,
                        (tmr->flags&ET_ROBBED) ? "robbed" : "attacked",
                        tplr != NULL ? tplr->firstname : "Unknown user!",
                        tmr->rounds);
               }
               tmr=tmr->next;      /* (sic) only on a match                */
          }
     }
}

/*
Keeps a dying character's evil points for the user's next character.
Called by check_kill_user (LJNUTIL) and commit_suicide (LJNMISC5) when a
character is gone for good (commit_suicide: a suicide or the last life)
before it is deleted.  The points are written to the BBS's generic user
file (genbb) as a struct evilrec keyed by the user-id and "WCC MAJOR MUD
EVIL", replacing any record kept before; get_saved_evil_points() reads
it back when the user creates a new character.

How much is kept depends on option EVILKEEP (a percentage, 0-100): with
0 nothing is kept (a record of 0 is still written).  Otherwise
EVILKEEP percent of the points is kept, unless the character's last
death was today (player.deathdate), in which case all of them are; this
presumably stops a player from shedding evil points by rerolling again
and again on one day (inferred).
*/
void EXPORT
save_evil_points(                  /* keep evil points over a death        */
int unum)                          /*   user number of the dying character */
{
     struct player *plr;
     struct evilrec *rec,*old;

     plr=get_player(unum);
     if (plr == NULL) {
          return;
     }
     /* rec: the new record (and the key); old: buffer for the old one */
     rec=(struct evilrec *)alczer(sizeof(struct evilrec));
     if (rec == NULL) {
          return;
     }
     old=(struct evilrec *)alczer(sizeof(struct evilrec));
     if (old == NULL) {
          galfree(rec);
          return;
     }
     /* key: user-id + "WCC MAJOR MUD EVIL" (alczer() already zeroed it) */
     setmem(rec,sizeof(struct evilrec),0);
     strcpy(rec->userid,plr->userid);
     strcpy(rec->modnam,EVILMODNAM);
     /* the points to keep */
     if (evilkeep == 0) {
          rec->evil=0;
     }
     else {
#ifdef GCWINNT
          if (today() != plr->deathdate) {
               rec->evil=(int)((long)plr->evil*evilkeep/100L);
          }
          else {
               rec->evil=plr->evil;
          }
#else
          rec->evil=(today() != plr->deathdate)
                   ? (int)((long)plr->evil*evilkeep/100L) : plr->evil;
#endif
     }
     /* replace the user's old record, if any, with the new one */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(old,rec,0)) {      /* key 0: user-id + module name         */
          dfaDelete();
#else
     setbtv(genbb);
     if (acqbtv(old,rec,0)) {      /* key 0: user-id + module name         */
          delbtv();
#endif
     }
#ifdef GCWINNT
     dfaInsertV(rec,sizeof(struct evilrec)); /* insert the new record          */
     dfaRstBlk();
#else
     invbtv(rec,sizeof(struct evilrec)); /* insert the new record          */
     rstbtv();
#endif
     galfree(rec);
     galfree(old);
}

/*
Deletes the evil points kept for a user-id, if any.  Called by
delete_offline_mmud_user (LJNGAME) when a user's MajorMUD data is
removed.
*/
void EXPORT
delete_evil_points(                /* delete a user's kept evil points     */
char *userid)                      /*   BBS user-id                        */
{
     struct evilrec *rec,*old;

     if (userid == NULL) {
          return;
     }
     /* rec: the key; old: buffer for the record found */
     rec=(struct evilrec *)alczer(sizeof(struct evilrec));
     if (rec == NULL) {
          return;
     }
     old=(struct evilrec *)alczer(sizeof(struct evilrec));
     if (old == NULL) {
          galfree(rec);
          return;
     }
     /* key: user-id + "WCC MAJOR MUD EVIL" */
     setmem(rec,sizeof(struct evilrec),0);
     strcpy(rec->userid,userid);
     strcpy(rec->modnam,EVILMODNAM);
     rec->evil=0;
     /* find the record on key 0 and delete it */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(old,rec,0)) {
          dfaDelete();
#else
     setbtv(genbb);
     if (acqbtv(old,rec,0)) {
          delbtv();
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     galfree(rec);
     galfree(old);
}

/*
Reads the evil points kept for a user-id by save_evil_points().  Called
by create_player (LJNUTIL), which gives them to the new character.  The
record is left in the file.  Returns 0 when nothing was kept (or memory
could not be had).
*/
int EXPORT                         /*   returns the points kept, or 0      */
get_saved_evil_points(             /* evil points kept over a death        */
char *userid)                      /*   BBS user-id                        */
{
     struct evilrec *rec,*old;
     int evil;

     if (userid == NULL) {
          return(0);
     }
     /* rec: the key; old: buffer for the record found */
     rec=(struct evilrec *)alczer(sizeof(struct evilrec));
     if (rec == NULL) {
          return(0);
     }
     old=(struct evilrec *)alczer(sizeof(struct evilrec));
     if (old == NULL) {
          galfree(rec);
          return(0);
     }
     /* key: user-id + "WCC MAJOR MUD EVIL" */
     setmem(rec,sizeof(struct evilrec),0);
     strcpy(rec->userid,userid);
     strcpy(rec->modnam,EVILMODNAM);
     /* look it up on key 0 and return the points found */
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaAcqEQ(old,rec,0)) {
          dfaRstBlk();
#else
     setbtv(genbb);
     if (acqbtv(old,rec,0)) {
          rstbtv();
#endif
          evil=old->evil;
          galfree(rec);
          galfree(old);
          return(evil);
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     galfree(rec);
     galfree(old);
     return(0);
}

#ifdef GCWINNT
/*
One step of "C - Clear all saved evil points" on the MajorMUD sysop
menu.  begin_clearing_evil_points() registers this as the sysop
channel's polling routine, so the kernel calls it over and over while
the BBS keeps running.  Each call looks at one record of the generic
user file (clearpos, in physical order: dfaStepLO()/dfaStepNX() step through
the file) and deletes it when it is a MajorMUD evil record, telling the
sysop "Cleared: <user-id>".  After a deletion the walk goes on from the
last record kept (keptpos), or from the start of the file when none was
kept yet.  When the end of the file is reached, the polling stops and
the sysop is shown "Done" and the sysop menu prompt again.  Each call
also turns the wait cursor one step (prf_wait_cycle).
*/
#else
/*
One step of "C - Clear all saved evil points" on the MajorMUD sysop
menu.  begin_clearing_evil_points() registers this as the sysop
channel's polling routine, so the kernel calls it over and over while
the BBS keeps running.  Each call looks at one record of the generic
user file (clearpos, in physical order: slobtv()/snxbtv() step through
the file) and deletes it when it is a MajorMUD evil record, telling the
sysop "Cleared: <user-id>".  After a deletion the walk goes on from the
last record kept (keptpos), or from the start of the file when none was
kept yet.  When the end of the file is reached, the polling stops and
the sysop is shown "Done" and the sysop menu prompt again.  Each call
also turns the wait cursor one step (prf_wait_cycle).
*/
#endif
void EXPORT
clear_evil_points_routine(void)    /* polling: look at one genbb record    */
{
     struct evilrec *rec;
#ifndef GCWINNT

#endif
     /* turn the wait cursor */
     prf_wait_cycle();
     tell_user(usrnum);
#ifdef GCWINNT
     dfaSetBlk(genbb);
#else
     setbtv(genbb);
#endif
     /* read the record at clearpos into genbb's buffer (on key 1) */
#ifdef GCWINNT
     if (dfaAcqAbs(NULL,clearpos,1)) {
#else
     if (aabbtv(NULL,clearpos,1)) {
#endif
          rec=(struct evilrec *)genbb->data;
          /*
          Make sure both strings end.  (sic) modnam is 25 bytes, not
          UIDSIZ (30), so the second store writes byte 0x3B, past the
          57-byte evilrec.  It lands in genbb's record buffer, which
          holds a whole generic record (up to GENSIZ bytes), so it is
          harmless (inferred: the buffer is the kernel's).
          */
          rec->userid[UIDSIZ-1]='\0';
          rec->modnam[UIDSIZ-1]='\0';
          if (sameas(rec->modnam,EVILMODNAM)) {
               /* an evil record: report it and delete it */
               prf("\bCleared: %s\r",rec->userid);
               prf("Clearing:  ");
               tell_user(usrnum);
#ifdef GCWINNT
               dfaAbsRec(NULL,1);
               dfaDelete();
#else
               gcrbtv(NULL,1);
               delbtv();
#endif
               /* go on from the last record kept, or from the start */
               if (keptpos != 0L) {
                    clearpos=keptpos;
               }
#ifdef GCWINNT
               else if (dfaStepLO(NULL)) {
                    clearpos=dfaAbs();
#else
               else if (slobtv(NULL)) {
                    clearpos=absbtv();
#endif
               }
#ifdef GCWINNT
               dfaRstBlk();
#else
               rstbtv();
#endif
               return;
          }
          /* another module's record: keep it and step to the next */
          keptpos=clearpos;
#ifdef GCWINNT
          if (dfaStepNX(NULL)) {
               clearpos=dfaAbs();
          }
          else {
               /* end of the file: stop and return the sysop to the sysop menu */
               stop_polling(usrnum);
               prf("\bDone\r");
               prf("\r" PROMPT_SYSOP);
               prf(ANSI_NORMAL);
               tell_user(usrnum);
               usrptr->substt=SUBST_SYSOP_MENU;
#else
          if (snxbtv(NULL)) {
               clearpos=absbtv();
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
     /* end of the file: stop and return the sysop to the sysop menu */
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
Starts clearing all saved evil points ("C" on the MajorMUD sysop menu,
handled in ljngame_sttrou, LJNGAME).  Positions on the first record of
the generic user file and registers clear_evil_points_routine() as the
sysop channel's polling routine.  Returns 1 when the clearing started,
0 when the file is empty.
*/
char EXPORT                        /*   returns 1 if the clearing started  */
begin_clearing_evil_points(void)   /* start the clearing in the background */
{
#ifdef GCWINNT
     dfaSetBlk(genbb);
     if (dfaStepLO(NULL)) {
#else
     setbtv(genbb);
     if (slobtv(NULL)) {
#endif
          keptpos=0L;
#ifdef GCWINNT
          clearpos=dfaAbs();
          dfaRstBlk();
#else
          clearpos=absbtv();
          rstbtv();
#endif
          begin_polling(usrnum,clear_evil_points_routine);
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
The FORGIVE command (cmd_forgive in LJNCMDA): the victim forgives the
attacker.  The attacker's timer on the victim is removed and the evil
points it charged are taken off the attacker again (worn items are then
checked again for the new legal level).  The current user (usrnum) is
the victim; with sysop debug on, the search is traced on screen.
Returns 1 when a timer was forgiven, 0 when there was none.

(sic) When the forgiven timer is not the first of the list, the code
unlinks it but then frees the timer before it (prev) instead, which is
still linked into the list.  The forgiven timer leaks, and the list
keeps a pointer to freed memory that every later walk of the list
will follow.  A player can reach this with an
ordinary FORGIVE whenever two or more timers run; the effect is heap
corruption and possibly a crash of the BBS.  The fix would be to free
tmr; it is kept as the original compiled it.
*/
char EXPORT                        /*   returns 1 if a timer was forgiven  */
attempt_to_forgive(                /* FORGIVE: cancel an evil timer        */
int attacker,                      /*   usrnum being forgiven              */
int victim)                        /*   usrnum who forgives                */
{
     struct player *plr;
     struct eviltimer *tmr,*prev;

     plr=get_player(attacker);
     if (plr == NULL) {
          return(0);
     }
     if (eviltimers == NULL) {
          return(0);
     }
     prev=eviltimers;
     tmr=eviltimers->next;
     /* sysop debug mode (any DBG_ level): show who forgives whom */
     if (uflags[usrnum].debug) {
          prf("Forgiving: (%d) %s To Forgive: (%d) %s\r",victim,
              get_user_name(victim),attacker,get_user_name(attacker));
     }
     /* the first timer: give the points back and unlink the head */
     if (prev->victim == victim && prev->attacker == attacker) {
          plr->evil-=prev->points;
          prev->points=0;
          update_allowed_worn_items(plr,attacker);
          eviltimers=eviltimers->next;
          galfree(prev);
          return(1);
     }
     /* the later timers */
     while (tmr != NULL) {
          if (uflags[usrnum].debug) {
               prf("List: Attacker (%d) %s Target (%d) %s\r",tmr->attacker,
                   get_user_name(tmr->attacker),tmr->victim,
                   get_user_name(tmr->victim));
          }
          if (tmr->victim == victim && tmr->attacker == attacker) {
               plr->evil-=tmr->points;
               tmr->points=0;
               update_allowed_worn_items(plr,attacker);
               prev->next=tmr->next;
               galfree(prev);      /* (sic) frees prev, not tmr            */
               return(1);
          }
          prev=tmr;
          tmr=tmr->next;
     }
     return(0);
}

/*
Tells whether the player holds an evil timer that charged points, i.e.
has recently done evil to another player who may still strike back.
Timers on evil victims (0 points) do not count.  Used by
user_allowed_in_room (LJNUTIL) and cmd_sysop (LJNCMDB).
*/
char EXPORT                        /*   returns 1 if such a timer runs     */
is_in_retaliation(                 /* has the player done evil lately?     */
int unum)                          /*   user number of the player          */
{
     struct eviltimer *tmr;

     for (tmr=eviltimers ; tmr != NULL ; tmr=tmr->next) {
          if (tmr->attacker == unum && tmr->points != 0) {
               return(1);
          }
     }
     return(0);
}
