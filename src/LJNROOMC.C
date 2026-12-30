/***************************************************************************
 *                                                                         *
 *   LJNROOMC.C                                                            *
 *                                                                         *
 *   Spells cast by a room.  A room record can name a spell that the room  *
 *   itself casts (its "room spell", cast on everyone in the room at each  *
 *   medium update and on players who walk in, and its "pick trap" spell,  *
 *   cast on a player whose pick-lock attempt fails).  There is no caster  *
 *   behind such a spell, so the ordinary casting code (LJNSPELL.C) can    *
 *   not be used: room_cast_on_user() and room_cast_on_monster() walk the  *
 *   spell's ten effect slots themselves and apply each one directly to    *
 *   the player or monster, describing the result as coming from "The      *
 *   room".  Teleport effects are collected while the slots are applied    *
 *   and carried out once, after the last slot.                            *
 *                                                                         *
 ***************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

/* per-effect helpers of room_cast_on_user() */
STATIC void tell_room_cast_message(char *fmt,int unum,struct spell *spl,
                                   int amount);
STATIC void apply_room_spell_effect(int unum,struct player *plr,
                                    struct spell *spl,int idx,int amount);

/*
The three variables below carry state from one effect slot of a room
spell to the next while room_cast_on_user() or room_cast_on_monster()
walks the slots.  Only this file uses them.  The original gave them no
initial values: the nine bytes they occupy (ds79:0000-0008) start out as
zero, and the text strings of the file follow directly after them.
*/

#ifdef GCWINNT
static long teleroom=0;            /* "Teleport Room" target room number   */
static long telemap=0;             /* "Teleport Map" target map number     */
static char spelladded=0;          /* lasting effect already added (1)     */
#else
static long teleroom;              /* "Teleport Room" target room number   */
static long telemap;               /* "Teleport Map" target map number     */
static char spelladded;            /* lasting effect already added (1)     */
#endif

/*
teleroom and telemap hold the destination of a "Teleport Room" and a
"Teleport Map" effect.  Both are cleared at the start of each
room_cast_on_user().  The ABL_TELEPORTROOM and ABL_TELEPORTMAP cases of
apply_room_spell_effect() store the slot's amount in them, and after the
last slot room_cast_on_user() moves the player to that room and map, but
only when both are non-zero and is_addon_activated(telemap) is true; a map
number is evidently also the number of the add-on that supplies the map
*(inferred)*.  room_cast_on_monster() never uses them.

spelladded is a flag with the meaning "the spell is already in the target's
list of spells in effect".  It is cleared at the start of each
room_cast_on_user().  The effect cases of apply_room_spell_effect() add the
spell to the player's list (add_cast_spell_to_user()) only while it is 0,
and set it to 1 once that has succeeded or when it was already 1 (a case
that tests the result of the add leaves the flag at 0 when the add failed
and skips its effect).  A spell with several lasting effect slots is
therefore added only once per cast.

room_cast_on_monster() tests and sets spelladded the same way (with
add_cast_spell_to_monster()) but never clears it (sic).  A monster cast
therefore sees whatever the last room_cast_on_user() (or an earlier monster
cast) left in it: once it is 1, a room spell adds no lasting effect to
monsters until the next player cast resets it.
*/

/*
Shows a player what a room spell has just done to him.  The effect code
below (apply_room_spell_effect) calls it after an effect slot that
changed something, with the text to show: the target line of the spell's
own WCCMSG message, or a built-in fallback.  The text is a printf format.
For a spell marked SPF_ALTMSG ("alternate messaging") it is given only
the effect's amount; for any other spell it is given the caster's name,
the spell name and the amount, and the caster is always "The room".
A spell with a "Descriptive Message" ability names a second WCCMSG
message; its third line is shown after the effect text.  The output is
coloured by spell type and ends with the player's prompt.

Quirk (sic): the built-in fallback "%s cast %s on you for %d damage."
expects three arguments, so for an SPF_ALTMSG spell without a WCCMSG
message prf() would be given only the amount for it.  Only the sysop's
spell data can lead there.
*/
STATIC void
tell_room_cast_message(            /* show a room spell's effect to a user */
char *fmt,                         /*   effect text (printf format)        */
int unum,                          /*   user the spell was cast on         */
struct spell *spl,                 /*   the spell                          */
int amount)                        /*   effect amount, for the %d          */
{
     struct mudmsg *msg=NULL;
     long msgnum;
     struct player *plr;
     char buf[80];

     /* nothing to show without both the spell and the player */
     plr=get_player(unum);
     if (spl == NULL) {
          return;
     }
     if (plr == NULL) {
          return;
     }

     /* a "Descriptive Message" ability names an extra WCCMSG message   */
     msgnum=get_spell_ability_value(ABL_DESCMSG,0,spl);
     if (msgnum != 0L) {
          msg=get_message_data(msgnum);
     }
     if (spl->flags&SPF_ALTMSG) {
          /*
          Alternate messaging: clear the line, pick the colour of the
          spell's type from the player's palette, and show the text with
          the amount as its only argument.
          */
          prf(ANSI_CLRLINE);
          if (spl->type == SPT_GENERAL) {
               prf(clrtbl[COL_SPELLGEN][plr->palette]);
          }
          else {
               prf(clrtbl[COL_SPELLOTH][plr->palette]);
          }
          if (fmt != NULL && *fmt != '\0') {
               /* add a line end, then fill in the amount */
               sprintf(buf,"%s\r",fmt);
               prf(buf,amount);
          }
          /* the descriptive message's third line, if it has one */
          if (msg != NULL && msg->msgs[2][0] != '\0') {
               prf("%s\r",msg->msgs[2]);
          }
     }
     else {
          /*
          Ordinary messaging: the same, but the text reads "<caster>
          cast <spell> ... <amount>", and a room has no name of its own.
          */
          prf(ANSI_CLRLINE);
          if (spl->type == SPT_GENERAL) {
               prf(clrtbl[COL_SPELLGEN][plr->palette]);
          }
          else {
               prf(clrtbl[COL_SPELLOTH][plr->palette]);
          }
          if (fmt != NULL && *fmt != '\0') {
               /* add a line end, then fill in caster, spell and amount */
               sprintf(buf,"%s\r",fmt);
               prf(buf,"The room",spl->name,amount);
          }
          /* the descriptive message's third line, if it has one */
          if (msg != NULL && msg->msgs[2][0] != '\0') {
               prf("%s\r",msg->msgs[2]);
          }
     }

     /* end with the player's prompt and send it all */
     prf_prompt(unum);
     tell_user(unum);
}

/*
Applies one effect slot of a room spell to a player.  room_cast_on_user()
calls it once for each of the spell's ten ability slots that is in use,
with the slot's index and the amount for it (the slot's own value, or
the strength rolled for the whole cast).

The ability number of the slot decides what happens:
  * Immediate effects (damage, healing, energy, hunger, thirst, poison,
    curing, summoning, dispelling, freeing, removing cursed armour) are
    carried out at once, most of them only when the spell has no
    duration.  They work only for spells whose target type can name a
    single player: "Single", "Self or Single", "Any" and "Monster or
    Single" (not "Self"; "Remove Curse" is the exception, see there).
    For several of them a spell WITH a duration marks the cast as a
    lasting one instead (local "lasting").
  * Lasting stat changes ("Alter HP", "Alter Intellect" ... "Alter
    Charm") work only for spells with a duration: the spell goes into
    the player's list of spells in effect (add_cast_spell_to_user())
    and the stat is changed.  These also work for "Self" spells.
  * "Teleport Room" and "Teleport Map" only note the destination in
    teleroom/telemap; room_cast_on_user() moves the player at the end.
  * Text blocks, "Scatter items" and "Clear Item" act on the room.
  * Any ability that is not listed makes the cast a lasting one when
    the spell has a duration.  A list of abilities that mean nothing to
    a player hit by a room spell is ignored.
Afterwards the player is told what happened (tell_room_cast_message()),
using the target line of the spell's WCCMSG message or a built-in text.

spelladded (a file variable, cleared by room_cast_on_user() at the start
of each cast) makes sure the spell enters the player's list of spells in
effect only once per cast, however many lasting slots it has.

Several effects call functions that can reload the spell cache, which
may move the spell record; the record is then fetched again by number
(spellnum) and the parameter spl is simply reassigned.

Nothing is returned.  The player's record, the room and the file variables
teleroom, telemap and spelladded can change, and the player is sent text.
*/
STATIC void
apply_room_spell_effect(           /* apply one effect slot to a player    */
int unum,                          /*   user the spell is cast on          */
struct player *plr,                /*   that user's character              */
struct spell *spl,                 /*   the spell (may be fetched again)   */
int idx,                           /*   effect slot, 0 to NRECABILS-1      */
int amount)                        /*   effect amount                      */
{
#ifdef GCWINNT
     USHORT spellnum;
#else
     int spellnum;
#endif
     char lasting;
     char changed;
     struct mudmsg *msg;
     struct spell *tspl;
     char alive;

     /* remember the spell by number, to fetch it again after calls   */
     spellnum=spl->number;
     lasting=0;                    /* set: add the spell as a lasting one  */
     changed=0;                    /* set: an immediate effect took place  */
     msg=NULL;

     /*
     Was the player still standing (above 0 hit points) before this
     slot?  Damage only knocks him out if it takes him from standing to
     0 or below, not when he was down already.
     */
     alive=(plr->hp > 0) ? 1 : 0;

     /* the spell's WCCMSG texts (cast messages), if it has any */
     if (spl->msgnum != 0L) {
          msg=get_message_data(spl->msgnum);
     }

     /* what this slot does depends on its ability number */
     switch (spl->abilities[idx]) {
     default:
          /* any other ability: a lasting spell if it has a duration    */
          if (spl->duration != 0) {
               lasting=1;
          }
          break;
     case ABL_TEXTBLOCK:
          /* "Trigger Text Block": run that WCCTEXT block for the user  */
#ifdef GCWINNT
          perform_text_block_as_special_command(unum,(long)amount);
#else
          perform_text_block_as_special_co(unum,(long)amount);
#endif
          break;
     case ABL_SCATTER:
          /* "Scatter items": move the room's items to room "amount"    */
          move_room_contents(plr->room,plr->map,(long)amount);
          break;
     case ABL_CLEARITEM:
          /* "Clear Item": remove item number "amount" from the room    */
          erase_item_from_room(plr->room,plr->map,(long)amount);
          break;
     case ABL_TELEPORTROOM:
          /* "Teleport Room": note the room; the move comes at the end  */
          teleroom=amount;
          break;
     case ABL_TELEPORTMAP:
          /* "Teleport Map": note the map; the move comes at the end    */
          telemap=amount;
          break;
     case ABL_SHATTER:
          /*
          "Shatter": breaks the weapon the player wields when the amount
          is above the weapon's "Quality".  This happens whatever the
          spell's target type and duration.
          */
          if (plr->weapon != 0L) {
               struct item *itm;
               int quality;
               int charges;

               itm=get_item_data(plr->weapon);
               if (itm != NULL) {
                    quality=get_item_ability_value(ABL_QUALITY,0L,itm);
                    if (amount > quality) {
                         /* unwield it: its abilities stop applying     */
                         unequip_apply_item_abilities(unum,plr,itm);
                         plr->weapon=0L;

                         /* destroy it; tell the player if it was there */
                         if (remove_item_from_inventory(unum,itm->number,
                                                        &charges,NULL)) {
                              prf("Your %s has been shattered!\r",itm->name);
                              prf_prompt(unum);
                              tell_user(unum);
                         }

                         /* work out the derived stats again (mode 2)   */
                         calculate_secondary_stats(unum,2);
                    }
               }
          }
          break;
     case ABL_REMOVECURSE:
          /*
          "Remove Curse": takes off every cursed item the player wears,
          by force, so the curse cannot stop it.  Only for spells
          without a duration whose target type is "Self", "Self or
          Single" or "Any".
          */
          switch (spl->target) {
          default:
               /* other single targets: no effect                       */
               break;
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
               if (spl->duration == 0) {
                    int i;
                    struct item *itm;

                    changed=1;

                    /* look at each worn-item slot for a cursed item    */
                    for (i=0 ; i < NWORN ; i++) {
                         if (plr->worn[i] != 0L) {
                              itm=get_item_data(plr->worn[i]);
                              if (itm != NULL
                               && item_has_ability(ABL_CURSED,0L,itm)) {
                                   /* 1: remove it even though cursed   */
                                   remove_armour(unum,itm->name,1);
                              }
                         }
                    }
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_FREEDOM:
          /*
          "Freedom": ends each spell in effect on the player that holds
          or paralyses him (one with a "Hold person" or "Paralyze"
          ability).  Slots whose spell record can no longer be found
          are simply cleared.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    int i;
                    int j;
                    char done;
#ifdef GCWINNT
                    SHORT val;       
#else
                    register int val;
#endif

                    changed=1;
                    spellnum=spl->number;

                    /* each of the player's spells in effect            */
                    for (i=0 ; i < NSPELLCAST ; i++) {
                         if (plr->spells[i] != 0) {
                              tspl=get_spell_data(plr->spells[i]);
                              if (tspl != NULL) {
                                   /* look for a holding ability in it  */
                                   done=0;
                                   for (j=0 ; !done && j < NRECABILS ; j++) {
                                        switch (tspl->abilities[j]) {
                                        case ABL_HOLDPERSON:
                                        case ABL_PARALYZE:
                                             /*
                                             Free the slot, then let the
                                             spell end properly (its
                                             ending message and effects,
                                             with the value it had).
                                             */
                                             val=plr->spellvals[i];
                                             plr->spells[i]=0;
                                             plr->spellvals[i]=0;
                                             plr->spellrnds[i]=0;
#ifdef GCWINNT
                                             perform_spell_termination_player_upkeep(
                                                  unum,plr,tspl,val,1);
#else
                                             perform_spell_termination_player(
                                                  unum,plr,tspl,val,1);
#endif
                                             done=1;
                                             break;
                                        }
                                   }
                              }
                              else {
                                   /* unknown spell: just clear the slot */
                                   plr->spells[i]=0;
                                   plr->spellvals[i]=0;
                                   plr->spellrnds[i]=0;
                              }
                         }
                    }

                    /* the lookups above may have moved the spell       */
                    spl=get_spell_data(spellnum);
               }
               break;
          }
          break;
     case ABL_DISPELMAGIC:
          /*
          "Dispell magic": ends spells in effect on the player.  An
          amount of -1 ends all of them; any other amount is an ability
          number, and only the spells that have that ability end.
          Slots whose spell record can no longer be found are cleared.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    int i;
#ifdef GCWINNT
                    SHORT val;       
#else
                    register int val;
#endif

                    changed=1;
                    spellnum=spl->number;

                    /* each of the player's spells in effect            */
                    for (i=0 ; i < NSPELLCAST ; i++) {
                         if (plr->spells[i] != 0) {
                              tspl=get_spell_data(plr->spells[i]);
                              if (tspl != NULL) {
                                   if (amount == -1
                                    || spell_has_ability(amount,0,tspl)) {
                                        /* free the slot, end the spell */
                                        val=plr->spellvals[i];
                                        plr->spells[i]=0;
                                        plr->spellvals[i]=0;
                                        plr->spellrnds[i]=0;
#ifdef GCWINNT
                                        perform_spell_termination_player_upkeep(unum,
                                             plr,tspl,val,1);
#else
                                        perform_spell_termination_player(unum,
                                             plr,tspl,val,1);
#endif
                                   }
                              }
                              else {
                                   /* unknown spell: just clear the slot */
                                   plr->spells[i]=0;
                                   plr->spellvals[i]=0;
                                   plr->spellrnds[i]=0;
                              }
                         }
                    }

                    /* the lookups above may have moved the spell       */
                    spl=get_spell_data(spellnum);
               }
               break;
          }
          break;
     case ABL_DAMAGENOARMOUR:
          /*
          "Inflict Damage Ignoring Armour": takes the amount off the
          player's hit points and knocks him out if that drops him.  A
          spell with a duration is a lasting one instead.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    plr->hp-=amount;
                    changed=1;
                    if (plr->hp <= 0 && alive) {
                         /* -1: no attacker to credit *(inferred)*      */
                         knock_out_user(-1,plr);
                    }
               }
               else {
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_SLAY:
          /*
          "Slay": does just enough damage to take the player below the
          death point (deathhp, the DEATHHP option, 0 or less).  From 0
          or more hit points he drops to deathhp-1; when he is down
          already (below 0), he loses a further -deathhp.  Spells with
          a duration do nothing here.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    if (plr->hp >= 0) {
                         amount=plr->hp-deathhp+1;
                    }
                    else {
                         amount=0-deathhp;
                    }
                    plr->hp-=amount;
                    changed=1;
                    if (plr->hp <= 0 && alive) {
                         knock_out_user(-1,plr);
                    }
               }
               break;
          }
          break;
     case ABL_DAMAGEARMOUR:
          /*
          "Inflict Damage on Armour": damage scaled by 150% less the
          player's magic resistance, but at least 25% of the amount.
          It applies whatever the spell's duration.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               {
                    int dmg;

                    /* the percentage, then the damage itself           */
                    dmg=150-plr->mr;
                    if (dmg < 25) {
                         dmg=25;
                    }
                    dmg=amount*dmg/100;
                    plr->hp-=dmg;
                    changed=1;

                    /* the message reports the damage actually done     */
                    amount=dmg;
                    if (plr->hp <= 0 && alive) {
                         knock_out_user(-1,plr);
                    }
               }
               break;
          }
          break;
     case ABL_STEALHP:
          /*
          "Steal Hit Points": there is no caster to give them to, so it
          is plain damage here.  Spells with a duration do nothing.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    plr->hp-=amount;
                    changed=1;
                    if (plr->hp <= 0 && alive) {
                         knock_out_user(-1,plr);
                    }
               }
               break;
          }
          break;
     case ABL_ENERGY:
          /* "Alter Energy Level": the energy left for this round       */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    plr->energy+=amount;
                    changed=1;
               }
               else {
                    lasting=1;
               }
               break;
          }
#ifdef GCWINNT
          break;
     case ABL_ENSLAVE:     /* nothing to enslave here                 */
#endif
          break;
     case ABL_SUMMON:
          /*
          "Summon Creature": the amount is a monster number.  One is
          created in the player's room and set to follow him by name
          (but not as a friend).
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    unsigned long monid;
                    struct actmon *mon;

                    changed=1;

                    /*
                    Arguments as named in generate_monster()'s
                    prototype: area type -1, any level from 0 to 65000,
                    owner -1 (none), not an ally, and forced (1).
                    */
                    monid=generate_monster(plr->room,plr->map,-1,
                                           (long)amount,0,65000U,-1,0,1);
                    if (monid > 0L) {
                         mon=get_monster_data(monid);
                         if (mon != NULL) {
                              strcpy(mon->following,plr->firstname);
                              mon->friendly=0;
                         }
                    }
               }
               break;
          }
          break;
     case ABL_HUNGER:
          /*
          "Alter Hunger": changes the player's food level.  The player
          gets no message for it (changed stays 0).
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    plr->hunger+=amount;
               }
               else {
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_THIRST:
          /* "Alter Thirst": the drink level, also without a message    */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    plr->thirst+=amount;
               }
               else {
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_HEAL:
          /* "Heal": up to the player's maximum hit points, no further  */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    int heal;

                    /* heal no more than what is missing                */
                    if (plr->hp+amount > plr->maxhp) {
                         heal=plr->maxhp-plr->hp;
                    }
                    else {
                         heal=amount;
                    }
                    plr->hp+=heal;

                    /* the message reports what was really healed       */
                    amount=heal;
                    changed=1;
               }
               else {
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_HEALMANA:
          /* "Heal Mana": up to the player's maximum mana, never below 0 */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    int heal;

                    /* restore no more than what is missing             */
                    if (plr->mana+amount > plr->maxmana) {
                         heal=plr->maxmana-plr->mana;
                    }
                    else {
                         heal=amount;
                    }
                    plr->mana+=heal;

                    /* a negative amount drains mana, down to 0 at most */
                    if (plr->mana < 0) {
                         plr->mana=0;
                    }
                    amount=heal;
                    changed=1;
               }
               else {
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_POISON:
          /*
          "Poison": raises the player's poison level to the amount (it
          is never lowered here), unless he has "Poison Immunity".  A
          spell with a duration also becomes a lasting one.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (user_has_ability(ABL_POISONIMMUNE,-1,plr)) {
                    break;
               }
               if (spl->duration == 0) {
                    if (plr->poison < amount) {
                         plr->poison=amount;
                    }
                    changed=1;
               }
               else {
                    if (plr->poison < amount) {
                         plr->poison=amount;
                    }
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_CUREPOISON:
          /*
          "Cure Poison": ends the poison spells in effect on the player
          and lowers his poison level by the amount (not below 0).
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration == 0) {
                    terminate_user_poison_spell(unum,plr);
                    plr->poison-=amount;
                    if (plr->poison < 0) {
                         plr->poison=0;
                    }
                    changed=1;
               }
               else {
                    lasting=1;
               }
               break;
          }
          break;
     case ABL_ALTERHP:
          /*
          "Alter HP": a lasting change of the maximum (and current) hit
          points.  The seven lasting stat cases from here on share one
          pattern:
            1. only spells with a duration have an effect;
            2. the first lasting slot of the cast puts the spell into
               the player's spells in effect; when that fails (the
               result is negative, e.g. no free slot *(inferred)*), the
               stat is not changed either;
            3. once the spell is in (spelladded), later slots of the
               same cast change their stats without adding it again;
            4. the derived stats are worked out again, and the spell
               record is fetched again because the calls may have
               reloaded the spell cache.
          The area target types ("Full Area" and the divided ones) are
          listed in each of these cases and do nothing: a room spell has
          no area to spread over.
          */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    /* -1, NULL: no caster; 0: not a renewal            */
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->maxhp=plr->maxhp+amount;
                         plr->hp+=amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_INTELLECT:
          /* "Alter Intellect": lasting change, pattern as "Alter HP"   */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->intel=plr->intel+amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_WISDOM:
          /* "Alter Wisdom": lasting change of willpower, as "Alter HP" */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->wil=plr->wil+amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_STRENGTH:
          /* "Alter Strength": lasting change, pattern as "Alter HP"    */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->str=plr->str+amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_HEALTH:
          /* "Alter Health": lasting change, pattern as "Alter HP"      */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->hea=plr->hea+amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_AGILITY:
          /* "Alter Agility": lasting change, pattern as "Alter HP"     */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->agi=plr->agi+amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_CHARM:
          /* "Alter Charm": lasting change, pattern as "Alter HP"       */
          switch (spl->target) {
          case TGT_SINGLE:
          case TGT_SELF:
          case TGT_SELFORSINGLE:
          case TGT_ANY:
          case TGT_MONORSINGLE:
               if (spl->duration != 0) {
                    if (spelladded
                     || add_cast_spell_to_user(unum,spl->number,spl->duration,
                                               amount,spl,-1,NULL,0) >= 0) {
                         spelladded=1;
                         plr->cha=plr->cha+amount;
                         calculate_secondary_stats(unum,2);
                    }
                    spl=get_spell_data(spellnum);
               }
               break;
          case TGT_DIVAREA:
          case TGT_DIVAREAINCL:
          case TGT_DIVATTACK:
          case TGT_DIVPARTY:
          case TGT_FULLAREA:
          case TGT_FULLATTACK:
          case TGT_FULLPARTY:
               /* area spells: no effect                                */
               break;
          }
          break;
     case ABL_NONE:
#ifndef GCWINNT
     case ABL_ENSLAVE:
#endif
     case ABL_KILLDEAD:
     case ABL_DETECTMAGIC:
     case ABL_EVILINCOMBAT:
     case ABL_AFFECTSANIMAL:
     case ABL_QUALITY:
     case ABL_GOOD:
     case ABL_EVIL:
     case ABL_CONFUSEMSG:
     case ABL_AFFECTSLIVING:
     case ABL_NONLIVING:
     case ABL_NOTGOOD:
     case ABL_NOTEVIL:
     case ABL_NEUTRAL:
     case ABL_NOTNEUTRAL:
     case ABL_AUTOUSE:
     case ABL_DESCMSG:
     case ABL_STARTMSG:
     case ABL_REMOVESPELL:
     case ABL_NONMAGICAL:
     case ABL_TERMSPELL:
          /*
          Abilities that mean nothing to a player hit by a room spell
          (filters, alignment marks, message numbers): they are listed
          so that they do not make the spell a lasting one.
          */
          break;
     }

     /*
     A lasting effect, and the spell is not in the player's list of
     spells in effect yet: add it (1: renewing it if he has it already;
     the result is not checked), tell him, and note that it is in.
     */
     if (lasting && !spelladded) {
          add_cast_spell_to_user(unum,spl->number,spl->duration,amount,spl,
                                 -1,NULL,1);
          tell_room_cast_message(msg != NULL ? msg->msgs[1]
                                 : "%s cast %s on you for %d damage.\r",
                                 unum,spl,amount);
          spelladded=1;
     }

     /*
     An immediate effect: tell him, unless this cast has already put a
     lasting spell into his list (that slot told him then).  Each slot
     with an immediate effect shows its own message.
     */
     if (changed && !spelladded) {
          tell_room_cast_message(msg != NULL ? msg->msgs[1]
                                 : "%s cast %s on you for %d damage.\r",
                                 unum,spl,amount);
     }
}

/*
A room casts a spell on a player.  The game calls this in four situations:
  * set_user_location(), when a player enters a room flagged RF_ENTRYSPELL
    (and the room he came from does not have the same room spell);
  * medium_update_character(), for the room's own spell (room.roomspell),
    on every other medium update (the altpass flip in LJNBKGND.C);
  * move_user(), for the spell of a trapped exit (exitpar1s of the exit)
    and for a "Cast" exit (exitpar1s as the player passes, exitpar2s
    after the attempt);
  * cmd_picklock() after a failed pick of a trapped lock (room.picktrap)
    and cmd_disarm() after a failed disarm (exitpar1s of the exit).

The steps are:
  1. look up the player and the spell;
  2. let the player resist: magic resistance is rolled for spells that
     are always resisted, and for "resist if Anti Magic" spells when he
     has Anti Magic (the chance is half his magic resistance, at most
     97%); an item of his that resists the spell also stops it;
  3. roll the spell's strength between its minimum and maximum value
     and lower it by the random modifier (a percentage);
  4. apply each effect slot in use with apply_room_spell_effect(), with
     the slot's own value or the rolled strength (a sysop with SYSOP
     DEBUG on sees each ability and its amount);
  5. carry out a "Teleport Room" + "Teleport Map" pair last, when the
     target map is available (is_addon_activated()).

Nothing is returned.  The player's hit points, stats, spells in effect and
location can change, and he is told what happened by the helpers.

Quirk (sic): the SYSOP DEBUG line accepts ability numbers up to 190,
but abilnames[] has 189 entries (0 to 188), so a spell slot holding 189
or 190 would show a name read from past the end of the table.  Only the
sysop's spell data can hold such numbers.
*/
void EXPORT
#ifdef GCWINNT
room_cast_on_user(                 /* a room casts a spell on a player     */
int unum,                          /*   user the spell is cast on          */
USHORT spellnum)                      /*   spell the room casts               */
#else
room_cast_on_user(                 /* a room casts a spell on a player     */
int unum,                          /*   user the spell is cast on          */
int spellnum)                      /*   spell the room casts               */
#endif
{
     struct player *plr;
     struct spell *spl;
     int modifier;
#ifdef GCWINNT
     int amount;
#endif
     int roll;
#ifndef GCWINNT
     int amount;
#endif
     int minval;
     int i;
#ifdef GCWINNT
     int maxval;
     amount=0;
     amount=0;
     amount=0;
#else
     register int maxval;

#endif
     /* fetch the player and the spell */
     plr=get_player(unum);
     spl=get_spell_data(spellnum);
#ifdef GCWINNT
     if (plr != NULL) {
          if (spl == NULL) {
#else
     if (plr == NULL) {
          return;
     }
     if (spl == NULL) {
          return;
     }

     /*
     Magic resistance roll: always for "resist always" spells, and for
     "resist if Anti Magic" spells when the player has Anti Magic.  He
     resists when 1d100 comes up at or below half his magic resistance
     (capped at 97, so there is always a 3% chance the spell gets
     through).
     */
     if (spl->resmode == SRES_ALWAYS
      || (user_has_ability(ABL_ANTIMAGIC,-1,plr)
       && spl->resmode == SRES_ANTIMAG)) {
          if (genrdn(1,100) <= ((int)(plr->mr/2) > 97 ? 97
                                                  : (int)(plr->mr/2))) {
#endif
               return;
          }
#ifdef GCWINNT
          /*
          Magic resistance roll: always for "resist always" spells, and for
          "resist if Anti Magic" spells when the player has Anti Magic.  He
          resists when 1d100 comes up at or below half his magic resistance
          (capped at 97, so there is always a 3% chance the spell gets
          through).
          */
          if (spl->resmode == SRES_ALWAYS
           || (user_has_ability(ABL_ANTIMAGIC,-1,plr)
            && spl->resmode == SRES_ANTIMAG)) {
               if (genrdn(1,100) <= ((int)(plr->mr/2) > 97 ? 97
                                                       : (int)(plr->mr/2))) {
                    return;
#else
     }

     /* an item that resists this spell protects the player */
     if (user_item_resists_spell(plr,spellnum)) {
          return;
     }

     /*
     Roll the spell's strength between its minimum and maximum value
     (a minimum above the maximum is taken as the maximum).
     */
     modifier=get_spell_random_modifier(spl,plr);
     minval=spl->minval;
     maxval=spl->maxval;
     if (minval > maxval) {
          minval=maxval;
     }
     roll=genrdn(0,maxval-minval+1);
     roll+=minval;

     /* the random modifier takes off its percentage (in long maths)  */
     roll=(long)roll*(100-(long)modifier)/100;

     /* a new cast: no lasting spell added yet, no teleport pending   */
     spelladded=0;
     teleroom=0L;
     telemap=0L;

     /* apply each effect slot that is in use */
     for (i=0 ; i < NRECABILS ; i++) {
          if (spl->abilities[i] != 0) {
               /* a slot with its own value uses it instead of the roll */
               amount=(spl->abilvals[i] == 0) ? roll : spl->abilvals[i];

               /* SYSOP DEBUG on: show the ability's name and amount   */
               if (uflags[unum].debug == DBG_ON
                && (unsigned)spl->abilities[i] <= 190
                && spl->abilities[i] != 0) {
                    prf(ANSI_CLRLINE);
                    prf("%s (%d)\r",abilnames[spl->abilities[i]],amount);
                    tell_user(unum);
#endif
               }
#ifndef GCWINNT
               apply_room_spell_effect(unum,plr,spl,i,amount);

               /* the effect may have reloaded the spell cache */
               spl=get_spell_data(spellnum);
#endif
          }
#ifdef GCWINNT
          /* an item that resists this spell protects the player */
          if (user_item_resists_spell(plr,spellnum)) {
               return;
          }
          /*
          Roll the spell's strength between its minimum and maximum value
          (a minimum above the maximum is taken as the maximum).
          */
          modifier=get_spell_random_modifier(spl,plr);
          minval=spl->minval;
          maxval=spl->maxval;
          if (minval > maxval) {
               minval=maxval;
          }
          roll=genrdn(0,maxval-minval+1);
          roll+=minval;
          /* the random modifier takes off its percentage (in long maths)  */
          roll=(long)roll*(100-(long)modifier)/100;
          /* a new cast: no lasting spell added yet, no teleport pending   */
          spelladded=0;
          teleroom=0L;
          telemap=0L;
          /* apply each effect slot that is in use */
          for (i=0 ; i < NRECABILS ; i++) {
               if (spl->abilities[i] != 0) {
                    /* a slot with its own value uses it instead of the roll */
                    amount=(spl->abilvals[i] == 0) ? roll : spl->abilvals[i];
                    /* SYSOP DEBUG on: show the ability's name and amount   */
                    if (uflags[unum].debug == DBG_ON
                     && spl->abilities[i] <= 190
                     && spl->abilities[i] != 0) {
                         prf(ANSI_CLRLINE);
                         prf("%s (%d)\r",abilnames[spl->abilities[i]],amount);
                         tell_user(unum);
                    }
                    apply_room_spell_effect(unum,plr,spl,i,amount);
                    /* the effect may have reloaded the spell cache */
                    spl=get_spell_data(spellnum);
               }
          }
          /*
          Teleport last, and only when both a room and a map were given and
          the map is available on this BBS: is_addon_activated() is true for
          the maps that always are and for add-on maps whose add-on has been
          activated.  The player lets go of anyone he is dragging, his
          followers stop following him (-1: all of them), and he is moved
          there (0: the move is recorded in his trail of rooms as usual).
          */
          if (teleroom != 0L && telemap != 0L && is_addon_activated(telemap)) {
               plr->dragging=-1;
               stop_following(unum,-1);
               set_user_location(unum,teleroom,telemap,0);
          }
#else
     }

     /*
     Teleport last, and only when both a room and a map were given and
     the map is available on this BBS: is_addon_activated() is true for
     the maps that always are and for add-on maps whose add-on has been
     activated.  The player lets go of anyone he is dragging, his
     followers stop following him (-1: all of them), and he is moved
     there (0: the move is recorded in his trail of rooms as usual).
     */
     if (teleroom != 0L && telemap != 0L && is_addon_activated(telemap)) {
          plr->dragging=-1;
          stop_following(unum,-1);
          set_user_location(unum,teleroom,telemap,0);
#endif
     }
}

/*
Casts a room's spell on one active monster.  This is the monster
counterpart of room_cast_on_user(): there is no caster, so the spell's
ten effect slots are applied here directly, and effects that last (spells
with a duration) are written into the monster's own list of spells in
effect (actmon.spells[], spellvals[], spelldurs[]).  The function is
exported but nothing in the module calls it (no caller in the DLL); it is
there for add-ons *(inferred)*.

The steps are:
  1. look up the spell, the active monster and its known-monster record;
  2. walk the spell's effect slots once for the "filter" abilities: a
     "Kill Dead" spell only affects undead monsters, "Affects Animal"
     only animals, "Affects Living" only living monsters, and an
     "Enslave Creature" spell brings in the monster's resistance to
     enslaving;
  3. give up when the monster's "Spell Immunity" is above the spell's
     level;
  4. for attack spells, look up the monster's resistance to the spell's
     element (cold, hot, stone, lightning, water, poison);
  5. roll magic resistance when the spell allows it;
  6. roll the spell's strength between its minimum and maximum value,
     less the elemental resistance;
  7. apply each effect slot in turn (direct damage, slaying, armour
     damage, energy, poison and the lasting effects) until the monster
     dies.

Unlike room_cast_on_user(), this function never clears spelladded before
it starts (sic): see the note at the top of the file.  A monster killed
here is handled by check_kill_monster(), and everyone fighting it stops
(kill_autocombat_against_monster()).

Nothing is returned.  The monster's hit points, energy, poison and list of
spells in effect can change, and spelladded is set.  The monster is marked
as changed (dirty) so that its cache slot is written back.  The spell
shows no message of its own (a death is announced by check_kill_monster()).
*/
void EXPORT
#ifdef GCWINNT
room_cast_on_monster(              /* a room casts a spell on a monster    */
long monid,                        /*   active monster's number            */
USHORT spellnum)                   /*   spell the room casts               */
#else
room_cast_on_monster(              /* a room casts a spell on a monster    */
long monid,                        /*   active monster's number            */
int spellnum)                      /*   spell the room casts               */
#endif
{
     struct spell *spl;
     struct actmon *mon;
     struct monster *kmon;
     int i;
     int amount;
     int baseamt;
     int resist;
     int minval;
     int charmres;
     char killed;
#ifdef GCWINNT
     USHORT level;
#else
     unsigned level;
#endif
     int maxval;
     int dmg;

     /*
     Fetch the records the spell works on.  Only the known-monster record
     is checked for NULL: the spell and the active monster are assumed to
     exist.
     */
     spl=get_spell_data(spellnum);
     mon=get_monster_data(monid);
     charmres=0;                   /* no enslave resistance unless below   */
     killed=0;                     /* set once the monster has died        */
     kmon=get_known_monster_data(mon->knownnum);
     if (kmon == NULL) {
          return;
     }

     /*
     First pass over the effect slots: abilities that decide whether the
     spell can touch this monster at all.  The 0 passed as the monster
     number to monster_has_ability() means "use the records given"
     *(inferred)*.
     */
     for (i=0 ; i < NRECABILS ; i++) {
          switch (spl->abilities[i]) {
          case ABL_NONMAGICAL:
               /* a "Non Magical Spell" slot changes nothing here */
               break;
          case ABL_KILLDEAD:
               /* "Kill Dead" spells only work on undead monsters */
               if (kmon->undead == 0) {
                    return;
               }
               break;
          case ABL_AFFECTSANIMAL:
               /* "Affects Animal" spells only work on animals */
               if (!monster_has_ability(ABL_ANIMAL,0,mon,kmon)) {
                    return;
               }
               break;
          case ABL_AFFECTSLIVING:
               /* "Affects Living" spells do not work on non-living ones */
               if (monster_has_ability(ABL_NONLIVING,0,mon,kmon)) {
                    return;
               }
               break;
          case ABL_ENSLAVE:
               /* enslaving is resisted with the monster's charm resistance */
               charmres=kmon->charmres;
               break;
          }
     }

     /*
     "Spell Immunity" blocks every spell whose level is below the
     immunity value.  The spell's level is copied into a local first
     (the original's form; the compare is unsigned).
     */
     level=spl->level;
#ifdef GCWINNT
     if (get_monster_ability_value(ABL_SPELLIMMUNE,0L,mon,kmon) > level) {
#else
     if (level < get_monster_ability_value(ABL_SPELLIMMUNE,0L,mon,kmon)) {
#endif
          return;
     }

     /*
     Attack spells (auto-combat, poison and the unused "Change me" type)
     are weakened by the monster's resistance to the spell's element.
     "Normal" attacks and general spells have no resistance; resist is
     then left unset (sic): it is used below all the same, so its value
     is whatever happened to be in that stack slot.
     */
     switch (spl->type) {
     case SPT_GENERAL:
     default:
          /* no elemental resistance for these */
          break;
     case SPT_AUTOCOMBAT:
     case SPT_POISON:
     case SPT_CHANGEME:
          /* the monster's resistance to the element, in percent */
          switch (spl->element) {
          case ELEM_COLD:
               resist=get_monster_ability_value(ABL_COLDDEFENCE,0L,mon,kmon);
               break;
          case ELEM_HOT:
               resist=get_monster_ability_value(ABL_HOTDEFENCE,0L,mon,kmon);
               break;
          case ELEM_STONE:
               resist=get_monster_ability_value(ABL_RESISTSTONE,0L,mon,kmon);
               break;
          case ELEM_POISON:
               resist=get_monster_ability_value(ABL_POISONIMMUNE,0L,mon,
                                                kmon);
               break;
          case ELEM_WATER:
               resist=get_monster_ability_value(ABL_RESISTWATER,0L,mon,
                                                kmon);
               break;
          case ELEM_LIGHTNING:
               resist=get_monster_ability_value(ABL_RESISTLIGHTNING,0L,mon,
                                                kmon);
               break;
          }
          break;
     }

     /*
     Magic resistance roll: always for "resist always" spells, and for
     "resist if Anti Magic" spells when the monster has Anti Magic.  The
     spell fails when a roll of 1-100 is at most half the enslave
     resistance found above, capped at 98 (so there is always a 2% chance
     it gets through).
     For a spell without an "Enslave Creature" slot that value is 0, so
     monsters only ever resist enslaving here; their magic resistance
     (monster.magicres) is not used.
     */
     if (spl->resmode == SRES_ALWAYS
      || (monster_has_ability(ABL_ANTIMAGIC,0,mon,kmon)
       && spl->resmode == SRES_ANTIMAG)) {
          if (genrdn(1,100) <= (charmres/2 > 98 ? 98 : charmres/2)) {
               return;
          }
     }

     /*
     Roll the spell's strength: a random value from its minimum up to
     its maximum (a minimum above the maximum is lowered to it).  This
     is the same calculation as room_cast_on_user()'s.
     */
     minval=spl->minval;
     maxval=spl->maxval;
     if (minval > maxval) {
          minval=maxval;
     }
     amount=genrdn(0,maxval-minval+1);
     amount+=minval;

     /*
     The elemental resistance takes off its percentage (100 = no
     effect at all), and the result never exceeds the spell's maximum.
     The product is worked out in long arithmetic so that it does not
     overflow.
     */
     amount=(long)amount*(100-(long)resist)/100;
     if (amount > spl->maxval) {
          amount=spl->maxval;
     }
     baseamt=amount;               /* strength for slots without a value   */

     /*
     Second pass: apply each effect slot, until the monster dies.  An
     effect only reaches the monster when the spell's target type
     includes monsters ("Monster", "Any" or "Monster or Single"); this
     is tested in every case below.  Every effect that is applied also
     sets spelladded, so once a slot has done something, later lasting
     effects of the same cast are not added any more.
     */
     for (i=0 ; i < NRECABILS && !killed ; i++) {
          /* a slot with its own value uses it instead of the roll */
          amount=(spl->abilvals[i] == 0) ? baseamt : spl->abilvals[i];
          if (amount > spl->maxval) {
               amount=spl->maxval;
          }
          switch (spl->abilities[i]) {
          default:
               /*
               Any other ability is a lasting effect: refresh the spell
               if the monster has it already, and put it into the
               monster's list of spells in effect.  Two original quirks
               (sic): the second loop puts the spell into every free
               slot, not only the first one, and both loops reuse the
               slot counter i.  After them i is 5, so the outer loop goes
               on with slot 6 whatever slot it was on: the slots between
               this one and slot 6 are skipped, or (from slot 6 on) the
               slots from 6 up to this one are applied a second time.
               */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (spelladded == 0) {
                         /* renew the spell where it is already in effect */
                         for (i=0 ; i < NMONSPELLS ; i++) {
                              if (mon->spells[i] == spl->number) {
                                   mon->spelldurs[i]=spl->duration;
                                   mon->spellvals[i]=amount;
                                   mon->dirty=1;
                              }
                         }
                         /* and write it into the free spell slots */
                         for (i=0 ; i < NMONSPELLS ; i++) {
                              if (mon->spells[i] == 0) {
                                   mon->spells[i]=spl->number;
                                   mon->spelldurs[i]=spl->duration;
                                   mon->spellvals[i]=amount;
                                   mon->dirty=1;
                              }
                         }
                         spelladded=1;
                    }
                    break;
               }
               break;
          case ABL_DAMAGENOARMOUR:
               /* "Inflict Damage Ignoring Armour": straight off the HP */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    mon->dirty=1;
                    mon->hp-=amount;
                    /*
                    See whether that killed it.  User number 0 is passed
                    as the one who did it, although the room has no
                    caster (check_kill_monster() reports to that user
                    unless the number is negative, so -1 was probably
                    meant)
                    *(inferred)*.  On a kill, everyone fighting the
                    monster stops; only the low word of monid is passed
                    on, as a signed int widened back to a long.
                    */
                    if (check_kill_monster(mon,0)) {
                         killed=1;
                         kill_autocombat_against_monster((int)monid);
                    }
                    spelladded=1;
                    break;
               }
               break;
          case ABL_SLAY:
               /* "Slay": takes away all hit points and two more */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    mon->dirty=1;
                    amount=mon->hp+2;
                    mon->hp-=amount;
                    /* the monster is now at -2 HP: let it die */
                    if (check_kill_monster(mon,0)) {
                         killed=1;
                         kill_autocombat_against_monster((int)monid);
                    }
                    spelladded=1;
                    break;
               }
               break;
          case ABL_DAMAGEARMOUR:
               /*
               "Inflict Damage on Armour", used here as damage to the
               monster: the strength is scaled to 150% less the enslave
               resistance (at least 25%; 150% for a spell without an
               "Enslave Creature" slot), and is never more than the
               spell's maximum value.
               */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    dmg=150-charmres;
                    if (dmg < 25) {
                         dmg=25;
                    }
                    dmg=(long)amount*dmg/100;
                    if (dmg > spl->maxval) {
                         dmg=spl->maxval;
                    }
                    mon->dirty=1;
                    mon->hp-=dmg;
                    /* see whether that killed it (as above) */
                    if (check_kill_monster(mon,0)) {
                         killed=1;
                         kill_autocombat_against_monster((int)monid);
                    }
                    spelladded=1;
                    break;
               }
               break;
          case ABL_ENERGY:
               /*
               "Alter Energy Level": only a spell without a duration
               changes the monster's energy for this round; one with a
               duration does nothing here, and is not added as a lasting
               effect either.
               */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (spl->duration == 0) {
                         mon->dirty=1;
                         mon->energy+=amount;
                    }
                    spelladded=1;
                    break;
               }
               break;
          case ABL_SUMMON:
               /* "Summon Creature" does nothing to a monster */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (spelladded == 0) {
                         spelladded=1;
                    }
                    break;
               }
               break;
          case ABL_HEAL:
               /*
               "Heal" does not heal the monster at once: it is kept as a
               lasting effect, exactly like the default case above (with
               the same two quirks).
               */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (spelladded == 0) {
                         /* renew the spell where it is already in effect */
                         for (i=0 ; i < NMONSPELLS ; i++) {
                              if (mon->spells[i] == spl->number) {
                                   mon->spelldurs[i]=spl->duration;
                                   mon->spellvals[i]=amount;
                                   mon->dirty=1;
                              }
                         }
                         /* and write it into the free spell slots */
                         for (i=0 ; i < NMONSPELLS ; i++) {
                              if (mon->spells[i] == 0) {
                                   mon->spells[i]=spl->number;
                                   mon->spelldurs[i]=spl->duration;
                                   mon->spellvals[i]=amount;
                                   mon->dirty=1;
                              }
                         }
                         spelladded=1;
                    }
                    break;
               }
               break;
          case ABL_POISON:
               /*
               "Poison" (unless the monster has Poison Immunity): raises
               the monster's poison level (damage per slow tick) to the
               spell's strength.  A spell with a duration also takes
               that much off the hit points at once; no death check
               follows, so the monster can be left at 0 HP or below
               until something else checks it.  The spell is then added
               to the monster's spells in effect through
               add_cast_spell_to_monster(), once per cast.
               */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (!monster_has_ability(ABL_POISONIMMUNE,0,mon,kmon)) {
                         if (spl->duration == 0) {
                              /* instant poison: raise the poison level */
                              mon->dirty=1;
                              if (mon->poison < amount) {
                                   mon->poison=amount;
                              }
                         }
                         else {
                              /* lasting poison: the level and a first hit */
                              mon->dirty=1;
                              if (mon->poison < amount) {
                                   mon->poison=amount;
                              }
                              mon->hp-=amount;
                         }
                         /*
                         Record the spell on the monster.  Only the low
                         word of monid is passed (zero-extended to the
                         unsigned long parameter).  There is no caster
                         record (NULL); the caster number 0 is again
                         user 0, where -1 was probably meant *(inferred)*.
                         */
                         if (spelladded == 0) {
                              add_cast_spell_to_monster((unsigned)monid,
                                   spl->number,spl->duration,amount,spl,0,
                                   NULL);
                         }
                         spelladded=1;
                    }
                    break;
               }
               break;
          case ABL_CUREPOISON:
               /* "Cure Poison" does nothing to a monster */
               switch (spl->target) {
               case TGT_MONSTER:
               case TGT_ANY:
               case TGT_MONORSINGLE:
                    if (spelladded == 0) {
                         spelladded=1;
                    }
                    break;
               }
               break;
          case ABL_NONE:
          case ABL_USERLIGHT:
          case ABL_ROOMLIGHT:
          case ABL_HUNGER:
          case ABL_THIRST:
          case ABL_KILLDEAD:
          case ABL_DETECTMAGIC:
          case ABL_EVILINCOMBAT:
          case ABL_BLINDINGLIGHT:
          case ABL_AFFECTSANIMAL:
          case ABL_QUALITY:
          case ABL_GOOD:
          case ABL_EVIL:
          case ABL_CONFUSEMSG:
          case ABL_AFFECTSLIVING:
          case ABL_NONLIVING:
          case ABL_NOTGOOD:
          case ABL_NOTEVIL:
          case ABL_NEUTRAL:
          case ABL_NOTNEUTRAL:
          case ABL_AUTOUSE:
          case ABL_DESCMSG:
          case ABL_STARTMSG:
          case ABL_REMOVESPELL:
          case ABL_NONMAGICAL:
          case ABL_TEXTBLOCK:
          case ABL_HEALMANA:
          case ABL_TERMSPELL:
               /*
               Empty slots, the filters of the first pass, and abilities
               that mean nothing for a monster (light, hunger, thirst,
               alignment tests, messages and the like): nothing to do,
               and in particular they are not added as lasting effects.
               */
               break;
          }
     }
}
