/***************************************************************************
 *                                                                         *
 *   LJNUSE.C                                                              *
 *                                                                         *
 *   Using items and keeping track of limited items.  The USE, OPEN,       *
 *   LIGHT, EAT and DRINK commands (LJNCMDA, LJNCMDB) come here to apply   *
 *   an item's abilities: learning a spell from a scroll, restoring hit    *
 *   points or mana, lighting, unlocking a door or gate with a key, or     *
 *   casting the spell an item is linked to at nobody, a player, a monster *
 *   or an item.  The combat code (LJNCOMBT) calls the player and monster  *
 *   versions to fire an item's Auto Use abilities at the victim it hits.  *
 *   Equipping and removing an item adds or takes away the abilities it    *
 *   grants while worn.  The second half keeps the limited-item ownership  *
 *   file (WCCITOWN, itownbb) up to date: a record per copy of a limited   *
 *   item, saying whether a player, a room or an active monster holds it,  *
 *   so the game can enforce how many copies may exist.  Changes are       *
 *   written to the activity log when the TRACK_LIMITED setting (tracklim) *
 *   is on.                                                                *
 *                                                                         *
 ***************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

#define EXLOCKED    2              /* exit lock state: locked              */
#define EXUNLOCKED  1              /*   unlocked (timer locks it again)    */
#define MAXOWNSCAN  1000           /* most records one scan examines       */

/* the empty function that ends this file (never called) */
STATIC void unused_use_stub(void);

#ifdef GCWINNT
/*
The one variable of this file (data segment 47, offsets 0000-0040): a
record buffer for the limited-item ownership file.  The six functions
remove_logical_from_user/room/monster and add_logical_to_user/room/monster
each point a local at it (14:1098, 11EF, 1351, 1498, 15ED, 1752) and pass
it to the Btrieve calls on itownbb.  The remove functions read records into
it with dfaStepLock() and delete them with dfaDelete(); the add functions read the
last record with dfaAcqLock() to pick the next record id, clear the buffer
with setmem(...,0x41,0) (0x41 = 65 = sizeof(struct itemown)), fill it in
and insert it with dfaInsertDup() (14:1503-158E, 1658-16ED, 17BD-1841).
No other object references segment 47, so it is static.  The string
literals follow directly at 0041 (the first is ANSI_CLRLINE).
*/
#else
/*
The one variable of this file (data segment 47, offsets 0000-0040): a
record buffer for the limited-item ownership file.  The six functions
remove_logical_from_user/room/monster and add_logical_to_user/room/monster
each point a local at it (14:1098, 11EF, 1351, 1498, 15ED, 1752) and pass
it to the Btrieve calls on itownbb.  The remove functions read records into
it with stpbtvl() and delete them with delbtv(); the add functions read the
last record with obtbtvl() to pick the next record id, clear the buffer
with setmem(...,0x41,0) (0x41 = 65 = sizeof(struct itemown)), fill it in
and insert it with dinsbtv() (14:1503-158E, 1658-16ED, 17BD-1841).
No other object references segment 47, so it is static.  The string
literals follow directly at 0041 (the first is ANSI_CLRLINE).
*/
#endif
static struct itemown itownrec;    /* WCCITOWN record being built or read  */

/*
Uses an item without a target: the USE command with nothing named after
the item, and the OPEN, LIGHT, EAT and DRINK commands (cmd_use, cmd_open,
cmd_light, cmd_eat, cmd_drink).  Each of the item's ability slots is
applied in turn:

  * Heal and Heal Mana restore hit points or mana (capped at the maximum);
  * Alter General Light and its Duration add to the player's own light;
  * Link to Spell is a scroll: the player learns the spell, if able to;
  * One Time Cast casts the spell at once, and the function returns its
    result directly, leaving the output unsent;
  * Auto Use Abilities stops the list when the item is used by hand.

A key (item type ITEM_KEY) then tries the lock of the exit in direction
'dir': a matching Key exit, or a matching Door or Gate exit, is unlocked
on both sides and queued to lock again later (add_exit_to_list()).
Returns 1 when something happened, 0 otherwise.  The output has been
sent to the player (tell_user()) except on the One Time Cast path.

'dir' is only a direction when a key is used: USE key NORTH passes the
direction (cmd_use checks it, 0 to 9, the DIR_xxx values).  Every other
caller passes its own command number (CMD_USE, CMD_EAT, ...), which the
code ignores unless the item is a key.  The combat code never calls this
function, so 'dir' is never DIR_AUTOUSE here (inferred) and the Auto Use
slot always ends the list.

(sic) The key code does not check that 'dir' is below NDIRS.  USE key
with no direction word reaches it with the command number (CMD_USE, 22,
cmd_use 23:02F2), and the exit tables are then read past their ten
entries.  The reads stay inside the room record, and the code could
write there only if the bytes found happened to match the key's number;
the fix would be a test of dir < NDIRS before the key code.
*/
char EXPORT
use_no_target(                     /* use an item on nothing in particular */
struct item *itm,                  /*   the item being used                */
int unum,                          /*   user number of the player          */
int dir)                           /*   key: exit direction (see above)    */
{
     int i;
     int words;
     int spellnum;
     struct spell *spl;
     struct spell *known;
     struct player *plr;
     struct room *rm;
     struct room *rm2;
     char rc;
     char stop;
     int cnt;
     char name[30];

     /* the player using the item; nothing to do without both             */
     plr=get_player(unum);
     rc=0;
     stop=0;
     if (itm == NULL || plr == NULL) {
          return(0);
     }
     /* apply the item's abilities one slot at a time                      */
     for (i=0 ; i < NITEMABILS && !stop ; i++) {
          switch (itm->abilities[i]) {
          case ABL_AUTOUSE:
               /* the abilities after this one are for automatic use in    */
               /* combat (DIR_AUTOUSE) only: stop when used by hand        */
               if (dir != DIR_AUTOUSE) {
                    stop=1;
               }
               break;
          case ABL_GENLIGHT:
               /* the item lights up the player's surroundings             */
               plr->light+=itm->abilvals[i];
               rc=1;
               break;
          case ABL_GENLIGHTTIME:
               /* ... for this many more ticks                             */
               plr->lighttime+=itm->abilvals[i];
               rc=1;
               break;
          case ABL_LINKSPELL:
               /*
               A scroll: reading it teaches the player the linked spell,
               provided user_can_use_spell() allows the player that spell
               and the player does not know it yet.
               */
               spl=get_spell_data(itm->abilvals[i]);
               if (spl == NULL) {
                    break;
               }
               /* keep the name and number: spl is a spell cache slot that */
               /* the lookups below may reuse (inferred)                   */
               strcpy(name,spl->name);
               spellnum=spl->number;
               /* clear the player's input line before the messages        */
               prf(ANSI_CLRLINE);
               if (!user_can_use_spell(plr,spl)) {
                    prf("You don't know what to do with this!\r");
                    break;
               }
               /* look the spell up by name in the player's spellbook      */
               /* ('words' is filled in but not used here)                 */
               cnt=0;
               known=find_spell_in_spellbook(unum,name,&words,1,&cnt);
               terminate_multiple_matches(1);
               if (known != NULL && known->number == spellnum) {
                    prf("You realize that you already know this scroll!\r");
                    break;
               }
               if (add_spell_to_spellbook(unum,itm->abilvals[i])) {
                    prf("You read %s and learn the spell %s.\r",itm->name,
                        name);
                    rc=1;
                    break;
               }
               /* the spellbook would not take it (full, inferred)         */
               prf("You don't know what to do with this!\r");
               break;
          case ABL_ONETIMECAST:
               /*
               Cast the linked spell with no target.  A spell of a magery
               school needs a player who may cast it; a spell of no school
               (magery 0) works for anyone.  The cast's result is returned
               at once, without sending the output.
               */
               spl=alloc_get_spell_data(itm->abilvals[i]);
               if (spl == NULL) {
                    break;
               }
               if (spl->magery == MAGERY_NONE || user_can_use_spell(plr,spl)) {
                    /* mode 1: the spell comes from an item, not from CAST  */
                    rc=cast_no_target(spl,unum,1);
                    free_spell_data(&spl);
                    return(rc);
               }
               /* not allowed: throw away the spell's output, if any       */
               clrprf();
               free_spell_data(&spl);
               return(0);
          case ABL_HEAL:
               /* restore hit points, up to the maximum                    */
               plr->hp+=itm->abilvals[i];
               if (plr->hp > plr->maxhp) {
                    plr->hp=plr->maxhp;
               }
               prf("You receive %d hit points.\r",itm->abilvals[i]);
               rc=1;
               break;
          case ABL_HEALMANA:
               /* restore (or drain) mana, kept within 0..maximum          */
               plr->mana+=itm->abilvals[i];
               if (plr->mana < 0) {
                    plr->mana=0;
               }
               if (plr->mana > plr->maxmana) {
                    plr->mana=plr->maxmana;
               }
               prf("You receive %d mana.\r",itm->abilvals[i]);
               rc=1;
               break;
          }
     }
     /*
     A key works on the exit in direction 'dir' of the player's room.  A
     Key exit holds its key's item number in exitpar1s and its state in
     exitpar2s (2 locked, 1 unlocked); a Door or Gate exit holds its key
     in exitpar4s and its state in exitpar1s.  The remaining parameter
     (exitpar4s of a Key exit, exitpar3s of a Door or Gate) says how long
     the exit stays unlocked before add_exit_to_list()'s timer locks it
     again, at least 1.  Only its low word is read (word compares at
     14:03DB and 14:05F7), hence the (int) casts.
     */
     if (itm->type == ITEM_KEY) {
          /* the player's room; the exit must lead somewhere               */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL && rm->exits[dir] != 0) {
               if (rm->exittypes[dir] == EXIT_KEY
                && rm->exitpar1s[dir] == itm->number) {
                    /* the key fits a Key exit                             */
                    rc=1;
                    rm->changed=1;
                    if (rm->exitpar2s[dir] == EXLOCKED) {
                         /* unlock this side and queue it to lock again    */
                         rm->exitpar2s[dir]=EXUNLOCKED;
                         add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                            (int)rm->exitpar4s[dir] > 1
                            ? (int)rm->exitpar4s[dir] : 1);
                         /* unlock the same exit seen from the other room, */
                         /* if it leads back here and is a Key exit too    */
                         rm2=get_room_data(rm->exits[dir],rm->mapnum);
                         if (rm2 != NULL
                          && rm2->exits[revdir[dir]] == rm->roomnum
                          && rm2->exittypes[revdir[dir]] == EXIT_KEY) {
                              rm2->changed=1;
                              rm2->exitpar2s[revdir[dir]]=EXUNLOCKED;
                              add_exit_to_list(rm2->roomnum,rm2->mapnum,
                                 revdir[dir],
                                 (int)rm2->exitpar4s[revdir[dir]] > 1
                                 ? (int)rm2->exitpar4s[revdir[dir]] : 1);
                         }
                         prf("You successfully unlocked the door.\r");
                    }
                    else {
                         prf("The door was not locked.\r");
                    }
               }
               else if ((rm->exittypes[dir] == EXIT_DOOR
                      || rm->exittypes[dir] == EXIT_GATE)
                     && rm->exitpar4s[dir] == itm->number) {
                    /* the key fits a Door or Gate exit                    */
                    rc=1;
                    rm->changed=1;
                    if (rm->exitpar1s[dir] == EXLOCKED) {
                         /* unlock this side and queue it to lock again    */
                         rm->exitpar1s[dir]=EXUNLOCKED;
                         add_exit_to_list(rm->roomnum,rm->mapnum,dir,
                            (int)rm->exitpar3s[dir] > 1
                            ? (int)rm->exitpar3s[dir] : 1);
                         /* unlock the same exit seen from the other room, */
                         /* if it leads back here and is a Door or Gate    */
                         rm2=get_room_data(rm->exits[dir],rm->mapnum);
                         if (rm2 != NULL
                          && rm2->exits[revdir[dir]] == rm->roomnum
                          && (rm2->exittypes[revdir[dir]] == EXIT_GATE
                           || rm2->exittypes[revdir[dir]] == EXIT_DOOR)) {
                              rm2->changed=1;
                              rm2->exitpar1s[revdir[dir]]=EXUNLOCKED;
                              add_exit_to_list(rm2->roomnum,rm2->mapnum,
                                 revdir[dir],
                                 (int)rm2->exitpar3s[revdir[dir]] > 1
                                 ? (int)rm2->exitpar3s[revdir[dir]] : 1);
                         }
                         prf("You successfully unlocked the %s.\r",
                             rm->exittypes[dir] == EXIT_DOOR ? "door"
                                                             : "gate");
                    }
                    else {
                         prf("The %s was not locked.\r",
                             rm->exittypes[dir] == EXIT_DOOR ? "door"
                                                             : "gate");
                    }
               }
               else {
                    /* wrong key, or not a lockable exit.  (sic) spr()    */
                    /* takes the item name as a format string, so a '%'   */
                    /* in the name would be read as a format code (item   */
                    /* names come from the item records, not from players)*/
                    prf("The %s doesn't seem to fit that lock.\r",
                        spr(itm->name));
               }
          }
     }
     tell_user(unum);
     return(rc);
}

/*
Uses an item on another player (USE item ON player, cmd_use, which passes
its command number as 'dir'), or applies an item's Auto Use abilities to
the player hit in combat (attack_user_user() passes dir DIR_AUTOUSE).
The effects go to the target: light, hit points and mana are added to
the target's character, and a One Time Cast spell is cast by the user at
the target with cast_user_target().

How Auto Use Abilities works: its value is a percent chance (0 means
always; otherwise genrdn(0,100) must come out below it, a roll of 0 to
99, inferred).  In combat (DIR_AUTOUSE) an ability only works when an
Auto Use slot came before it and that slot's roll succeeded ('trig').
Used by hand, the list stops at the Auto Use slot, so the abilities
after it are the combat-only ones.  Returns 1 when an effect was
applied, or the result of the last cast.  'target' is a user number
passed as a long; only its low word is used for get_player(),
prf_prompt() and tell_user().
*/
char EXPORT
use_player_target(                 /* use an item on another player        */
struct item *itm,                  /*   the item being used                */
int unum,                          /*   user number of the user            */
long target,                       /*   user number of the target          */
int dir)                           /*   DIR_AUTOUSE in combat, else cmd    */
{
     struct player *tplr;
     struct player *plr;
     struct spell *spl;
     char rc;
     int i;
     char trig;
     char stop;

     /* the target and the user (the user may be missing; see below)       */
     tplr=get_player((int)target);
     plr=get_player(unum);
     rc=0;
     trig=0;
     stop=0;
     if (itm == NULL || tplr == NULL) {
          return(0);
     }
     /* sysop debug trace                                                  */
     if (uflags[unum].debug) {
          prf("DBG: Using\r");
          tell_user(unum);
     }
     /* apply the item's abilities one slot at a time                      */
     for (i=0 ; i < NITEMABILS && !stop ; i++) {
          switch (itm->abilities[i]) {
          case ABL_AUTOUSE:
               /* roll the item's percent chance for automatic use         */
               if (itm->abilvals[i] == 0
                || genrdn(0,100) < itm->abilvals[i]) {
                    trig=1;
               }
               /* used by hand, the abilities after this one do not apply  */
               if (dir != DIR_AUTOUSE) {
                    stop=1;
               }
               break;
          case ABL_GENLIGHT:
               /* in combat only after a successful Auto Use roll          */
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               /* light around the target                                  */
               tplr->light+=itm->abilvals[i];
               rc=1;
               break;
          case ABL_GENLIGHTTIME:
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               /* ... for this many more ticks                             */
               tplr->lighttime+=itm->abilvals[i];
               rc=1;
               break;
          case ABL_ONETIMECAST:
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               /* cast the linked spell at the target player               */
               if (uflags[unum].debug) {
                    prf("DBG: About to check to cast\r");
                    tell_user(unum);
               }
               spl=alloc_get_spell_data(itm->abilvals[i]);
               if (spl == NULL) {
                    break;
               }
               /* a spell of no magery school works for anyone; others     */
               /* need a user who may cast them                            */
               if (spl->magery == MAGERY_NONE
                || (plr != NULL && user_can_use_spell(plr,spl))) {
                    if (uflags[unum].debug) {
                         prf("DBG: About to cast %s\r",spl->name);
                         tell_user(unum);
                    }
                    /* manual 1: cast from an item; flag 1: tell the       */
                    /* target and the room                                 */
                    rc=cast_user_target(spl,unum,target,1,1);
               }
               else {
                    /* not allowed: throw away any output                  */
                    clrprf();
               }
               /* the spell copy came from alloc_get_spell_data()          */
               free_spell_data(&spl);
               break;
          case ABL_HEAL:
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               /* heal the target, up to the maximum, and tell the target  */
               tplr->hp+=itm->abilvals[i];
               if (tplr->hp > tplr->maxhp) {
                    tplr->hp=tplr->maxhp;
               }
               prf("You receive %d hit points.\r",itm->abilvals[i]);
               prf_prompt((int)target);
               tell_user((int)target);
               rc=1;
               break;
          case ABL_HEALMANA:
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               /* restore the target's mana within 0..maximum              */
               tplr->mana+=itm->abilvals[i];
               if (tplr->mana < 0) {
                    tplr->mana=0;
               }
               if (tplr->mana > tplr->maxmana) {
                    tplr->mana=tplr->maxmana;
               }
               prf("You receive %d mana.\r",itm->abilvals[i]);
               prf_prompt((int)target);
               tell_user((int)target);
               rc=1;
               break;
          }
     }
     return(rc);
}

/*
Uses an item on an active monster (USE item ON monster, cmd_use, which
passes its command number as 'dir'), or applies an item's Auto Use
abilities to the monster hit in combat (attack_user_monster() passes
dir DIR_AUTOUSE).  Only One Time Cast does anything here: the user casts
the linked spell at the monster with cast_monster_target().  The other
abilities only print sysop debug lines.  Auto Use works as in
use_player_target().  Returns the result of the last cast, or 0.
*/
char EXPORT
use_monster_target(                /* use an item on a monster             */
struct item *itm,                  /*   the item being used                */
int unum,                          /*   user number of the user            */
long target,                       /*   active monster number              */
int dir)                           /*   DIR_AUTOUSE in combat, else cmd    */
{
     struct actmon *mon;
     struct spell *spl;
     char rc;
     int i;
     char stop;
     char trig;
     struct player *plr;

     /* (the original passes only the low word of the monster number)      */
     mon=get_monster_data((unsigned)target);
     rc=0;
     stop=0;
     trig=0;
     if (mon == NULL || itm == NULL) {
          return(0);
     }
     /* apply the item's abilities one slot at a time                      */
     for (i=0 ; i < NITEMABILS && !stop ; i++) {
          /* skip empty slots                                              */
          if (itm->abilities[i] == 0) {
               continue;
          }
          /* sysop debug trace: the ability, whether the Auto Use roll     */
          /* succeeded ("FAA") and whether the list has been stopped       */
          /* (the second test repeats the skip above and is always true)   */
          if (uflags[unum].debug && itm->abilities[i] != 0) {
               prf("DBG: Ability: %d (%s,%s)\r",itm->abilities[i],
                   trig ? "FAA" : "",stop ? "finished" : "");
               tell_user(unum);
          }
          switch (itm->abilities[i]) {
          case ABL_AUTOUSE:
               /* roll the item's percent chance for automatic use         */
               if (itm->abilvals[i] == 0
                || genrdn(0,100) < itm->abilvals[i]) {
                    trig=1;
               }
               /* used by hand, the abilities after this one do not apply  */
               if (dir != DIR_AUTOUSE) {
                    stop=1;
               }
               break;
          case ABL_ONETIMECAST:
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               /* cast the linked spell at the monster                     */
               spl=alloc_get_spell_data(itm->abilvals[i]);
               /* (sic) spl is read without the NULL check the other       */
               /* functions make                                           */
               if (spl->number != 0) {
                    /* (number 0 means no such spell, inferred) the user   */
                    /* must be allowed to cast it                          */
                    plr=get_player(unum);
                    if (plr != NULL && user_can_use_spell(plr,spl)) {
                         if (uflags[unum].debug) {
                              prf("DEBUG : CASTING %d.\r",spl->number);
                              tell_user(unum);
                         }
                         /* manual 1: cast from an item                    */
                         rc=cast_monster_target(spl,unum,target,1);
                         if (!rc && uflags[unum].debug) {
                              prf("DEBUG : SPELL FAILED\r");
                              tell_user(unum);
                         }
                    }
                    else if (uflags[unum].debug) {
                         prf("You cannot use spell %d.\r",spl->number);
                         tell_user(unum);
                    }
               }
               free_spell_data(&spl);
               break;
          case 0:
               /* (never reached: empty slots were skipped above)          */
               if (uflags[unum].debug) {
                    prf("NOT AN ABILITY.\r");
                    tell_user(unum);
               }
               break;
          default:
               /* any other ability does nothing to a monster              */
               if (dir == DIR_AUTOUSE && !trig) {
                    break;
               }
               if (uflags[unum].debug) {
                    prf("USE MONSTER TARGET DEFAULT.\r");
                    tell_user(unum);
               }
               break;
          }
     }
     return(rc);
}

/*
Uses an item on another item (USE item ON item, cmd_use).  Only One Time
Cast does anything: the user casts the linked spell at the target item
with cast_item_target(), if the user may cast it.  Returns the result of
the last cast, or 0.
*/
char EXPORT
use_item_target(                   /* use an item on another item          */
struct item *itm,                  /*   the item being used                */
int unum,                          /*   user number of the user            */
long target,                       /*   item number of the target item     */
int dir)                           /*   (not used)                         */
{
     struct item *titm;
     struct spell *spl;
     char rc;
     int i;
     struct player *plr;

     /* the target item (only the low word of its number is passed)        */
     titm=get_item_data((unsigned)target);
     rc=0;
     if (itm == NULL || titm == NULL) {
          return(0);
     }
     /* look at every ability slot; there is no Auto Use handling here     */
     for (i=0 ; i < NITEMABILS ; i++) {
          switch (itm->abilities[i]) {
#ifdef GCWINNT
          
#else
          case 0:
               /* empty slot                                               */
               break;
#endif
          case ABL_ONETIMECAST:
               /* cast the linked spell at the target item                 */
               spl=alloc_get_spell_data(itm->abilvals[i]);
               if (spl == NULL) {
                    break;
               }
               /* the user must be allowed to cast it                      */
               plr=get_player(unum);
               if (plr != NULL && user_can_use_spell(plr,spl)) {
                    /* manual 1: cast from an item                         */
                    rc=cast_item_target(spl,unum,target,1);
               }
               else {
                    /* not allowed: throw away any output                  */
                    clrprf();
               }
               /* the spell copy came from alloc_get_spell_data()          */
               free_spell_data(&spl);
#ifdef GCWINNT
                              break;
                         case 0:
                              break;
                         }
#else
               break;
          }
#endif
     }
     return(rc);
}

/*
Uses an item on a spell (USE item ON spell, cmd_use).  Nothing is
implemented: the function looks the spell up, checks the pointers and
always returns 0.
*/
char EXPORT
use_spell_target(                  /* use an item on a spell (no effect)   */
struct item *itm,                  /*   the item being used                */
int unum,                          /*   user number (not used)             */
long target,                       /*   spell number                       */
int dir)                           /*   (not used)                         */
{
     struct spell *spl;
     char rc;

     /* look the spell up (only the low word of 'target' is passed)        */
     spl=get_spell_data((unsigned)target);
     rc=0;
     if (itm == NULL || spl == NULL) {
          return(rc);
     }
     /* (nothing is done with the spell)                                   */
     return(rc);
}

/*
Adds the abilities an item grants while it is worn or wielded: Alter HP
raises the maximum and current hit points, and Give Spell puts the spell
into the spellbook (for as long as the item is worn, inferred from the
way unequip_apply_item_abilities() takes it out again).  Called when
armour is put on, by wear_armour() (LJNUTIL), and when a weapon is
readied, by ready_weapon() (LJNSUPP).  Other abilities are not touched
here.  Does nothing when the player or the item is missing.
*/
void EXPORT
equip_apply_item_abilities(        /* apply a worn item's abilities        */
int unum,                          /*   user number of the player          */
struct player *plr,                /*   the player's character             */
struct item *itm)                  /*   the item put on                    */
{
     int i;

     if (plr != NULL && itm != NULL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               switch (itm->abilities[i]) {
               case ABL_GIVESPELL:
                    /* the player knows the spell while wearing the item   */
                    add_spell_to_spellbook(unum,itm->abilvals[i]);
                    break;
               case ABL_ALTERHP:
                    /* more (or fewer) hit points while it is worn         */
                    plr->maxhp+=itm->abilvals[i];
                    plr->hp+=itm->abilvals[i];
                    break;
               }
          }
     }
}

/*
Takes away the abilities equip_apply_item_abilities() added when an item
stops being worn or wielded: Alter HP is subtracted from the maximum and
current hit points, and a Give Spell spell is removed from the
spellbook.  Called when armour or a weapon is taken off, dropped, used
up or lost (the inventory routines of LJNUTIL, ready_weapon(),
check_kill_user(), commit_suicide()), when a spell strips it
(cast_user_target()), by the background item check, the database
cross-check and the sysop command.  Does nothing when the player or
the item is missing.
*/
void EXPORT
unequip_apply_item_abilities(      /* remove a worn item's abilities       */
int unum,                          /*   user number (not used)             */
struct player *plr,                /*   the player's character             */
struct item *itm)                  /*   the item taken off                 */
{
     int i;

     if (plr != NULL && itm != NULL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               switch (itm->abilities[i]) {
               case ABL_GIVESPELL:
                    /* forget the spell the item taught                    */
                    purge_spell_from_spellbook(plr,itm->abilvals[i]);
                    break;
               case ABL_ALTERHP:
                    /* take back the hit points the item added             */
                    plr->maxhp-=itm->abilvals[i];
                    plr->hp-=itm->abilvals[i];
                    break;
               }
          }
     }
}

/*
The limited-item ownership file (WCCITOWN, itownbb) holds one record for
every copy of a limited item in the game (an item whose 'limit' is not
0), saying who holds it.  This function deletes the record of a copy a
player held when the player no longer has it.  It is called by the
inventory routines of LJNUTIL (add_item_to_inventory(),
remove_item_from_inventory(), deduct_item_charge(), check_kill_user()),
commit_suicide(), the background character update, the database
cross-check (xref_users_items_polling_routine()) and the sysop command.

The file is scanned from the first record, at most MAXOWNSCAN records,
for the first record of this item owned by this player (OWN_USER and the
user-id).  Then the item's count of copies in play goes down by one; a
count already at 0 is reported as an internal error.  (sic) The count
goes down, and the log line is written, whether or not a record was
found.  Returns 0 for missing arguments, otherwise 1 (also when the item
is not limited and nothing was done).
*/
char EXPORT
remove_logical_from_user(          /* a player no longer holds an item     */
struct item *itm,                  /*   the limited item                   */
char *userid)                      /*   user-id of the player who held it  */
{
     struct itemown *own=&itownrec;
     char found=0;
     int cnt=0;
#ifndef GCWINNT

#endif
     /* ('own' always points at itownrec, so that test never fails)        */
     if (itm == NULL || userid == NULL || own == NULL) {
          return(0);
     }
     /* only limited items have ownership records                          */
#ifdef GCWINNT
     if (itm->limit == 0) {
          return(1);
     }
     dfaSetBlk(itownbb);
     /* step through the file from its first record, deleting the     */
     /* first record of this item held by this player                 */
     if (dfaStepLO(own)) {
          do {
               cnt++;
               if (own->itemnum == itm->number
                && own->owntype == OWN_USER
                && sameas(own->userid,userid)) {
                    dfaDelete();
                    found=1;
               }
          } while (!found && cnt < MAXOWNSCAN && dfaStepNX(own));
     }
     dfaRstBlk();
     /* TRACK_LIMITED: note it in the activity log                    */
     if (tracklim) {
          MMLog("Item %s removed from user %s\r\n",itm->name,userid);
     }
     /* one copy fewer in play (the item record is saved later, as    */
     /* its cache slot is marked modified)                            */
     itm->dirty=1;
     if (itm->active > 0) {
          itm->active--;
     }
     else {
          internal_error(spr("remlogicaluseritem? %s",itm->name),-1);
#else
     if (itm->limit != 0) {
          setbtv(itownbb);
          /* step through the file from its first record, deleting the     */
          /* first record of this item held by this player                 */
          if (slobtvl(own,0)) {
               do {
                    cnt++;
                    if (own->itemnum == itm->number
                     && own->owntype == OWN_USER
                     && sameas(own->userid,userid)) {
                         delbtv();
                         found=1;
                    }
               } while (!found && cnt < MAXOWNSCAN && snxbtvl(own,0));
          }
          rstbtv();
          /* TRACK_LIMITED: note it in the activity log                    */
          if (tracklim) {
               mmlog("Item %s removed from user %s\r\n",itm->name,userid);
          }
          /* one copy fewer in play (the item record is saved later, as    */
          /* its cache slot is marked modified)                            */
          itm->dirty=1;
          if (itm->active > 0) {
               itm->active--;
          }
          else {
               internal_error(spr("remlogicaluseritem? %s",itm->name),-1);
          }
#endif
     }
     return(1);
}

/*
Deletes the ownership record of a copy of a limited item that lay in a
room, and lowers the item's count of copies in play, as
remove_logical_from_user() does for players (including the count going
down whether or not a record was found).  It is called when an item
leaves a room or is destroyed there: by buy_item(), add_item_to_room()
and remove_item_from_room() (LJNUTIL) and move_room_contents() and
erase_item_from_room() (LJNSUPP).  The scan matches the item number,
OWN_ROOM, the map and the room.  Returns 0 when the item is missing,
otherwise 1 (also when the item is not limited and nothing was done).
*/
char EXPORT
remove_logical_from_room(          /* a room no longer holds an item       */
struct item *itm,                  /*   the limited item                   */
long map,                          /*   map number of the room             */
long room)                         /*   room number                        */
{
     struct itemown *own=&itownrec;
     char rc;
     char found=0;
     int cnt=0;

     if (itm == NULL) {
          return(0);
     }
     /* only limited items have ownership records                          */
     if (itm->limit == 0) {
          return(1);
     }
#ifdef GCWINNT
     dfaSetBlk(itownbb);
#else
     setbtv(itownbb);
#endif
     /* step through the file from its first record, at most MAXOWNSCAN    */
     /* records, deleting the first record that matches                    */
#ifdef GCWINNT
     if (dfaStepLO(own)) {
#else
     if (slobtvl(own,0)) {
#endif
          do {
               cnt++;
               if (own->itemnum == itm->number
                && own->owntype == OWN_ROOM
                && own->mapnum == map
                && own->roomnum == room) {
#ifdef GCWINNT
                    dfaDelete();
#else
                    delbtv();
#endif
                    found=1;
               }
#ifdef GCWINNT
          } while (!found && cnt < MAXOWNSCAN && dfaStepNX(own));
#else
          } while (!found && cnt < MAXOWNSCAN && snxbtvl(own,0));
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /* one copy fewer in play; a count already at 0 is an internal error  */
     itm->dirty=1;
     if (itm->active > 0) {
          itm->active--;
     }
     else {
          internal_error(spr("remlogicalroomitem? %s",itm->name),-1);
     }
     rc=1;
     /* TRACK_LIMITED: note it in the activity log                         */
     if (tracklim) {
#ifdef GCWINNT
          MMLog("Item %s removed from room %lu map %lu\r\n",itm->name,room,
                map);
#else
          mmlog("Item %s removed from room %lu map %lu\r\n",itm->name,room,
                map);
#endif
     }
     return(rc);
}

/*
Deletes the ownership record of a copy of a limited item an active
monster carried, when the monster is killed (check_kill_monster()), and
lowers the item's count of copies in play, as remove_logical_from_user()
does for players.  The scan matches the item number, OWN_MONSTER and the
active monster's number.  Returns 0 when the item is missing, otherwise
1 (also when the item is not limited and nothing was done).
*/
char EXPORT
remove_logical_from_monster(       /* a monster no longer holds an item    */
struct item *itm,                  /*   the limited item                   */
long actnum)                       /*   active monster number              */
{
     struct itemown *own=&itownrec;
     char rc;
     char found=0;
     int cnt=0;

     if (itm == NULL) {
          return(0);
     }
     /* only limited items have ownership records                          */
     if (itm->limit == 0) {
          return(1);
     }
#ifdef GCWINNT
     dfaSetBlk(itownbb);
#else
     setbtv(itownbb);
#endif
     /* step through the file from its first record, at most MAXOWNSCAN    */
     /* records, deleting the first record that matches                    */
#ifdef GCWINNT
     if (dfaStepLO(own)) {
#else
     if (slobtvl(own,0)) {
#endif
          do {
               cnt++;
               if (own->itemnum == itm->number
                && own->owntype == OWN_MONSTER
                && own->monnum == actnum) {
#ifdef GCWINNT
                    dfaDelete();
#else
                    delbtv();
#endif
                    found=1;
               }
#ifdef GCWINNT
          } while (!found && cnt < MAXOWNSCAN && dfaStepNX(own));
#else
          } while (!found && cnt < MAXOWNSCAN && snxbtvl(own,0));
#endif
     }
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     /* one copy fewer in play; a count already at 0 is an internal error  */
     itm->dirty=1;
     if (itm->active > 0) {
          itm->active--;
     }
     else {
          internal_error(spr("remlogicalmonsteritem? %s",itm->name),-1);
     }
     rc=1;
     /* TRACK_LIMITED: note it in the activity log.  (sic) %d is given a   */
     /* long, so only the low word of the monster number is printed; the   */
     /* high word is left unused on the argument list                      */
     if (tracklim) {
#ifdef GCWINNT
          MMLog("Item %s removed from monster %d\r\n",itm->name,actnum);
#else
          mmlog("Item %s removed from monster %d\r\n",itm->name,actnum);
#endif
     }
     return(rc);
}

/*
Records that a player now holds a copy of a limited item: a new
ownership record (OWN_USER and the user-id) is added to WCCITOWN with the
next free record id (one more than the last record's, 1 for an empty
file), and the item's count of copies in play goes up by one.  Nothing is
recorded when all allowed copies are already in play.  Called by
add_item_to_inventory() (LJNUTIL).  The record is built in the buffer
itownrec.  Returns 0 for missing arguments, 1 when the item is not
limited or the record was added, and 0 when the limit was reached (the
caller must then not give the item out).
*/
char EXPORT
add_logical_to_user(               /* a player now holds an item           */
struct item *itm,                  /*   the limited item                   */
char *userid)                      /*   user-id of the player              */
{
     struct itemown *own=&itownrec;
     char rc=0;
     long id;

     if (itm == NULL || userid == NULL) {
          return(0);
     }
     /* only limited items have ownership records                          */
     if (itm->limit == 0) {
          return(1);
     }
     /* record the copy only while fewer than 'limit' are in play          */
     if (itm->active < itm->limit) {
#ifdef GCWINNT
          dfaSetBlk(itownbb);
#else
          setbtv(itownbb);
#endif
          /* the new record's id follows the last record's                 */
#ifdef GCWINNT
          if (dfaAcqHI(own,0)) {
#else
          if (ahibtvl(own,0,0)) {
#endif
               id=own->id+1;
          }
          else {
               id=1L;
          }
          /* build the new record and insert it                            */
          setmem(own,sizeof(struct itemown),0);
          own->id=id;
          own->itemnum=itm->number;
          own->owntype=OWN_USER;
          strcpy(own->userid,userid);
#ifdef GCWINNT
          dfaInsertDup(own);
          dfaRstBlk();
#else
          dinsbtv(own);
          rstbtv();
#endif
          /* one more copy in play                                         */
          itm->dirty=1;
          itm->active++;
          rc=1;
          /* TRACK_LIMITED: note it in the activity log                    */
          if (tracklim) {
#ifdef GCWINNT
               MMLog("Item %s added to user %s\r\n",itm->name,userid);
#else
               mmlog("Item %s added to user %s\r\n",itm->name,userid);
#endif
          }
     }
     return(rc);
}

/*
Records that a room now holds a copy of a limited item, just as
add_logical_to_user() does for players (the record is OWN_ROOM with the
map and room numbers).  Called by buy_item(), sell_item() and
add_item_to_room() (LJNUTIL).  Returns 0 when the item is missing, 1 when
the item is not limited or the record was added, and 0 when all allowed
copies are already in play (the caller must then not put the item there).
*/
char EXPORT
add_logical_to_room(               /* a room now holds an item             */
struct item *itm,                  /*   the limited item                   */
long map,                          /*   map number of the room             */
long room)                         /*   room number                        */
{
     struct itemown *own=&itownrec;
     char rc=0;
     long id;

     /* (sic) tests 'own', which is never NULL, where add_logical_to_user  */
     /* tests its user-id argument                                         */
     if (itm == NULL || own == NULL) {
          return(0);
     }
     /* only limited items have ownership records                          */
     if (itm->limit == 0) {
          return(1);
     }
     /* record the copy only while fewer than 'limit' are in play          */
     if (itm->active < itm->limit) {
#ifdef GCWINNT
          dfaSetBlk(itownbb);
#else
          setbtv(itownbb);
#endif
          /* the new record's id follows the last record's                 */
#ifdef GCWINNT
          if (dfaAcqHI(own,0)) {
#else
          if (ahibtvl(own,0,0)) {
#endif
               id=own->id+1;
          }
          else {
               id=1L;
          }
          /* build the new record and insert it                            */
          setmem(own,sizeof(struct itemown),0);
          own->id=id;
          own->itemnum=itm->number;
          own->owntype=OWN_ROOM;
          own->mapnum=map;
          own->roomnum=room;
#ifdef GCWINNT
          dfaInsertDup(own);
          dfaRstBlk();
#else
          dinsbtv(own);
          rstbtv();
#endif
          /* one more copy in play                                         */
          itm->dirty=1;
          itm->active++;
          rc=1;
          /* TRACK_LIMITED: note it in the activity log                    */
          if (tracklim) {
#ifdef GCWINNT
               MMLog("Item %s added to room %lu map %lu\r\n",itm->name,room,
                     map);
#else
               mmlog("Item %s added to room %lu map %lu\r\n",itm->name,room,
                     map);
#endif
          }
     }
     return(rc);
}

/*
Records that an active monster now carries a copy of a limited item, just
as add_logical_to_user() and add_logical_to_room() do for a player and a
room (the record is OWN_MONSTER with the active monster's number).
Called by generate_monster() (LJNMONST) when a newly spawned monster is
given an item.  Returns 0 when the item is missing, 1 when the item is
not limited or the record was added, and 0 when all allowed copies are
already in play (the caller must then not give the item out).
*/
char EXPORT
add_logical_to_monster(            /* record a limited item on a monster   */
struct item *itm,                  /*   the item (cached copy)             */
long actnum)                       /*   active monster number              */
{
     struct itemown *own=&itownrec;
     char rc=0;
     long id;

     /* ('own' always points at itownrec, so that test never fails)        */
     if (itm == NULL || own == NULL) {
          return(0);
     }
     /* only limited items have ownership records                          */
     if (itm->limit == 0) {
          return(1);
     }
     /* record the copy only while fewer than 'limit' are in play          */
     if (itm->active < itm->limit) {
#ifdef GCWINNT
          dfaSetBlk(itownbb);
#else
          setbtv(itownbb);
#endif
          /* the new record's id follows the last record's                 */
#ifdef GCWINNT
          if (dfaAcqHI(own,0)) {
#else
          if (ahibtvl(own,0,0)) {
#endif
               id=own->id+1;
          }
          else {
               id=1L;
          }
          /* build the new record and insert it                            */
          setmem(own,sizeof(struct itemown),0);
          own->id=id;
          own->itemnum=itm->number;
          own->owntype=OWN_MONSTER;
          own->monnum=actnum;
#ifdef GCWINNT
          dfaInsertDup(own);
          dfaRstBlk();
#else
          dinsbtv(own);
          rstbtv();
#endif
          /* one more copy in play                                         */
          itm->dirty=1;
          itm->active++;
          rc=1;
          /* TRACK_LIMITED: note it in the activity log.  (sic) %d is     */
          /* given a long, so only the low word of the monster number is  */
          /* printed; the high word is left unused on the argument list   */
          if (tracklim) {
#ifdef GCWINNT
               MMLog("Item %s added to monster %d\r\n",itm->name,actnum);
#else
               mmlog("Item %s added to monster %d\r\n",itm->name,actnum);
#endif
          }
     }
     return(rc);
}

/*
An empty function with no callers (push si; push di; pop di; pop si;
retf at 14:1894), the last function of this file.  It loads no data
segment and does nothing.  Its original purpose is unknown; it may be a
routine whose body was removed (inferred).
*/
STATIC void
unused_use_stub(void)              /* empty, never called                  */
{
}
