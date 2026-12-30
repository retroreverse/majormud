/***************************************************************************
 *                                                                         *
 *   LJNACMB.C                                                             *
 *                                                                         *
 *   MajorMUD autocombat: the attack or spell that a player keeps          *
 *   repeating, once per combat round, after typing it once.  Each         *
 *   channel has one autocombat entry (its target player or monster,       *
 *   its attack type, and the spell when it is casting), and a ring        *
 *   queue lists the channels that are due to act.  The background         *
 *   energy timer (LJNBKGND) drains the queue once per round, first for    *
 *   backstabs and then for everyone else, and the attack and spell        *
 *   routines (LJNCOMBT, LJNSPELL) put a player back into the queue        *
 *   with engage_autocombat() for the next round.  The file also answers   *
 *   who is fighting whom, breaks combat off when the target leaves or     *
 *   dies, shares the experience of a kill among everyone who fought it,   *
 *   and lets a charmed monster follow its master's target.                *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"

/*
The file's three static variables are declared once here, before
majormud.h, and defined below in their place.  The compiler lays out
uninitialised variables in the order in which it first sees them, and
majormud.h declares inautocmb and autocasting (used by other files) as
extern.  Without these early declarations those two would move in front
of autocmbs, acqhead and acqtail; the original has them after (ds49:000C).
*/
static struct autocmb *autocmbs;
static int acqhead;
static int acqtail;

#include "majormud.h"

/*--- file-local constants -------------------------------------------------*/

#define ACQSIZE      550           /* slots of the autocombat ring queue   */
#define ACQ_EMPTY    (-1)          /* acqueue[]: free (or killed) slot     */
#define ACQ_ROUNDEND (-2)          /* acqueue[]: marks the end of a round  */
#define MAXROUNDRUN  1000L         /* most queue entries run in one pass   */

#define NOUSER       (-1)          /* autocmb.user: no player target       */
#define NOMONSTER    0xFFFF        /* autocmb.monster: no monster target   */

#define CT_NONE      0             /* match_combat_target: no match        */
#define CT_PLAYER    1             /*   the target is a player             */
#define CT_MONSTER   2             /*   the target is a monster            */

#define ATK_BACKSTAB 4             /* autocmb.atktype, atkmove: backstab   */
#define ATK_NORMAL   5             /*   plain attack, no special move      */
                                   /*   (1-3 are special moves that the    */
                                   /*   attack commands set, LJNCMDA;      */
                                   /*   meanings inferred, F_G2 note 6)    */

/*--- file-local functions (code order) ------------------------------------*/

STATIC int dequeue_autocombat_user(void);
STATIC void enqueue_autocombat_user(int unum);
STATIC char do_backstab_for_user(int unum);

/*--- the file's variables, in data-segment order (seg49) ------------------*/

/*
atktype and atkmove are the attack type of the attack being performed
right now.  The attack commands (LJNCMDA, LJNCMDB) set them before they
attack, autocombat copies the entry's type into both before each round,
and the combat code (LJNCOMBT) reads them.  Both start at ATK_NORMAL.
*/
int atktype=ATK_NORMAL;            /* ds49:0000 attack type in progress    */
int atkmove=ATK_NORMAL;            /* ds49:0002 special move in progress   */

/*
The rest is zero until init_autocombat() runs.  inautocmb and
autocasting are read by the attack and spell routines (LJNCOMBT,
LJNSPELL), which can tell from them that the attack or spell is an
automatic repeat and not a command the player just typed (inferred from
where they are read).  The string literals start at ds49:045A, right
after acqueue[].
*/
#ifdef GCWINNT
static struct autocmb *autocmbs=NULL; /* ds49:0004 one entry per channel      */
static int acqhead=0;              /* ds49:0008 ring queue: next to read   */
static int acqtail=0;              /* ds49:000A ring queue: next to write  */
char inautocmb=0;                  /* ds49:000C 1 while an autocombat      */
#else
static struct autocmb *autocmbs;   /* ds49:0004 one entry per channel      */
static int acqhead;                /* ds49:0008 ring queue: next to read   */
static int acqtail;                /* ds49:000A ring queue: next to write  */
char inautocmb;                    /* ds49:000C 1 while an autocombat      */
#endif
                                   /*   round is being performed           */
#ifdef GCWINNT
char autocasting=0;                /* ds49:000D 1 while a repeated command */
#else
char autocasting;                  /* ds49:000D 1 while a repeated command */
#endif
                                   /*   restarts autocombat                */
static int acqueue[ACQSIZE];       /* ds49:000E channels due to act        */

/*
Clears a channel's autocombat targets (both the player and the monster
target become "none").  The attack type, the spell and the queue are
left alone.  Its one caller is one case of the input state machine
ljngame_sttrou() (LJNGAME, 3:4B86), which clears the channel's entry
there; what the player is doing at that point was not traced here.
*/
void EXPORT
clear_autocombat_info(             /* forget a channel's combat targets    */
int unum)                          /*   channel (user number)              */
{
     /* (sic) unum == nterms passes the check and writes one entry past  */
     /* the end of the table; the same off-by-one recurs in this file    */
     if (unum >= 0 && unum <= nterms) {
          /* no player target and no monster target any more */
          autocmbs[unum].user=NOUSER;
          autocmbs[unum].monster=NOMONSTER;
     }
}

/*
Turns a pending backstab back into a plain attack.  The one caller
is move_user() (LJNUTIL, 2:3AEE): moving to another room cancels a
backstab, presumably because it only works as an opening blow from
hiding (inferred).
*/
void EXPORT
clear_backstab_attack_type(        /* a pending backstab becomes normal    */
int unum)                          /*   channel (user number)              */
{
     /* ignore a channel number outside the table */
     if (unum < 0 || unum > nterms) {
          return;
     }
     /* a backstab entry falls back to a plain attack; others stay as is */
     if (autocmbs[unum].atktype == ATK_BACKSTAB) {
          autocmbs[unum].atktype=ATK_NORMAL;
     }
}

/*
Tells a player that autocombat has stopped ("*Combat Off*") and shows
the prompt again.  With toroom set, everyone else in the room is told
that the player "breaks off combat".  The caller stops the autocombat
itself (kill_autocombat()); this only sends the messages.  It also
calls update_top_list() for the player (probably to bring the top-ten
list up to date; inferred from the name only).
It has 31 call sites in 18 routines (CONFIRMED, callers.tsv): the
attack, bash, cast, sneak, lock-picking, open and quit commands, the
command dispatcher handle_commands() (LJNCMDS), wearing and removing
armour, readying a weapon, and the combat and spell routines whenever
a fight has to stop.
*/
void EXPORT
display_autocombat_broken(         /* announce that combat has stopped     */
int unum,                          /*   channel (user number)              */
char toroom)                       /*   1 = tell the rest of the room too  */
{
     if (unum >= 0 && unum <= nterms) {
          /* the player's own notice, on a cleared line, in brown */
          prf(ANSI_CLRLINE ANSI_BROWN);
          update_top_list(unum);
          prf("*Combat Off*\r");
          /* add the player's prompt, then send the whole text to them */
          prf_prompt(unum);
          tell_user(unum);
          if (toroom) {
               /* the same news for the others in the room (everyone */
               /* but the player, blind ones too, with their prompt) */
               prf(ANSI_CLRLINE ANSI_BROWN);
               prf("%s breaks off combat.\r",get_user_name(unum));
               /* arguments 3 and 4 are the players to leave out: unum, */
               /* and -1 for "nobody else"                              */
               tell_room(get_user_map(unum),get_user_room(unum),unum,-1,
                         TRN_ALWAYS,TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
          }
     }
}

/*
Is the channel in autocombat?  A channel is in autocombat while it
waits in the queue for its next round, so this looks for it there.
Returns 1 if it is queued, 0 if not.
*/
char EXPORT
is_inside_autocombat(              /* is the channel queued to fight?      */
int unum)                          /*   channel (user number)              */
{
     int i;

     /* look through every slot of the ring queue for the channel */
     for (i=0 ; i < ACQSIZE ; i++) {
          if (acqueue[i] == unum) {
               return(TRUE);
          }
     }
     return(FALSE);
}

/*
Returns 1 if channel unum is in autocombat against the player on
channel target, 0 otherwise.  Both things must hold: the entry names
target as its player target, and the channel is still queued (an entry
keeps its old target after the fight has ended, so the queue decides).
unum is not range-checked.
*/
char EXPORT
is_combatting_user(                /* is unum fighting player target?      */
int unum,                          /*   channel that may be attacking      */
int target)                        /*   channel that may be attacked       */
{
     if (autocmbs[unum].user == target && is_inside_autocombat(unum)) {
          return(TRUE);
     }
     return(FALSE);
}

/*
Returns 1 if channel unum is in autocombat against the active monster
monnum, 0 otherwise.  Like is_combatting_user(), it needs both the
entry's monster target and the channel's place in the queue.  unum is
not range-checked.
*/
char EXPORT
is_combatting_monster(             /* is unum fighting this monster?       */
int unum,                          /*   channel that may be attacking      */
long monnum)                       /*   active monster number              */
{
     if (autocmbs[unum].monster == monnum && is_inside_autocombat(unum)) {
          return(TRUE);
     }
     return(FALSE);
}

/*
Returns 1 if any player in the game is in autocombat against unum,
0 otherwise.  Used to refuse actions that a player under attack may
not take: hiding, sneaking, closing or locking a door, the SYSOP
command (callers cmd_hide, can_sneak, cmd_close, cmd_lock, cmd_sysop;
the purposes are inferred from those names), and it also serves the
hang-up handler ljngame_huprou(), which is harder on a player who drops
the line in the middle of a fight than on one who does not.
*/
char EXPORT
is_being_attacked(                 /* is anyone fighting this player?      */
int unum)                          /*   channel (user number)              */
{
     int i;

     /* ask every channel that is in the game whether it fights unum */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && is_combatting_user(i,unum)) {
               return(TRUE);
          }
     }
     return(FALSE);
}

/*
Returns 1 if unum is fighting another player in either direction
(attacking someone, or being attacked by someone), 0 otherwise.  The
hang-up handler (LJNGAME) uses it to treat a hang-up during player
combat specially.
*/
char EXPORT
is_in_pvp_combat(                  /* in player-against-player combat?     */
int unum)                          /*   channel (user number)              */
{
     int i;

     /* check each other channel in both directions: unum attacks it, or */
     /* it attacks unum                                                   */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i)
           && (is_combatting_user(unum,i) || is_combatting_user(i,unum))) {
               return(TRUE);
          }
     }
     return(FALSE);
}

/*
Returns 1 if someone who is in autocombat against unum stands in the
same room as unum, 0 otherwise (also when unum has no player record).
Used by can_sneak() (LJNSUPP): a player may not sneak away from an
attacker who is right there.
*/
char EXPORT
attacker_is_in_same_room(          /* is an attacker in unum's room?       */
int unum)                          /*   channel (user number)              */
{
     int i;
     struct player *plr,*tplr;

     /* the player record of the one being attacked (its room and map) */
     plr=get_player(unum);
#ifdef GCWINNT
     if (plr == NULL) {
          return(FALSE);
     }
     /* look at every player who is fighting unum */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && is_combatting_user(i,unum)) {
               /* same room number on the same map: they are together */
               tplr=get_player(i);
               if (tplr != NULL
                && tplr->room == plr->room && tplr->map == plr->map) {
                    return(TRUE);
#else
     if (plr != NULL) {
          /* look at every player who is fighting unum */
          for (i=0 ; i < nterms ; i++) {
               if (user_is_in_game(i) && is_combatting_user(i,unum)) {
                    /* same room number on the same map: they are together */
                    tplr=get_player(i);
                    if (tplr != NULL
                     && tplr->room == plr->room && tplr->map == plr->map) {
                         return(TRUE);
                    }
#endif
               }
          }
     }
     return(FALSE);
}

/*
Checks whether a name the player typed matches the player's current
autocombat target.  On a match it returns the target's number (the
user number of a player, or the active monster number of a monster)
and sets *type to 1 for a player or 2 for a monster.  Otherwise it
returns 0 and leaves *type at 0.  Only one kind of target is looked at:
a player target takes precedence, and if it does not match the name,
the monster target (if any) is not tried.  Used by cmd_look() (LJNCMDA,
to look at the thing being fought) and by attack_monster_user()
(LJNCOMBT).  The caller's type codes are the CT_ values of this file.
*/
long EXPORT                        /*   returns the target's number, or 0  */
match_combat_target(               /* does a name match unum's target?     */
int unum,                          /*   channel (user number)              */
char *name,                        /*   name typed                         */
int *type)                         /*   out: 0 none, 1 player, 2 monster   */
{
     long target;
     struct actmon *mon;
     struct player *plr;

     target=0L;
     /* both pointers are needed; without them there is no answer */
     if (name == NULL || type == NULL) {
          return(0L);
     }
     *type=CT_NONE;
     if (autocmbs[unum].user != NOUSER) {
          /* fighting a player: compare with the first name */
          plr=get_player(autocmbs[unum].user);
          if (plr != NULL && ljnsame(name,plr->firstname)) {
               *type=CT_PLAYER;
               target=autocmbs[unum].user;
          }
     }
     else if (autocmbs[unum].monster != NOMONSTER) {
          /* fighting a monster: compare with the monster's name */
          mon=get_monster_data(autocmbs[unum].monster);
          if (mon != NULL && ljnsame(name,mon->name)) {
               *type=CT_MONSTER;
               target=autocmbs[unum].monster;
          }
     }
     /* 0 when nothing matched, else the user or monster number */
     return(target);
}

/*
Returns the attack type of unum's autocombat entry (ATK_BACKSTAB,
ATK_NORMAL, or a special move).  The entry keeps its type after the
fight ends.  Its caller is cmd_any_attack() (LJNCMDA).  unum is not
range-checked.
*/
int EXPORT
get_my_attack_type(                /* attack type of unum's autocombat     */
int unum)                          /*   channel (user number)              */
{
     return(autocmbs[unum].atktype);
}

/*
Returns the attack type of the first player found who is in autocombat
against unum, or 0 if nobody is.  can_sneak() (LJNSUPP) compares it
with ATK_BACKSTAB (a player being backstabbed cannot sneak away;
inferred from the caller).  Only the first attacker counts; the
second is_inside_autocombat() test repeats what is_combatting_user()
already checked.
*/
int EXPORT
attacker_type(                     /* attack type of unum's attacker       */
int unum)                          /*   channel (user number)              */
{
     int i;

     /* the first channel found that fights unum gives its attack type */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && is_combatting_user(i,unum)
           && is_inside_autocombat(i)) {
               return(autocmbs[i].atktype);
          }
     }
     return(0);
}

/*
Checks, once per energy update (LJNBKGND), that a player's autocombat
target is still within reach.
* A player target that has left the room is not dropped: the attacker
  is marked ST_TARGETGONE (and the player-attack counter is reset) and
  the mark is cleared again when the target is back in the room.
* A monster target that is gone or has left the room ends autocombat,
  with the "*Combat Off*" notice.
*/
void EXPORT
validate_auto_combat(              /* is the combat target still here?     */
int unum)                          /*   channel (user number)              */
{
     int target;
     struct player *plr;
     struct actmon *mon;
     unsigned monnum;

     /* only a channel that is queued for autocombat */
     if (is_inside_autocombat(unum)) {
          plr=get_player(unum);
          target=autocmbs[unum].user;
          /* a player target, or else a monster target? */
          if (target != NOUSER) {
               /* fighting a player: is the target in our room?       */
               /* (sic) plr is used here before it is tested for NULL */
               if (get_user_room(target) != plr->room
                || get_user_map(target) != plr->map) {
                    /* gone: mark it once, and restart the count of */
                    /* player attacks (pvpcnt, meaning inferred) */
                    if (plr != NULL && !(plr->status&ST_TARGETGONE)) {
                         plr->status|=ST_TARGETGONE;
                         plr->pvpcnt=0;
                    }
               }
               else if (plr != NULL) {
                    /* the target is here (again) */
                    plr->status&=~ST_TARGETGONE;
               }
          }
          else {
               /* fighting a monster: stop when it is gone or elsewhere */
               monnum=autocmbs[unum].monster;
               if (monnum != NOMONSTER) {
                    mon=get_monster_data(monnum);
                    if (mon == NULL || mon->room != plr->room
                     || mon->map != plr->map) {
                         /* leave the queue (energy capped), tell the player */
                         kill_autocombat(unum,TRUE);
                         display_autocombat_broken(unum,FALSE);
                    }
               }
          }
     }
}

/*
Repeats the player's last autocombat attack at once, on the strength
of the target that the channel's entry still holds.  The callers are
cmd_any_attack() and cmd_bash() (LJNCMDA) and cmd_cast() (LJNCMDB); in
cmd_any_attack() (19:04CA) it follows the end of any fight that was
running, so it appears to serve a command typed again without naming a
new target (inferred; the callers were not read in full).  It only acts
when the channel is not queued and the entry is of the kind that was
typed (melee or spell, as spell says).  It takes the entry's attack
type, checks that a backstab is still possible (not with a two-handed
weapon, and only while hidden and not sneaking), checks that the target
is still here, and attacks or casts.  inautocmb is cleared and
autocasting is set while this runs (autocasting is cleared again on
every exit).  Returns 1 when the attack or spell was performed, 0 when
nothing was done (the caller then handles the command itself).
*/
char EXPORT                        /*   returns 1 if it attacked           */
restart_autocombat(                /* repeat the autocombat attack now     */
int unum,                          /*   channel (user number)              */
char spell)                        /*   1 = the command was CAST           */
{
     struct player *tplr,*plr;
     struct item *itm;
#ifndef GCWINNT

#endif
     /* only for a valid channel that is not already queued, and only */
     /* when the command typed (attack or CAST) is what the entry does */
     if (unum < 0 || unum > nterms) {
          return(FALSE);
     }
     if (is_inside_autocombat(unum)) {
          return(FALSE);
     }
     if (autocmbs[unum].casting != spell) {
          return(FALSE);
     }
     /* this is not a queued round (inautocmb off), but the repeat of a */
     /* command the player just typed (autocasting on); then load the   */
     /* entry's attack type as the attack in progress                   */
     inautocmb=FALSE;
     autocasting=TRUE;
     atktype=autocmbs[unum].atktype;
     atkmove=autocmbs[unum].atktype;
     /* a repeated melee backstab has extra conditions */
     if (!spell && atkmove == ATK_BACKSTAB) {
          /* the player record is used without a NULL check here */
          plr=get_player(unum);
          if (plr->weapon != 0L) {
               /* no backstab with a two-handed weapon: the entry */
               /* falls back to plain attacks for good            */
               itm=get_item_data(plr->weapon);
               if (itm != NULL && (itm->wpntype == WPN_2HBLUNT
                                || itm->wpntype == WPN_2HSHARP)) {
                    prf("You cannot backstab with this weapon.\r");
                    tell_user(unum);
                    atktype=ATK_NORMAL;
                    atkmove=ATK_NORMAL;
                    autocmbs[unum].atktype=ATK_NORMAL;
               }
          }
          /* this blow is a backstab only from hiding, and not while */
          /* sneaking; otherwise it is a plain attack (the entry     */
          /* keeps its type)                                         */
          if (!plr->hidden || (plr->status&ST_SNEAKING)) {
               atkmove=ATK_NORMAL;
          }
     }
     if (autocmbs[unum].user != NOUSER) {
          /* the target is a player, who must still be in the game */
          if (!user_is_in_game(autocmbs[unum].user)) {
               inautocmb=FALSE;
               autocasting=FALSE;
               return(FALSE);
          }
          /* and in our room, and not hidden unless we see hidden */
          tplr=get_player(autocmbs[unum].user);
          plr=get_player(unum);
          if (tplr != NULL && plr != NULL
           && (tplr->room != plr->room || tplr->map != plr->map
            || (tplr->hidden && !(plr->status&ST_SEEHIDDEN)))) {
               prf(ANSI_LTREDBLK);
               prf("You do not see %s here!\r",tplr->firstname);
               tell_user(unum);
               autocasting=FALSE;
               return(FALSE);
          }
          if (autocmbs[unum].casting) {
               struct spell *spl;
#ifndef GCWINNT

#endif
               /* cast the autocombat spell at the player */
               spl=alloc_get_spell_data(autocmbs[unum].spellnum);
#ifdef GCWINNT
               if (spl != NULL) {
                    /* arguments: manual=0 (cast by autocombat, not typed; */
                    /* the item commands pass 1); the last, flag=1, has no  */
                    /* settled meaning (recovery analysis)                  */
                    cast_user_target(spl,unum,(long)autocmbs[unum].user,0,1);
#else
               if (spl == NULL) {
#endif
                    autocasting=FALSE;
#ifdef GCWINNT
                    free_spell_data(&spl);
                    return(TRUE);
#else
                    return(FALSE);
#endif
               }
#ifdef GCWINNT
               
          }
          else {
               /* melee attack on the player (announce=TRUE: tell everyone) */
               attack_user_user(unum,(long)autocmbs[unum].user,TRUE);
#else
               /* arguments: manual=0 (cast by autocombat, not typed; */
               /* the item commands pass 1); the last, flag=1, has no  */
               /* settled meaning (recovery analysis)                  */
               cast_user_target(spl,unum,(long)autocmbs[unum].user,0,1);
#endif
               autocasting=FALSE;
#ifndef GCWINNT
               free_spell_data(&spl);
#endif
               return(TRUE);
          }
#ifndef GCWINNT
          /* melee attack on the player (announce=TRUE: tell everyone) */
          attack_user_user(unum,(long)autocmbs[unum].user,TRUE);
          autocasting=FALSE;
          return(TRUE);
#endif
     }
#ifdef GCWINNT
     else if (autocmbs[unum].monster != NOMONSTER) {
#else
     if (autocmbs[unum].monster != NOMONSTER) {
#endif
          struct actmon *mon;
#ifndef GCWINNT

#endif
          /* the target is a monster, which must still be in our room */
          /* (a monster that no longer loads does not stop the attack) */
          mon=get_monster_data(autocmbs[unum].monster);
          plr=get_player(unum);
          if (mon != NULL && plr != NULL
           && (mon->room != plr->room || mon->map != plr->map)) {
               prf("You don't see your target here!\r");
               tell_user(unum);
               autocasting=FALSE;
               return(FALSE);
          }
          if (autocmbs[unum].casting) {
               struct spell *spl;
#ifndef GCWINNT

#endif
               /* cast the autocombat spell at the monster */
               spl=alloc_get_spell_data(autocmbs[unum].spellnum);
#ifdef GCWINNT
               if (spl != NULL) {
                    /* manual=0: cast by autocombat, not typed by the player */
                    cast_monster_target(spl,unum,autocmbs[unum].monster,0);
#else
               if (spl == NULL) {
#endif
                    autocasting=FALSE;
#ifdef GCWINNT
                    free_spell_data(&spl);
                    return(TRUE);
#else
                    return(FALSE);
#endif
               }
#ifdef GCWINNT
          }
          else {
               /* melee attack on the monster */
               attack_user_monster(unum,autocmbs[unum].monster);
#else
               /* manual=0: cast by autocombat, not typed by the player */
               cast_monster_target(spl,unum,autocmbs[unum].monster,0);
#endif
               autocasting=FALSE;
#ifndef GCWINNT
               free_spell_data(&spl);
#endif
               return(TRUE);
          }
#ifndef GCWINNT
          /* melee attack on the monster */
          attack_user_monster(unum,autocmbs[unum].monster);
          autocasting=FALSE;
          return(TRUE);
#endif
     }
     /* no target at all: nothing to repeat */
     autocasting=FALSE;
     return(FALSE);
}

/*
Sets up autocombat when the module starts (init__wccmmud(), LJNGAME):
allocates one entry per channel with no targets and a plain attack,
and empties the queue.
*/
void EXPORT
init_autocombat(void)              /* allocate and clear the tables        */
{
     int i;

     /* one zero-filled entry for each channel the BBS offers */
     autocmbs=(struct autocmb *)alczer(nterms*sizeof(struct autocmb));
     /* nobody is fighting anyone: no targets, plain attacks, no spell */
     for (i=0 ; i < nterms ; i++) {
          autocmbs[i].user=NOUSER;
          autocmbs[i].monster=NOMONSTER;
          autocmbs[i].atktype=ATK_NORMAL;
          autocmbs[i].casting=FALSE;
          autocmbs[i].spellnum=0;
     }
     /* every slot of the ring queue starts out free */
     for (i=0 ; i < ACQSIZE ; i++) {
          acqueue[i]=ACQ_EMPTY;
     }
}

/*
Takes the next entry out of the ring queue and frees its slot.
Returns the channel, ACQ_EMPTY for a slot that was killed, or
ACQ_ROUNDEND for the end-of-round marker.
*/
STATIC int                         /*   returns the channel taken out      */
dequeue_autocombat_user(void)      /* take the next queue entry            */
{
     int unum;

     /* take the entry at the read position and free its slot */
     unum=acqueue[acqhead];
     acqueue[acqhead]=ACQ_EMPTY;
     /* step the read position on, wrapping round at the end of the ring */
     acqhead++;
     if (acqhead >= ACQSIZE) {
          acqhead=0;
     }
     return(unum);
}

/*
Adds a channel (or the end-of-round marker) at the end of the ring
queue.  There is no check for a full queue: 550 slots are far more
than one entry per channel plus one marker.
*/
STATIC void
enqueue_autocombat_user(           /* add an entry to the queue            */
int unum)                          /*   channel, or ACQ_ROUNDEND           */
{
     /* store the entry at the write position */
     acqueue[acqtail]=unum;
     /* step the write position on, wrapping round at the end of the ring */
     acqtail++;
     if (acqtail >= ACQSIZE) {
          acqtail=0;
     }
}

/*
Performs one autocombat round for everyone who is queued (background
energy timer, LJNBKGND).  An end-of-round marker goes in first, so
that players queued again during this round (by engage_autocombat())
wait for the next one.  At most MAXROUNDRUN entries are handled.
*/
void EXPORT
do_autocombat(void)                /* run one round of autocombat          */
{
     long cnt;
     int unum;

     /* mark the end of this round, then take entries up to the mark */
     cnt=0L;
     enqueue_autocombat_user(ACQ_ROUNDEND);
     unum=dequeue_autocombat_user();
     /* the count is a safety stop against a queue that never reaches */
     /* the marker                                                    */
     while (unum != ACQ_ROUNDEND && cnt < MAXROUNDRUN) {
          cnt++;
          /* an ACQ_EMPTY entry is ignored by the callee */
          do_autocombat_for_user(unum);
          unum=dequeue_autocombat_user();
     }
}

/*
Performs one autocombat round for one channel: a melee attack or the
autocombat spell against the target player or monster, or a spell
without a target.  The attack and spell routines queue the player again
(engage_autocombat()) when the fight goes on; the channel was taken out
of the queue just before, so a round that does not queue it again is
the player's last.  Autocombat ends, with the "*Combat Off*" notice,
when the player has no hit points left or the target player has left
the game.  A channel with no player record is skipped without a word.
An entry with no target and no spell does nothing, yet counts as a
performed round, and as nothing queues the channel again its autocombat
quietly ends.  While a sysop has buffer debugging on (SYSOP DEBUG
BUFFERS, only in development mode), the buffer statistics are cleared
before the round and shown after it.  Returns 1 when the round was
carried out, 0 when the slot was empty, the channel is not in the game
or autocombat was ended instead.
*/
char EXPORT                        /*   returns 1 if the round was run     */
do_autocombat_for_user(            /* one autocombat round for a channel   */
int unum)                          /*   channel, or ACQ_EMPTY              */
{
#ifdef GCWINNT
     if (unum != ACQ_EMPTY) {
     if (!user_is_in_game(unum)) {
               return(FALSE);
#else
     if (unum != ACQ_EMPTY && user_is_in_game(unum)) {
          /*
          A player with no hit points left stops fighting.  This block,
          the two debugging blocks and the spell blocks below declare
          their own locals: in the original the player record, the saved
          channel and the spell pointer all share one 4-byte stack slot,
          which the compiler only does for variables of separate blocks.
          */
          {
               struct player *plr;

               plr=get_player(unum);
               if (plr == NULL) {
                    return(FALSE);
               }
               /* dead or dying: no more rounds, just the notice */
               if (plr->hp <= 0) {
                    display_autocombat_broken(unum,FALSE);
                    return(FALSE);
               }
#endif
          }
#ifdef GCWINNT
     /*
     A player with no hit points left stops fighting.  This block,
     the two debugging blocks and the spell blocks below declare
     their own locals: in the original the player record, the saved
     channel and the spell pointer all share one 4-byte stack slot,
     which the compiler only does for variables of separate blocks.
     */
     {
          struct player *plr;
          plr=get_player(unum);
          if (plr != NULL) {
                         if (plr->hp <= 0) {
                              display_autocombat_broken(unum,FALSE);
                              return(FALSE);
                         }
                    }
                    else {
                         return(FALSE);
                    }
     }
     /* buffer debugging: start the statistics afresh for this round */
     if (devmode && uflags[unum].debug == DBG_BUFFERS) {
          int oldusr;
          /* make unum the kernel's current user for a moment, */
          /* then switch back to whoever was current           */
          oldusr=usrnum;
          curusr(unum);
          clear_statistics();
          curusr(oldusr);
     }
     /* flag the round as an automatic repeat, and make the entry's */
     /* attack type the attack in progress                         */
     inautocmb=TRUE;
     atktype=autocmbs[unum].atktype;
     atkmove=autocmbs[unum].atktype;
     if (autocmbs[unum].user != NOUSER) {
          /* the target is a player, who must still be in the game */
          if (!user_is_in_game(autocmbs[unum].user)) {
               display_autocombat_broken(unum,FALSE);
               inautocmb=FALSE;
               return(FALSE);
#else
          /* buffer debugging: start the statistics afresh for this round */
          if (devmode && uflags[unum].debug == DBG_BUFFERS) {
               int oldusr;

               /* make unum the kernel's current user for a moment, */
               /* then switch back to whoever was current           */
               oldusr=usrnum;
               curusr(unum);
               clear_statistics();
               curusr(oldusr);
#endif
          }
#ifdef GCWINNT
          if (autocmbs[unum].casting) {
#else
          /* flag the round as an automatic repeat, and make the entry's */
          /* attack type the attack in progress                         */
          inautocmb=TRUE;
          atktype=autocmbs[unum].atktype;
          atkmove=autocmbs[unum].atktype;
          if (autocmbs[unum].user != NOUSER) {
               /* the target is a player, who must still be in the game */
               if (!user_is_in_game(autocmbs[unum].user)) {
                    display_autocombat_broken(unum,FALSE);
                    inautocmb=FALSE;
                    return(FALSE);
               }
               if (autocmbs[unum].casting) {
                    struct spell *spl;

                    /* cast the autocombat spell at the player; the spell */
                    /* record is loaded for the cast and released after   */
                    /* (manual=0 and flag=1, as in restart_autocombat)    */
                    spl=alloc_get_spell_data(autocmbs[unum].spellnum);
                    if (spl != NULL) {
                         cast_user_target(spl,unum,
                                          (long)autocmbs[unum].user,0,1);
                         free_spell_data(&spl);
                    }
               }
               else {
                    /* melee attack on the player (announce=TRUE) */
                    attack_user_user(unum,(long)autocmbs[unum].user,TRUE);
               }
          }
          else if (autocmbs[unum].monster != NOMONSTER) {
               /* the target is a monster */
               if (autocmbs[unum].casting) {
                    struct spell *spl;

                    /* cast the autocombat spell at the monster */
                    spl=alloc_get_spell_data(autocmbs[unum].spellnum);
                    if (spl != NULL) {
                         cast_monster_target(spl,unum,
                                             autocmbs[unum].monster,0);
                         free_spell_data(&spl);
                    }
               }
               else {
                    /* melee attack on the monster */
                    attack_user_monster(unum,autocmbs[unum].monster);
               }
          }
          else if (autocmbs[unum].casting) {
#endif
               struct spell *spl;
#ifdef GCWINNT
               /* cast the autocombat spell at the player; the spell */
               /* record is loaded for the cast and released after   */
               /* (manual=0 and flag=1, as in restart_autocombat)    */
#else

               /* no target: a spell that needs none (an area spell, say); */
               /* mode 0 is what autocombat passes (LJNSPEC passes 1)      */
#endif
               spl=alloc_get_spell_data(autocmbs[unum].spellnum);
               if (spl != NULL) {
#ifdef GCWINNT
                    cast_user_target(spl,unum,
                                     (long)autocmbs[unum].user,0,1);
#else
                    cast_no_target(spl,unum,0);
#endif
                    free_spell_data(&spl);
               }
          }
#ifdef GCWINNT
          else {
               /* melee attack on the player (announce=TRUE) */
               attack_user_user(unum,(long)autocmbs[unum].user,TRUE);
#else
          /* the round is over: no longer an automatic repeat */
          inautocmb=FALSE;
          /* buffer debugging: show what this round used */
          if (devmode && uflags[unum].debug == DBG_BUFFERS) {
               int oldusr;

               /* show the statistics on unum's screen */
               oldusr=usrnum;
               curusr(unum);
               display_buffer_statistics();
               curusr(oldusr);
#endif
          }
#ifndef GCWINNT
          return(TRUE);
#endif
     }
#ifdef GCWINNT
     else if (autocmbs[unum].monster != NOMONSTER) {
          /* the target is a monster */
          if (autocmbs[unum].casting) {
               struct spell *spl;
               /* cast the autocombat spell at the monster */
               spl=alloc_get_spell_data(autocmbs[unum].spellnum);
               if (spl != NULL) {
                    cast_monster_target(spl,unum,
                                        autocmbs[unum].monster,0);
                    free_spell_data(&spl);
               }
          }
          else {
               /* melee attack on the monster */
               attack_user_monster(unum,autocmbs[unum].monster);
          }
     }
     else if (autocmbs[unum].casting) {
          struct spell *spl;
          /* no target: a spell that needs none (an area spell, say); */
          /* mode 0 is what autocombat passes (LJNSPEC passes 1)      */
          spl=alloc_get_spell_data(autocmbs[unum].spellnum);
          if (spl != NULL) {
               cast_no_target(spl,unum,0);
               free_spell_data(&spl);
          }
     }
     /* the round is over: no longer an automatic repeat */
     inautocmb=FALSE;
     /* buffer debugging: show what this round used */
     if (devmode && uflags[unum].debug == DBG_BUFFERS) {
          int oldusr;
          /* show the statistics on unum's screen */
          oldusr=usrnum;
          curusr(unum);
          display_buffer_statistics();
          curusr(oldusr);
     }
     return(TRUE);
     }
#else
     /* an empty slot, or a channel that has left the game */
#endif
     return(FALSE);
}

/*
Performs the autocombat round of a channel only if it is a melee
backstab.  Returns what do_autocombat_for_user() returned, or 0 when
the entry is not a backstab (or the slot is empty).
*/
STATIC char                        /*   returns 1 if a backstab was run    */
do_backstab_for_user(              /* run the round only for a backstab    */
int unum)                          /*   channel, or ACQ_EMPTY              */
{
     /* a live slot whose entry is a melee backstab (not a spell)      */
     if (unum != ACQ_EMPTY && autocmbs[unum].atktype == ATK_BACKSTAB
      && !autocmbs[unum].casting) {
          return(do_autocombat_for_user(unum));
     }
     return(FALSE);
}

/*
Starts (or continues) autocombat: fills the channel's entry and queues
the channel for the next round.  The attack type is taken from atkmove,
the attack being made now.  Called by the attack and spell routines
(LJNCOMBT, LJNSPELL, ...) after each attack that should be repeated.
*/
void EXPORT
engage_autocombat(                 /* queue a channel's next attack        */
int unum,                          /*   channel (user number)              */
int target_usr,                    /*   player target, or NOUSER           */
unsigned target_mon,               /*   monster target, or NOMONSTER       */
char spell,                        /*   1 = cast spellnum each round       */
int spellnum)                      /*   spell to cast                      */
{
     /* remember who or what is being fought, how, and with which spell */
     autocmbs[unum].user=target_usr;
     autocmbs[unum].monster=target_mon;
     autocmbs[unum].atktype=atkmove;
     autocmbs[unum].casting=spell;
     autocmbs[unum].spellnum=spellnum;
     /* and put the channel at the end of the queue for the next round */
     enqueue_autocombat_user(unum);
}

/*
Ends a channel's autocombat by freeing every queue slot it holds (the
entry itself keeps its targets).  With reset set, energy left over
above the player's energy per round is taken away as well (so that
stopping a fight does not leave a stock of unspent energy for the next
action; the purpose is inferred).  Every call in the DLL passes
reset=1 (all call sites were checked in the disassembly).  Nothing is
sent to the player: display_autocombat_broken() does that.
*/
void EXPORT
kill_autocombat(                   /* stop a channel's autocombat          */
int unum,                          /*   channel (user number)              */
char reset)                        /*   1 = also cap the energy left       */
{
     int i;
     struct player *plr;

     /* free every queue slot the channel holds; the round runner skips */
     /* free slots, so the channel will not act again                  */
     for (i=0 ; i < ACQSIZE ; i++) {
          if (acqueue[i] == unum) {
               acqueue[i]=ACQ_EMPTY;
          }
     }
     /* with reset: no more energy left than one round's worth */
     if (reset) {
          plr=get_player(unum);
          if (plr != NULL && plr->energy > plr->maxenergy) {
               plr->energy=plr->maxenergy;
          }
     }
}

/*
Stops the autocombat of everyone who is fighting the player on channel
target_usr.  Called from cleanup_when_user_leaves() and
user_allowed_in_room() (LJNUTIL), i.e. when that player leaves the game
or the room (the second purpose is inferred from the name).  The
attackers are not told; the caller handles that.
*/
void EXPORT
kill_autocombat_against(           /* stop all fights against a player     */
int target_usr)                    /*   channel being attacked             */
{
     int i;

     /* every channel in the game that is fighting target_usr stops */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && is_combatting_user(i,target_usr)) {
               kill_autocombat(i,TRUE);
          }
     }
}

/*
Stops the autocombat of everyone who is fighting the active monster
monnum.  Called from the combat, spell and background routines
(LJNCOMBT, LJNSPELL, LJNBKGND, LJNROOMC) when a monster dies or is
otherwise removed (inferred from the callers).  The players are not
told; the caller handles that.
*/
void EXPORT
kill_autocombat_against_monster(   /* stop all fights against a monster    */
long monnum)                       /*   active monster number              */
{
     int i;

     /* every channel in the game that is fighting monnum stops */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && is_combatting_monster(i,monnum)) {
               kill_autocombat(i,TRUE);
          }
     }
}

/*
Shares the experience for a kill among the players who fought the
victim, and ends their autocombat.  Exactly one of target_usr (a
player victim) and target_mon (a monster victim) should name the victim.
The share goes, in equal parts and at least 1 point each, to:
* unum, the player who made the kill;
* everyone in autocombat against the same victim;
* everyone in autocombat with no target at all (casting a spell that
  needs none) who stands in the room given by room and map.
Those in the first two groups also leave autocombat ("*Combat Off*").
The count of shares includes unum even when unum is not queued.
Nothing happens when no victim is named, when both a player and a
monster are named (neither half below matches), or when exp is 0.  The
pot is divided by the number of shares (the integer part), so a
remainder is lost.  Called by the attack and spell routines when
something dies (LJNCOMBT, LJNSPELL, LJNMONST, LJNBKGND).  The two halves
of the function (monster victim, player victim) are copies of each
other.
Original quirks, kept: the player records of the casters without a
target are used without a NULL test, and the killer is counted even
when not queued.
*/
void EXPORT
distribute_experience(             /* share a kill's experience            */
int unum,                          /*   channel that made the kill         */
unsigned long exp,                 /*   experience for the whole kill      */
int target_usr,                    /*   player killed, or NOUSER           */
long target_mon,                   /*   monster killed, or NOMONSTER       */
long room,                         /*   room where it happened             */
long map)                          /*   map of that room                   */
{
     int i;
     unsigned cnt;
     struct player *plr;
#ifndef GCWINNT

#endif
     /* the killer always gets a share */
     cnt=1;
     /* nothing to share without a victim or without experience */
     if (target_usr == NOUSER && target_mon == NOMONSTER) {
          return;
     }
     if (exp == 0L) {
          return;
     }
     if (target_usr == NOUSER) {
          /* a monster was killed: count the others who fought it */
          for (i=0 ; i < nterms ; i++) {
               if (autocmbs[i].monster == target_mon) {
                    /* in autocombat against the same monster */
                    if (is_inside_autocombat(i) && i != unum) {
                         cnt++;
                    }
               }
#ifdef GCWINNT
               else if (autocmbs[i].monster == NOMONSTER
                && autocmbs[i].user == NOUSER
                && is_inside_autocombat(i) && i != unum) {
#else
               else if (autocmbs[i].monster == NOMONSTER
                     && autocmbs[i].user == NOUSER
                     && is_inside_autocombat(i) && i != unum) {
#endif
                    /* casting without a target, in the same room */
                    /* (the record is not checked for NULL)       */
                    plr=get_player(i);
                    if (plr->room == room && plr->map == map) {
                         cnt++;
                    }
               }
          }
          /* everyone gets an equal share, and at least one point; exp */
          /* is unsigned, so "<= 0" can only mean that it came to 0    */
#ifdef GCWINNT
          exp=exp/cnt;
#else
          exp/=cnt;
#endif
          if (exp <= 0L) {
               exp=1L;
          }
          /* hand out the shares */
          for (i=0 ; i < nterms ; i++) {
               if (autocmbs[i].monster == target_mon || i == unum) {
                    /* the killer and the fighters: share, and their */
                    /* autocombat is over                            */
                    if (is_inside_autocombat(i) || i == unum) {
                         /* verbose=TRUE: the player is told what was */
                         /* gained (meaning inferred from the name)   */
                         add_experience(i,exp,TRUE);
                         kill_autocombat(i,TRUE);
                         display_autocombat_broken(i,FALSE);
                    }
               }
#ifdef GCWINNT
               else if (autocmbs[i].monster == NOMONSTER
                && autocmbs[i].user == NOUSER
                && (is_inside_autocombat(i) || i == unum)) {
#else
               else if (autocmbs[i].monster == NOMONSTER
                     && autocmbs[i].user == NOUSER
                     && (is_inside_autocombat(i) || i == unum)) {
#endif
                    /* casters without a target in the room: share only */
                    plr=get_player(i);
                    if (plr->room == room && plr->map == map) {
                         add_experience(i,exp,TRUE);
                    }
               }
          }
     }
     else if (target_mon == NOMONSTER) {
          /* a player was killed: count the others who fought him */
          for (i=0 ; i < nterms ; i++) {
               if (autocmbs[i].user == target_usr) {
                    /* in autocombat against the same player */
                    if (is_inside_autocombat(i) && i != unum) {
                         cnt++;
                    }
               }
#ifdef GCWINNT
               else if (autocmbs[i].monster == NOMONSTER
                && autocmbs[i].user == NOUSER
                && is_inside_autocombat(i) && i != unum) {
#else
               else if (autocmbs[i].monster == NOMONSTER
                     && autocmbs[i].user == NOUSER
                     && is_inside_autocombat(i) && i != unum) {
#endif
                    /* casting without a target, in the same room */
                    plr=get_player(i);
                    if (plr->room == room && plr->map == map) {
                         cnt++;
                    }
               }
          }
          /* everyone gets an equal share, and at least one point; exp */
          /* is unsigned, so "<= 0" can only mean that it came to 0    */
#ifdef GCWINNT
          exp=exp/cnt;
#else
          exp/=cnt;
#endif
          if (exp <= 0L) {
               exp=1L;
          }
          /* hand out the shares */
          for (i=0 ; i < nterms ; i++) {
               if (autocmbs[i].user == target_usr || i == unum) {
                    /* the killer and the fighters: share, and their */
                    /* autocombat is over                            */
                    if (is_inside_autocombat(i) || i == unum) {
                         /* verbose=TRUE: the player is told what was */
                         /* gained (meaning inferred from the name)   */
                         add_experience(i,exp,TRUE);
                         kill_autocombat(i,TRUE);
                         display_autocombat_broken(i,FALSE);
                    }
               }
#ifdef GCWINNT
               else if (autocmbs[i].monster == NOMONSTER
                && autocmbs[i].user == NOUSER
                && (is_inside_autocombat(i) || i == unum)) {
#else
               else if (autocmbs[i].monster == NOMONSTER
                     && autocmbs[i].user == NOUSER
                     && (is_inside_autocombat(i) || i == unum)) {
#endif
                    /* casters without a target in the room: share only */
                    plr=get_player(i);
                    if (plr->room == room && plr->map == map) {
                         add_experience(i,exp,TRUE);
                    }
               }
          }
     }
}

/*
Lets a monster charmed by the player on channel unum fight alongside
that player.  It is called by do_monster_combat() (LJNBKGND, 6:37F9 to
6:381D) for a monster that has AMF_CHARMED set, and only while its
master (unum) is in autocombat; a charmed monster whose master is not
fighting is not called at all.  The monster attacks the player's
autocombat target, player or monster.  If the player is attacking the
charmed monster itself, the charm breaks: the monster loses AMF_CHARMED
and every spell on it with the Enslave Creature ability is ended (a
spell number that no longer loads is simply removed).  A monster whose
master has no target does nothing.  The monster is flagged as changed
(dirty) when its spell slots are cleared, so that the record is saved
later.
*/
void
do_charmed_monster_combat(         /* charmed monster joins its master     */
int unum,                          /*   channel of the charming player     */
struct actmon *mon)                /*   the charmed monster                */
{
     struct spell *spl;
     int i,j;

     if (autocmbs[unum].user != NOUSER) {
          /* the master fights a player: attack that player */
          attack_monster_user(mon->number,autocmbs[unum].user);
     }
     else if (autocmbs[unum].monster != NOMONSTER) {
          if (autocmbs[unum].monster == mon->number) {
               /* the master attacks this very monster: the charm ends */
               mon->flags&=~AMF_CHARMED;
               /* look through the monster's spell slots (spells in */
               /* effect on it, with their values and durations)    */
               for (i=0 ; i < NMONSPELLS ; i++) {
                    if (mon->spells[i] != 0) {
                         spl=get_spell_data(mon->spells[i]);
                         if (spl != NULL) {
                              /* end the spell if it is an enslavement.   */
                              /* (sic) the loop does not stop at the first */
                              /* match, so a spell that lists the ability  */
                              /* twice would be terminated twice           */
                              for (j=0 ; j < NRECABILS ; j++) {
                                   if (spl->abilities[j] == ABL_ENSLAVE) {
                                        /* undo the spell's effects on the */
                                        /* monster, using the value it was */
                                        /* cast with                       */
#ifdef GCWINNT
                                        perform_spell_termination_monster_upkeep(
                                             mon,spl,mon->spellvals[i]);
#else
                                        perform_spell_termination_monste(
                                             mon,spl,mon->spellvals[i]);
#endif
                                        mon->dirty=TRUE;
                                        mon->spells[i]=0;
                                        mon->spellvals[i]=0;
                                        mon->spelldurs[i]=0;
                                   }
                              }
                         }
                         else {
                              /* the spell record is gone: drop the slot */
                              mon->dirty=TRUE;
                              mon->spells[i]=0;
                              mon->spellvals[i]=0;
                              mon->spelldurs[i]=0;
                         }
                    }
               }
          }
          else {
               /* the master fights another monster: attack it too */
               attack_monster_monster(mon->number,
                                      (long)autocmbs[unum].monster);
          }
     }
}

/*
Runs the backstabs of the coming round before anything else
(background energy timer, LJNBKGND, just before do_autocombat()).
It goes once through the queue up to a new end-of-round marker:
backstab entries are performed now, every other entry is queued again
behind the marker so that do_autocombat() still finds it.  A backstab
that was performed is queued again by the attack code if the fight
goes on.  A backstab entry whose round returns 0 (player not in the
game or without a record, no hit points left, target player gone) is
queued again behind the marker like the others (15:1584 to 158F), and
do_autocombat() then takes it off again, so the "*Combat Off*" notice
for no hit points or a vanished target can be shown twice (inferred
from the code, not run).  At most MAXROUNDRUN entries are handled.
*/
void
do_backstab_autocombat(void)       /* run the round's backstabs first      */
{
     int unum;
     long cnt;

     /* mark the end of this round, then take entries up to the mark */
     cnt=0L;
     enqueue_autocombat_user(ACQ_ROUNDEND);
     unum=dequeue_autocombat_user();
     while (unum != ACQ_ROUNDEND && cnt < MAXROUNDRUN) {
          cnt++;
          /* a backstab is performed now; everything else (not killed */
          /* slots) goes back in, behind the mark, for do_autocombat() */
          /* (a backstab that was performed, returning 1, is not put   */
          /* back here: the attack code queues it again if the fight   */
          /* goes on; one that returned 0 does go back)                */
          if (unum != ACQ_EMPTY && !do_backstab_for_user(unum)) {
               enqueue_autocombat_user(unum);
          }
          unum=dequeue_autocombat_user();
     }
}
