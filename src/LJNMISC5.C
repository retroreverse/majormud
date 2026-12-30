/***************************************************************************
 *                                                                         *
 *   LJNMISC5.C                                                            *
 *                                                                         *
 *   MajorMUD odds and ends that other parts of the game call: matching    *
 *   typed text against the wildcard patterns of a text block's special    *
 *   commands (LJNSPEC), choosing a random usable exit for a wandering     *
 *   monster or a "random direction" spell (LJNBKGND, LJNSPELL), the       *
 *   SUICIDE and REROLL commands (one life lost and a move to the          *
 *   reincarnation room, or the character deleted; LJNCMDB, LJNGAME),      *
 *   recounting the weight a character carries and repairing item and      *
 *   key charges (LJNUTIL), and quest experience given by a text block     *
 *   (LJNSPEC).                                                            *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

#define MAXALTS          20        /* most '|' alternatives in one list    */
#define RANDEXIT_PCT     40        /* chance (percent) that a later exit   */
                                   /*   replaces the one picked so far     */
#define NODIR           (-1)       /* no direction: no usable exit         */
#define EVIL_REINC_PTS   40        /* evil points from which a character   */
                                   /*   is reborn in the evil room         */
#define NO_CHARGES      (-1)       /* item.charges: no charges to count;   */
                                   /*   also a use count of "none" or an   */
                                   /*   empty slot                         */
#define KEY_EMPTY       (-2)       /* keyuses[] of an empty key slot       */
                                   /*   (inferred from the stores)         */
#define CALC_KEEPCURRENT  2        /* calculate_secondary_stats() mode:    */
                                   /*   recompute, keep current hp, mana   */
#define BILLION  1000000000L       /* unit of the "billions" half of exp   */

/*
This file has no variables of its own: its data segment (seg72) holds only
the string literals of the functions below, in the order they first appear.
*/

STATIC char match_wildcard_pattern(char *pattern,char *text);

/*
Compares the text a player typed with ONE wildcard pattern.  The pattern
ends at its NUL or at a '|', the separator between alternatives (the
caller, wildcard_match(), hands the alternatives over one at a time).
Letters are compared without regard to case.

Without a '*' the pattern has to be the typed text, letter for letter:
"pull lever" matches "PULL Lever" but not "pull lev".

A '*' does not stand for missing text and uses up none of the typed text.
It switches on "abbreviation mode" for the rest of the pattern: from then
on, whenever the typed text reaches a space, whatever is left of the
current pattern word is skipped, so each typed word may be a shortened
form of the pattern word.  "*pull lever" matches "pull lever", "pul lev"
and "p l".  The words still have to come in the same order, and in
abbreviation mode the typed text may stop early ("*pull lever" also
matches "pul").  A '*' in the middle of a pattern only allows shortening
from that point on: "get *sword" matches "get sw".  A '*' as the very last
character does not make the pattern accept extra words: "get*" matches
"get" only.  (This reading of '*' is inferred from what the code does; it
was checked by running the same logic on sample strings, not against the
text blocks of the game.)

Returns 1 when all of the typed text was used up and either the pattern
was used up too (it ends at NUL or '|', or only a '*' is left) or
abbreviation mode was switched on.  Returns 0 otherwise, including when
the pattern ends while typed text is left over.
*/
STATIC char                        /*   returns 1 on a match, 0 if not     */
match_wildcard_pattern(            /* match typed text against one pattern */
char *pattern,                     /*   pattern, ends at NUL or '|'        */
char *text)                        /*   what the player typed              */
{
     char *cp;
     char abbrev;
#ifndef GCWINNT

#endif
     cp=pattern;
     abbrev=0;
     /* walk the pattern and the typed text side by side until either one */
     /* runs out                                                           */
     while (*cp != '\0' && *cp != '|' && *text != '\0') {
          if (*cp == '*') {
               /* a '*': typed words may be abbreviated from here on; no   */
               /* typed text is used up                                    */
               abbrev=1;
          }
          else if (abbrev && *text == ' ') {
               /* the typed word is over: skip what is left of this        */
               /* pattern word and the space after it, and step past the   */
               /* typed space too                                          */
               while (*cp != '\0' && *cp != '|' && *cp != ' ') {
                    cp++;
               }
               if (*cp == ' ') {
                    cp++;
               }
               text++;
               continue;
          }
#ifdef GCWINNT
          else if (toupper(*cp) != toupper(*text)) {
               /* a letter that does not match: no match                   */
               return(0);
          }
          else {
#else
          else if (toupper(*cp) == toupper(*text)) {
#endif
               /* same letter (ignoring case): move on in the text         */
               text++;
#ifndef GCWINNT
          }
          else {
               /* a letter that does not match: no match                   */
               return(0);
#endif
          }
          cp++;
     }
     /* a match needs all the typed text used up, and the pattern used up */
     /* (or only a '*' left), unless abbreviation mode excuses the rest   */
#ifdef GCWINNT
     if (*text != '\0') {
          return(0);
     }
     if (abbrev || *cp == '\0' || *cp == '|' || *cp == '*') {
#else
     if (*text == '\0'
      && (abbrev || *cp == '\0' || *cp == '|' || *cp == '*')) {
#endif
          return(1);
     }
     return(0);
}

/*
Checks whether the text a player typed matches any of a list of wildcard
patterns.  The list holds up to 20 alternatives separated by '|', for
example "*pull lever|*yank lever"; see match_wildcard_pattern() for what
a single pattern may contain.  A list with more than 20 alternatives is
not an error: the 21st and later ones are simply never tried.  The only
caller is perform_special_command() (LJNSPEC), which tests the pattern at
the start of each line of a room's command text block against the
player's input.

Two NULL pointers count as a match; one NULL pointer does not.  Returns 1
on a match, 0 if none of the patterns matches.  Nothing is changed.
*/
char EXPORT                        /*   returns 1 on a match, 0 if not     */
wildcard_match(                    /* match typed text against a '|' list  */
char *patterns,                    /*   alternatives separated by '|'      */
char *text)                        /*   what the player typed              */
{
     int i;
     int cnt;
     char *cp;
     char *alts[MAXALTS];

     cnt=0;
     /* both missing counts as a match, one missing as no match            */
     if (patterns == NULL || text == NULL) {
          if (patterns == NULL && text == NULL) {
               return(1);
          }
          return(0);
     }
     /* note where each alternative starts: at the start of the list and  */
     /* after each '|', keeping at most 20 of them                         */
     alts[cnt++]=patterns;
     for (cp=patterns ; *cp != '\0' ; cp++) {
          if (*cp == '|' && cnt < MAXALTS) {
               alts[cnt++]=cp+1;
          }
     }
     /* try the alternatives in order; the first one that matches wins    */
     for (i=0 ; i < cnt ; i++) {
          if (match_wildcard_pattern(alts[i],text)) {
               return(1);
          }
     }
     return(0);
}

#ifdef GCWINNT
/*
Chooses an exit of a room for something that moves at random: a wandering
monster (medium_update_monster() in LJNBKGND, two places) or a spell that
sends its target off in a random direction (perform_routine_spell_player_upkeep()
and perform_routine_spell_monster_upkeep() in LJNSPELL).  Only exits of the plain
walkable kinds are considered (normal, key, action, door, gate, block
guard and spell trap exits).  Exits that need an item, a spell, a toll, a
class, a level and so on, or that lead off the map, are never picked.

The pick is made while looking at the exits in order, north first and down
last: the first usable exit is taken for certain, and each later usable
exit then replaces the choice with a 40 percent chance.  So the choice is
NOT even: the later an exit comes in the order, the better its chance.
(With three usable exits the chances are 36, 24 and 40 percent.)

Returns the direction (0-9, DIR_NORTH..DIR_DOWN), or -1 when the room
cannot be read or has no usable exit.  Nothing is changed.
*/
#else
/*
Chooses an exit of a room for something that moves at random: a wandering
monster (medium_update_monster() in LJNBKGND, two places) or a spell that
sends its target off in a random direction (perform_routine_spell_player_upk()
and perform_routine_spell_monster_up() in LJNSPELL).  Only exits of the plain
walkable kinds are considered (normal, key, action, door, gate, block
guard and spell trap exits).  Exits that need an item, a spell, a toll, a
class, a level and so on, or that lead off the map, are never picked.

The pick is made while looking at the exits in order, north first and down
last: the first usable exit is taken for certain, and each later usable
exit then replaces the choice with a 40 percent chance.  So the choice is
NOT even: the later an exit comes in the order, the better its chance.
(With three usable exits the chances are 36, 24 and 40 percent.)

Returns the direction (0-9, DIR_NORTH..DIR_DOWN), or -1 when the room
cannot be read or has no usable exit.  Nothing is changed.
*/
#endif
int EXPORT                         /*   returns a direction 0-9, or -1     */
pick_valid_random_direction(       /* pick a random usable exit of a room  */
long map,                          /*   map number of the room             */
long room)                         /*   room number                        */
{
     struct room *rm;
     int i;
     int dir;

     rm=get_room_data(room,map);
     dir=NODIR;
     /* a room that cannot be read has no exits to offer                   */
     if (rm == NULL) {
          return(NODIR);
     }
     /* look at all ten directions                                         */
     for (i=0 ; i < NDIRS ; i++) {
          /* exits[] holds the destination room, 0 = no exit this way     */
          if (rm->exits[i] != 0) {
               switch (rm->exittypes[i]) {
               case EXIT_NORMAL:
               case EXIT_KEY:
               case EXIT_ACTION:
               case EXIT_DOOR:
               case EXIT_GATE:
               case EXIT_BLOCKGUARD:
               case EXIT_SPELLTRAP:
                    /* a walkable exit: take it if it is the first one,    */
                    /* otherwise switch to it RANDEXIT_PCT times in 100    */
                    /* (genrdn(0,100) gives 0 to 99, inferred from the      */
                    /* emulator's version of it)                            */
                    if (dir == NODIR) {
                         dir=i;
                    }
                    else if (genrdn(0,100) < RANDEXIT_PCT) {
                         dir=i;
                    }
                    break;
               case EXIT_SPELL:
               case EXIT_ITEM:
               case EXIT_TOLL:
               case EXIT_HIDDEN:
               case EXIT_MAPCHANGE:
               case EXIT_TRAP:
               case EXIT_TEXT:
               case EXIT_REMOTE:
               case EXIT_CLASS:
               case EXIT_RACE:
               case EXIT_LEVEL:
               case EXIT_TIMED:
               case EXIT_TICKET:
               case EXIT_USERCOUNT:
#ifndef GCWINNT
               case EXIT_ALIGNMENT:
               case EXIT_DELAY:
               case EXIT_CAST:
               case EXIT_ABILITY:
#endif
                    /* exits that need something (a spell, an item, a     */
                    /* toll, a level, ...) or lead elsewhere: never taken */
                    /* by a random move.  (All 25 exit types are listed   */
                    /* and a default added because the original compiled  */
                    /* to a jump table; that is what reproduces it.)      */
                    break;
               default:
                    /* exit types 25 and up do not exist                   */
                    break;
               }
          }
     }
     return(dir);
}

/*
Carries out the SUICIDE and REROLL commands once the player is cleared to
go ahead.  It is called from cmd_suicide() in LJNCMDB straight away when
the player has no suicide password, and from ljngame_sttrou() in LJNGAME
(input state SUBST_SUICIDE) after the password has been typed.
cmd_suicide() sets ST_SUICIDE in the character's status for REROLL and for
"SUICIDE NOW"; a plain SUICIDE leaves it clear.

Everything the character carries is handled first.  The coins go onto the
floor of the room.  Inventory items are dropped in the room (or, if the
room is full, along the character's trail); an item that is set to be
destroyed on death, or that cannot be placed anywhere, "returns to its
rightful place" instead and is gone.  Loyal items and items with a major
curse stay with the character, unless this is the last life or a full
suicide was asked for (ST_SUICIDE).  Keys are always dropped the same way.
The worn-item marks and the weapon are cleared (the items themselves were
already dealt with as inventory items; their abilities are taken away),
and the spells on the character are ended.

Then one of two things happens:
  * On the last life, or with ST_SUICIDE set, the character is deleted:
    the evil points and the permanent info (settings, and part of the
    experience when KEEPEXP allows it) are saved for the next character;
    the character leaves the experience top list, its gang, any group and
    its bank books; its record is deleted; and the player goes back to the
    main menu.  Returns 1.
  * Otherwise the character loses one life, is told how many remain, the
    room hears about it, and the character is restored to full hit points
    and mana in the reincarnation room: the room's own death room if it
    has one, else the evil reincarnation room for characters with 40 or
    more evil points, else the normal one.  If one of the items carried
    has a "Death text block" ability, that text block runs now.  Returns 0.

Also returns 0, having done nothing, when the character cannot be found.
(sic) Several details look unintended; they are marked where they are.
*/
int EXPORT                         /*   returns 1 if the character is gone */
commit_suicide(                    /* carry out the SUICIDE command        */
int unum)                          /*   channel of the player              */
{
     struct player *plr;
     struct room *rm;
     struct item *itm;
     struct spell *spl;
     int i;
     long newroom;
     long newmap;
#ifdef GCWINNT
     SHORT power;
     SHORT deathtext;
#else
     int power;
     int deathtext;
#endif

     plr=get_player(unum);
     deathtext=0;
#ifdef GCWINNT
     if (plr == NULL) {
               return(0);
#else
     if (plr != NULL) {
          /* where the character will wake up: map 1, in the evil or the  */
          /* normal reincarnation room (two fixed rooms, 142 and 2189 by  */
          /* default, that init checks at start-up; 40 evil points make a */
          /* character evil).  A death room set on the room where the     */
          /* character dies overrides this below                          */
          newmap=1L;
          newroom=plr->evil >= EVIL_REINC_PTS ? evilreincroom : reincroom;
          /* end everything the character is in the middle of: everyone   */
          /* fighting him stops, he stops dragging and following, his     */
          /* gang invitations, summoned angels and pending commands are   */
          /* dropped and his own combat ends (LJNUTIL)                    */
          cleanup_when_user_leaves(unum);
          plr->status&=~ST_DRAGGING;
          plr->dragging=-1;        /* dragging nobody                      */
          plr->readied=-1;         /* nothing readied                      */
          plr->light=0;            /* personal light goes out              */
          plr->lighttime=0;
          /* the coins carried fall onto the floor of the room            */
          rm=get_room_data(plr->room,plr->map);
          if (rm != NULL) {
               rm->changed=1;      /* the room's cache slot must be saved  */
               rm->runic+=plr->runic;
               rm->platinum+=plr->platinum;
               rm->gold+=plr->gold;
               rm->silver+=plr->silver;
               rm->copper+=plr->copper;
               /* a room can name its own place of reincarnation          */
               if (rm->deathroom != 0) {
                    newroom=rm->deathroom;
                    newmap=rm->mapnum;
               }
               /* he no longer counts as having searched this room        */
               clear_search_flags(plr,rm);
#endif
          }
#ifdef GCWINNT
     /* where the character will wake up: map 1, in the evil or the  */
     /* normal reincarnation room (two fixed rooms, 142 and 2189 by  */
     /* default, that init checks at start-up; 40 evil points make a */
     /* character evil).  A death room set on the room where the     */
     /* character dies overrides this below                          */
     newmap=1L;
     if (plr->evil >= EVIL_REINC_PTS) {
          newroom=evilreincroom;
     }
     else {
          newroom=reincroom;
     }
     /* end everything the character is in the middle of: everyone   */
     /* fighting him stops, he stops dragging and following, his     */
     /* gang invitations, summoned angels and pending commands are   */
     /* dropped and his own combat ends (LJNUTIL)                    */
     cleanup_when_user_leaves(unum);
     plr->status&=~ST_DRAGGING;
     plr->dragging=-1;        /* dragging nobody                      */
     plr->readied=-1;         /* nothing readied                      */
     plr->light=0;            /* personal light goes out              */
     plr->lighttime=0;
     /* the coins carried fall onto the floor of the room            */
     rm=get_room_data(plr->room,plr->map);
     if (rm != NULL) {
          rm->changed=1;      /* the room's cache slot must be saved  */
          rm->runic+=plr->runic;
          rm->platinum+=plr->platinum;
          rm->gold+=plr->gold;
          rm->silver+=plr->silver;
          rm->copper+=plr->copper;
          /* a room can name its own place of reincarnation          */
          if (rm->deathroom != 0) {
               newroom=rm->deathroom;
               newmap=rm->mapnum;
          }
          /* he no longer counts as having searched this room        */
          clear_search_flags(plr,rm);
     }
     plr->runic=plr->platinum=plr->silver=plr->gold=plr->copper=0L;
     /* drop the inventory                                            */
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] != 0) {
               itm=get_item_data(plr->items[i]);
               if (itm != NULL) {
                    /* remember the item's "Death text block"        */
                    /* number, run at the end.  (sic) Every item     */
                    /* overwrites it, so only the last item carried  */
                    /* counts: a later item without the ability sets */
                    /* it back to 0 (evidently not intended)         */
                    deathtext=get_item_ability_value(ABL_DEATHTEXT,0L,
                         itm);
                    /* loyal and major-cursed items stay, unless     */
                    /* this is the last life or a full suicide; the  */
                    /* inventory slot is left as it is (the weight   */
                    /* is recounted below)                           */
                    if (plr->lives != 1
                     && !(plr->status&ST_SUICIDE)
                     && (item_has_ability(ABL_LOYALITEM,0L,itm)
                      || item_has_ability(ABL_MAJORCURSE,0L,itm))) {
                         continue;
                    }
                    /* he no longer holds this copy of an item that  */
                    /* has a limit on the copies in play (the        */
                    /* WCCITOWN ownership record is deleted)         */
                    remove_logical_from_user(itm,plr->userid);
                    if (itm->destroy == 0) {
                         /* drop it in the room, or along the trail  */
                         /* when the room has no space (both return  */
                         /* nonzero when the item was placed); if    */
                         /* neither works, the item is lost          */
                         if (dispose_of_item_in_room(plr->room,
                              plr->map,plr->items[i],
                              plr->itemuses[i]) == 0) {
                              if (dispose_of_item_in_trail(
                                   plr->items[i],plr->itemuses[i],
                                   plr) == 0) {
                                   prf("Your %s has returned to its "
                                       "rightful place.\r",itm->name);
                                   tell_user(unum);
                                   /* on the developers' own BBS   */
                                   /* (devmode) also log it as an  */
                                   /* internal error (no user is   */
                                   /* blamed: -1)                  */
                                   if (devmode) {
                                        internal_error(spr(
                                             "Failed to drop %s%s in "
                                             "%d/%d",itm->limit == 0
                                             ? "" : "limited ",
                                             itm->name,(int)plr->room,
                                             (int)plr->map),-1);
#else
          plr->runic=plr->platinum=plr->silver=plr->gold=plr->copper=0L;
          /* drop the inventory                                            */
          for (i=0 ; i < NINVITEMS ; i++) {
               if (plr->items[i] != 0) {
                    itm=get_item_data(plr->items[i]);
                    if (itm != NULL) {
                         /* remember the item's "Death text block"        */
                         /* number, run at the end.  (sic) Every item     */
                         /* overwrites it, so only the last item carried  */
                         /* counts: a later item without the ability sets */
                         /* it back to 0 (evidently not intended)         */
                         deathtext=get_item_ability_value(ABL_DEATHTEXT,0L,
                              itm);
                         /* loyal and major-cursed items stay, unless     */
                         /* this is the last life or a full suicide; the  */
                         /* inventory slot is left as it is (the weight   */
                         /* is recounted below)                           */
                         if (plr->lives != 1
                          && !(plr->status&ST_SUICIDE)
                          && (item_has_ability(ABL_LOYALITEM,0L,itm)
                           || item_has_ability(ABL_MAJORCURSE,0L,itm))) {
                              continue;
                         }
                         /* he no longer holds this copy of an item that  */
                         /* has a limit on the copies in play (the        */
                         /* WCCITOWN ownership record is deleted)         */
                         remove_logical_from_user(itm,plr->userid);
                         if (itm->destroy == 0) {
                              /* drop it in the room, or along the trail  */
                              /* when the room has no space (both return  */
                              /* nonzero when the item was placed); if    */
                              /* neither works, the item is lost          */
                              if (dispose_of_item_in_room(plr->room,
                                   plr->map,plr->items[i],
                                   plr->itemuses[i]) == 0) {
                                   if (dispose_of_item_in_trail(
                                        plr->items[i],plr->itemuses[i],
                                        plr) == 0) {
                                        prf("Your %s has returned to its "
                                            "rightful place.\r",itm->name);
                                        tell_user(unum);
                                        /* on the developers' own BBS   */
                                        /* (devmode) also log it as an  */
                                        /* internal error (no user is   */
                                        /* blamed: -1)                  */
                                        if (devmode) {
                                             internal_error(spr(
                                                  "Failed to drop %s%s in "
                                                  "%d/%d",itm->limit == 0
                                                  ? "" : "limited ",
                                                  itm->name,(int)plr->room,
                                                  (int)plr->map),-1);
                                        }
#endif
                                   }
                              }
                         }
#ifndef GCWINNT
                         else {
                              /* the item is set to be destroyed on death */
                              prf("Your %s has returned to its rightful "
                                  "place.\r",itm->name);
                              tell_user(unum);
                         }
                         /* the slot is empty now                        */
                         plr->items[i]=0L;
                         plr->itemuses[i]=NO_CHARGES;
#endif
                    }
                    else {
#ifdef GCWINNT
                         /* the item is set to be destroyed on death */
                         prf("Your %s has returned to its rightful "
                             "place.\r",itm->name);
                         tell_user(unum);
#else
                         /* the item is missing from the item file:       */
                         /* report it and empty the slot.  (sic) The long */
                         /* item number is passed for %d, so only its low */
                         /* word is shown                                  */
                         internal_error(spr("Sui:Item %d not found",
                              plr->items[i]),unum);
                         plr->items[i]=0L;
                         plr->itemuses[i]=NO_CHARGES;
#endif
                    }
#ifdef GCWINNT
                    /* the slot is empty now                        */
                    plr->items[i]=0L;
                    plr->itemuses[i]=NO_CHARGES;
               }
               else {
                    /* the item is missing from the item file:       */
                    /* report it and empty the slot.  (sic) The long */
                    /* item number is passed for %d, so only its low */
                    /* word is shown                                  */
                    internal_error(spr("Sui:Item %d not found",
                         plr->items[i]),unum);
                    plr->items[i]=0L;
                    plr->itemuses[i]=NO_CHARGES;
#endif
               }
          }
#ifdef GCWINNT
     }
     /* drop the keys the same way (every key is dropped: loyal and  */
     /* cursed keys are not kept, and keys have no death text block) */
     for (i=0 ; i < NKEYS ; i++) {
          if (plr->keys[i] != 0) {
               itm=get_item_data(plr->keys[i]);
               if (itm != NULL) {
                    remove_logical_from_user(itm,plr->userid);
                    if (itm->destroy == 0) {
                         /* in the room, else along the trail, else  */
                         /* lost, as for the inventory above         */
                         if (dispose_of_item_in_room(plr->room,
                              plr->map,plr->keys[i],
                              plr->keyuses[i]) == 0) {
                              if (dispose_of_item_in_trail(
                                   plr->keys[i],plr->keyuses[i],
                                   plr) == 0) {
                                   prf("Your %s has returned to its "
                                       "rightful place.\r",itm->name);
                                   tell_user(unum);
                                   if (devmode) {
                                        internal_error(spr(
                                             "Failed to drop %s%s in "
                                             "%d/%d",itm->limit == 0
                                             ? "" : "limited ",
                                             itm->name,(int)plr->room,
                                             (int)plr->map),-1);
#else
          /* drop the keys the same way (every key is dropped: loyal and  */
          /* cursed keys are not kept, and keys have no death text block) */
          for (i=0 ; i < NKEYS ; i++) {
               if (plr->keys[i] != 0) {
                    itm=get_item_data(plr->keys[i]);
                    if (itm != NULL) {
                         remove_logical_from_user(itm,plr->userid);
                         if (itm->destroy == 0) {
                              /* in the room, else along the trail, else  */
                              /* lost, as for the inventory above         */
                              if (dispose_of_item_in_room(plr->room,
                                   plr->map,plr->keys[i],
                                   plr->keyuses[i]) == 0) {
                                   if (dispose_of_item_in_trail(
                                        plr->keys[i],plr->keyuses[i],
                                        plr) == 0) {
                                        prf("Your %s has returned to its "
                                            "rightful place.\r",itm->name);
                                        tell_user(unum);
                                        if (devmode) {
                                             internal_error(spr(
                                                  "Failed to drop %s%s in "
                                                  "%d/%d",itm->limit == 0
                                                  ? "" : "limited ",
                                                  itm->name,(int)plr->room,
                                                  (int)plr->map),-1);
                                        }
#endif
                                   }
                              }
                         }
#ifndef GCWINNT
                         else {
                              prf("Your %s has returned to its rightful "
                                  "place.\r",itm->name);
                              tell_user(unum);
                         }
                         /* empty the key slot                           */
                         plr->keys[i]=0L;
                         plr->keyuses[i]=KEY_EMPTY;
#endif
                    }
                    else {
#ifdef GCWINNT
                         prf("Your %s has returned to its rightful "
                             "place.\r",itm->name);
                         tell_user(unum);
                    }
                    /* empty the key slot                           */
                    }
                    else {
#else
                         /* (sic) the long key number is passed for %d    */
#endif
                         internal_error(spr("Sui:Key %d not found",
                              plr->keys[i]),unum);
#ifndef GCWINNT
                         plr->keys[i]=0L;
                         plr->keyuses[i]=KEY_EMPTY;
#endif
                    }
#ifdef GCWINNT
                    plr->keys[i]=0L;
                    plr->keyuses[i]=KEY_EMPTY;
          }
     }
     /* clear the marks of the worn items and take their abilities   */
     /* away (extra hit points, spells they taught).  Worn items are  */
     /* also listed in the inventory, so the loop above has already   */
     /* dealt with the items themselves (inferred from the           */
     /* inventory display, LJNDISP).  A loyal or cursed item that     */
     /* stayed in the inventory is therefore no longer worn.  The     */
     /* call does nothing for an item that cannot be found.           */
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] != 0) {
               itm=get_item_data(plr->worn[i]);
               unequip_apply_item_abilities(unum,plr,itm);
          }
          plr->worn[i]=0L;
          plr->wornuses[i]=NO_CHARGES;
     }
     /* and the wielded weapon, the same way                          */
     if (plr->weapon != 0) {
          itm=get_item_data(plr->weapon);
          unequip_apply_item_abilities(unum,plr,itm);
     }
     plr->weapon=plr->spareweapon=0L;   /* (cleared with the weapon)    */
     /* nothing is carried any more (a surviving character gets the  */
     /* weight of kept loyal items back from update_weight_carried   */
     /* below)                                                        */
     plr->wgt=0;
     /* end every spell that is on the character: free its slot,     */
     /* then let the spell finish properly (its ending message and   */
     /* effects, with the value it was cast with)                    */
     for (i=0 ; i < NSPELLCAST ; i++) {
          if (plr->spells[i] != 0) {
               power=plr->spellvals[i];
               spl=get_spell_data(plr->spells[i]);
               plr->spells[i]=0;
               plr->spellvals[i]=0;
               plr->spellrnds[i]=0;
               if (spl != NULL) {
                    /* last argument (chain) 0: end it as "Terminate */
                    /* Spell" does, not as "Remove spell" does, so   */
                    /* no follow-up "Cast on ending" spell is cast   */
                    perform_spell_termination_player_upkeep(unum,plr,spl,
                         power,0);
#endif
               }
          }
#ifdef GCWINNT
     }
     plr->poison=0;           /* and no longer poisoned               */
     /* last life, or a full suicide: the character is deleted.      */
     /* (Inferred oddity: this tests lives <= 1 but the loyal-item   */
     /* test above tests lives != 1, so a character shown with 0     */
     /* lives, if there could be one, would keep its loyal items     */
     /* and be deleted all the same.)                                */
     if ((plr->status&ST_SUICIDE) || plr->lives <= 1) {
          /* the character is gone for good: keep what carries over  */
          /* to the next character, then delete it                   */
          save_evil_points(unum);
          plr->deathdate=today();
          /* keep some experience only when the player chose that    */
          /* setting and the sysop allows it (option KEEPEXP)        */
          save_permanent_info(unum,(plr->settings&PS_KEEPEXP)
               ? (keepexp ? 1 : 0) : 0);
          /* take the character off the experience top list          */
          remove_reroll(unum);
          if (plr->gang[0] != '\0') {
               remove_from_gang(unum,plr->gang);
#else
          /* clear the marks of the worn items and take their abilities   */
          /* away (extra hit points, spells they taught).  Worn items are  */
          /* also listed in the inventory, so the loop above has already   */
          /* dealt with the items themselves (inferred from the           */
          /* inventory display, LJNDISP).  A loyal or cursed item that     */
          /* stayed in the inventory is therefore no longer worn.  The     */
          /* call does nothing for an item that cannot be found.           */
          for (i=0 ; i < NWORN ; i++) {
               if (plr->worn[i] != 0) {
                    itm=get_item_data(plr->worn[i]);
                    unequip_apply_item_abilities(unum,plr,itm);
               }
               plr->worn[i]=0L;
               plr->wornuses[i]=NO_CHARGES;
#endif
          }
#ifdef GCWINNT
          /* nobody follows him any more and he leaves any group;     */
          /* -1 means every follower                                  */
          stop_following(unum,-1);
          /* his bank books are deleted                               */
          remove_users_bankbooks(unum);
          /* delete the WCCUSERS record, then wipe the in-memory copy */
          delete_player(unum);
          clear_player(unum);
          /* leave the split-screen game display                      */
          end_screen_mode(unum);
          prf(ANSI_LTREDBLK);
          /* with the setting SYS_LOG_DEATHS at 1, record it in the  */
          /* activity log.  (sic) clear_player() above zeroed the    */
          /* whole record, which is the very memory plr points to,   */
          /* so firstname is empty here and the logged name is       */
          /* blank.  The log call evidently belonged before the wipe */
          if (logdeaths == 1) {
               MMLog("User %s has rerolled.\r\n",plr->firstname);
#else
          /* and the wielded weapon, the same way                          */
          if (plr->weapon != 0) {
               itm=get_item_data(plr->weapon);
               unequip_apply_item_abilities(unum,plr,itm);
#endif
          }
#ifdef GCWINNT
          prf("\rAfter a long thought, you take your own life\r");
          prf(ANSI_NORMAL);
          /* back to the main menu                                    */
          prf_menu(unum);
          prf(ANSI_NORMAL);
#else
          plr->weapon=plr->unk_0x61b=0L;   /* (cleared with the weapon)    */
          /* nothing is carried any more (a surviving character gets the  */
          /* weight of kept loyal items back from update_weight_carried   */
          /* below)                                                        */
          plr->wgt=0;
          /* end every spell that is on the character: free its slot,     */
          /* then let the spell finish properly (its ending message and   */
          /* effects, with the value it was cast with)                    */
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    power=plr->spellvals[i];
                    spl=get_spell_data(plr->spells[i]);
                    plr->spells[i]=0;
                    plr->spellvals[i]=0;
                    plr->spellrnds[i]=0;
                    if (spl != NULL) {
                         /* last argument (chain) 0: end it as "Terminate */
                         /* Spell" does, not as "Remove spell" does, so   */
                         /* no follow-up "Cast on ending" spell is cast   */
                         perform_spell_termination_player(unum,plr,spl,
                              power,0);
                    }
               }
          }
          plr->poison=0;           /* and no longer poisoned               */
          /* last life, or a full suicide: the character is deleted.      */
          /* (Inferred oddity: this tests lives <= 1 but the loyal-item   */
          /* test above tests lives != 1, so a character shown with 0     */
          /* lives, if there could be one, would keep its loyal items     */
          /* and be deleted all the same.)                                */
          if ((plr->status&ST_SUICIDE) || plr->lives <= 1) {
               /* the character is gone for good: keep what carries over  */
               /* to the next character, then delete it                   */
               save_evil_points(unum);
               plr->deathdate=today();
               /* keep some experience only when the player chose that    */
               /* setting and the sysop allows it (option KEEPEXP)        */
               save_permanent_info(unum,(plr->settings&PS_KEEPEXP)
                    ? (keepexp ? 1 : 0) : 0);
               /* take the character off the experience top list          */
               remove_reroll(unum);
               if (plr->gang[0] != '\0') {
                    remove_from_gang(unum,plr->gang);
               }
               /* nobody follows him any more and he leaves any group;     */
               /* -1 means every follower                                  */
               stop_following(unum,-1);
               /* his bank books are deleted                               */
               remove_users_bankbooks(unum);
               /* delete the WCCUSERS record, then wipe the in-memory copy */
               delete_player(unum);
               clear_player(unum);
               /* leave the split-screen game display                      */
               end_screen_mode(unum);
               prf(ANSI_LTREDBLK);
               /* with the setting SYS_LOG_DEATHS at 1, record it in the  */
               /* activity log.  (sic) clear_player() above zeroed the    */
               /* whole record, which is the very memory plr points to,   */
               /* so firstname is empty here and the logged name is       */
               /* blank.  The log call evidently belonged before the wipe */
               if (logdeaths == 1) {
                    mmlog("User %s has rerolled.\r\n",plr->firstname);
               }
               prf("\rAfter a long thought, you take your own life\r");
               prf(ANSI_NORMAL);
               /* back to the main menu                                    */
               prf_menu(unum);
               prf(ANSI_NORMAL);
               tell_user(unum);
               return(1);
          }
          /* one life fewer: recount the load (loyal and cursed items    */
          /* that were kept still weigh something), then lose the life    */
          update_weight_carried(plr,unum);
          plr->lives--;
          /* turn the channel's normal echo back on: when the player has  */
          /* a suicide password, cmd_suicide() read it with the secret    */
          /* echo of echsec(); echonu() undoes that (harmless otherwise)  */
          echonu(unum);
          prf(ANSI_LTREDBLK);
          if (logdeaths == 1) {
               mmlog("User %s has committed suicide.\r\n",plr->firstname);
          }
          prf("\rAfter a long thought, you take your own life.\r");
          prf("You now have %d lives remaining.\r",plr->lives);
#endif
          tell_user(unum);
#ifdef GCWINNT
          return(1);
     }
     /* one life fewer: recount the load (loyal and cursed items    */
     /* that were kept still weigh something), then lose the life    */
     update_weight_carried(plr,unum);
     plr->lives--;
     /* turn the channel's normal echo back on: when the player has  */
     /* a suicide password, cmd_suicide() read it with the secret    */
     /* echo of echsec(); echonu() undoes that (harmless otherwise)  */
     echonu(unum);
     prf(ANSI_LTREDBLK);
     if (logdeaths == 1) {
          MMLog("User %s has committed suicide.\r\n",plr->firstname);
     }
     prf("\rAfter a long thought, you take your own life.\r");
     prf("You now have %d lives remaining.\r",plr->lives);
     tell_user(unum);
     prf(ANSI_CLRLINE);
     prf("%s took their own life!\r",plr->firstname);
     /* everyone else in the room hears it (blinded players too),   */
     /* followed by their prompt; -1 excludes no second player        */
     tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
          TELL_PROMPT,TELL_NOCOLOR);
     /* back to full strength in the reincarnation room              */
     plr->hp=plr->maxhp;
     plr->mana=plr->maxmana;
     plr->map=newmap;
     plr->room=newroom;
     /* work out the derived stats again, keeping the hit points and */
     /* mana just set                                                 */
     calculate_secondary_stats(unum,CALC_KEEPCURRENT);
     /* run the death text block of the items carried, if any (see   */
     /* the (sic) note on deathtext above)                            */
     if (deathtext != 0) {
          perform_text_block_as_special_command(unum,deathtext);
#else
          prf(ANSI_CLRLINE);
          prf("%s took their own life!\r",plr->firstname);
          /* everyone else in the room hears it (blinded players too),   */
          /* followed by their prompt; -1 excludes no second player        */
          tell_room(plr->map,plr->room,unum,-1,TRN_ALWAYS,TRB_ALL,
               TELL_PROMPT,TELL_NOCOLOR);
          /* back to full strength in the reincarnation room              */
          plr->hp=plr->maxhp;
          plr->mana=plr->maxmana;
          plr->map=newmap;
          plr->room=newroom;
          /* work out the derived stats again, keeping the hit points and */
          /* mana just set                                                 */
          calculate_secondary_stats(unum,CALC_KEEPCURRENT);
          /* run the death text block of the items carried, if any (see   */
          /* the (sic) note on deathtext above)                            */
          if (deathtext != 0) {
               perform_text_block_as_special_co(unum,deathtext);
          }
#endif
     }
     return(0);
}

/*
Recounts the weight a character carries and puts the use counts (charges)
of the inventory items and keys back in order.  Called when a character is
loaded (load_player() in LJNUTIL), after a kill (check_kill_user(), also
LJNUTIL) and by commit_suicide().  For every item and key:
  * an item that cannot be found in the item file is removed (and the
    problem reported through internal_error());
  * its weight is added to the character's load;
  * the use count is set to the item's charges when it is negative or
    higher than the item allows, set to -1 ("no charges") for items that
    have none, and set to 1 when it has run down to 0 on an item that
    is not kept once its charges are gone (a use count of 0 would mean
    the item should already have been used up and discarded; inferred).
Finally the encumbrance percentage is worked out again (that count adds
the weight of the coins carried to the load recounted here).  The character
is changed in memory only: this function saves nothing.
*/
void EXPORT
update_weight_carried(             /* recount load and repair item charges */
struct player *plr,                /*   the character                      */
int unum)                          /*   its channel (for error reports)    */
{
     int i;
     struct item *itm;

     plr->wgt=0;
     /* the inventory                                                      */
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] != 0) {
               itm=get_item_data(plr->items[i]);
               if (itm != NULL) {
                    plr->wgt+=itm->weight;
                    /* repair the use count; these tests go in order and  */
                    /* only the first one that applies is used.  The item */
                    /* has no charges when its charges are -1             */
                    if (itm->charges != NO_CHARGES && plr->itemuses[i] < 0) {
                         /* an item with charges but no valid count: full */
                         plr->itemuses[i]=itm->charges;
                    }
                    else if (itm->charges == NO_CHARGES
                          && plr->itemuses[i] != NO_CHARGES) {
                         /* an item without charges must not have a count */
                         plr->itemuses[i]=NO_CHARGES;
                    }
                    else if (plr->itemuses[i] > itm->charges) {
                         /* more uses than a new item has: cut back      */
                         plr->itemuses[i]=itm->charges;
                    }
                    else if (itm->charges != NO_CHARGES
                          && plr->itemuses[i] == 0
                          && !itm->retain) {
                         /* run down to 0 but not a kept item: 1 use     */
                         plr->itemuses[i]=1;
                    }
               }
               else {
                    /* the item is missing from the item file: report it  */
                    /* and empty the slot (the misspelling "udpate" is    */
                    /* the original's)                                    */
                    internal_error(spr("udpate_weight: Item not found: %d",
                         (int)plr->items[i]),unum);
                    plr->items[i]=0L;
                    plr->itemuses[i]=NO_CHARGES;
               }
          }
     }
     /* the keys, the same way (-2 marks an empty key slot, inferred)      */
     for (i=0 ; i < NKEYS ; i++) {
          if (plr->keys[i] != 0) {
               itm=get_item_data(plr->keys[i]);
               if (itm != NULL) {
                    plr->wgt+=itm->weight;
                    if (itm->charges != NO_CHARGES && plr->keyuses[i] < 0) {
                         plr->keyuses[i]=itm->charges;
                    }
                    else if (itm->charges == NO_CHARGES
                          && plr->keyuses[i] != NO_CHARGES) {
                         plr->keyuses[i]=NO_CHARGES;
                    }
                    else if (plr->keyuses[i] > itm->charges) {
                         plr->keyuses[i]=itm->charges;
                    }
                    else if (itm->charges != NO_CHARGES
                          && plr->keyuses[i] == 0
                          && !itm->retain) {
                         plr->keyuses[i]=1;
                    }
               }
               else {
                    plr->keys[i]=0L;
                    plr->keyuses[i]=KEY_EMPTY;
                    /* (sic) the slot is cleared before the report, so    */
                    /* the key number shown is always 0                    */
                    internal_error(spr("udpate_weight: Key not found: %d",
                         (int)plr->keys[i]),unum);
               }
          }
     }
     /* work out how heavily loaded he is (percent of what he can carry)  */
     /* and store it in the record; -1 means "use the record given"       */
     get_encumbrance_percent(-1,plr);
}

/*
Gives a character experience from a quest, i.e. from the "addexp" clause
of a text block (perform_matched_action() in LJNSPEC, its only caller,
which always passes show as 0, so the player is told nothing there).
Since version 1.11 the experience is kept in two parts, expbil (billions)
and exprem (the rest, below a billion).  Only a character already on that
system (PF_NEWEXP set) is credited; for an old-style character nothing is
added.  When show is set, the player sees "You gain N experience." and a
new prompt (even if nothing was added, see below).

The "Your experience has not been restructured" warning for old-style
characters was meant to be shown but never is: see the (sic) note below.
The character is changed in memory only: this function saves nothing.
*/
void EXPORT
#ifdef GCWINNT
add_quest_exp(                     /* give a character quest experience    */
int unum,                          /*   channel of the player              */
int exp,                 /*   experience points to add           */
char show)                         /*   1 = tell the player                */
#else
add_quest_exp(                     /* give a character quest experience    */
int unum,                          /*   channel of the player              */
unsigned long exp,                 /*   experience points to add           */
char show)                         /*   1 = tell the player                */
#endif
{
     struct player *plr;
     unsigned long billion;
#ifndef GCWINNT

#endif
     plr=get_player(unum);
     billion=BILLION;
     if (plr == NULL) {
          return;
     }
     /* (sic) "!plr->flags&PF_NEWEXP" is (!plr->flags)&0x2000, which is   */
     /* always 0, so this warning is never shown; the test below with     */
     /* the intended meaning only skips the update                        */
     if (!plr->flags&PF_NEWEXP) {
          prf(ANSI_CLRLINE);
          prf("Your experience has not been restructured for the new "
              "system.\r");
          prf("Please exit and re-enter The Realm. This should restructure "
              "your experience points.\r");
#ifdef GCWINNT
          tell_user(unum);
          return;
#endif
     }
     else {
          if (plr->flags&PF_NEWEXP) {
               /* carry whole billions into expbil, the rest into exprem  */
               while (exp >= billion) {
                    exp=exp-billion;
                    plr->expbil++;
               }
               plr->exprem+=exp;
               /* the remainder may have passed a billion: carry again    */
               if (plr->exprem >= billion) {
                    plr->exprem-=billion;
                    plr->expbil++;
               }
          }
          if (!show) {
               return;
          }
          /* tell the player, then show the prompt again.  (sic) exp has  */
          /* lost its billions in the loop above, so a gift of a billion  */
          /* or more is shown short                                       */
          prf(ANSI_CLRLINE);
          prf("You gain %s experience.\r",spr("%ld",exp));
          prf_prompt(unum);
     }
     tell_user(unum);
}
