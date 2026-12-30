/***************************************************************************
 *                                                                         *
 *   LJNFIND.C                                                             *
 *                                                                         *
 *   Target lookup: turns the name a player typed after a command into     *
 *   the thing it means.  find_action_target() searches, in order, the     *
 *   monsters in the player's room, the players in that room, the          *
 *   player's inventory, the items on the room floor and the player's      *
 *   spell book (each only when the caller's flags ask for it), reports    *
 *   which kind of thing it found, and offers each candidate to the        *
 *   "which one did you mean?" list so that a name that fits more than     *
 *   one thing can be reported to the player.  find_any_action_target()    *
 *   is the variant that looks for a player or a monster anywhere in the   *
 *   game, and find_item_in_inventory(), find_item_in_room() and           *
 *   find_spell_in_spellbook() are the single-kind searches.  The          *
 *   monster, inventory and spell searches also drop trailing words of     *
 *   the input until a name matches ("cast magic missile goblin" finds     *
 *   the spell).  The command handlers (attack, look, rob, follow, drag,   *
 *   invite, aid, ask, cast, sell, wear, ...) call these before they act.  *
 *   With SYSOP DEBUG on, find_action_target() and                         *
 *   find_item_in_inventory() also show what they found on the screen.     *
 *                                                                         *
 ***************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
What the callers ask find_action_target() and find_item_in_inventory()
to search (their flags argument).  What each bit means is read from the
way the code tests it (31:0077-0837 and 31:0B57-0CDA) and from the debug
texts.  SRCH_MONSTERS, SRCH_USERS, SRCH_INVENTORY and SRCH_FLOOR are the
names LJNACTS.C uses for the same bits; the other names are ours.
*/
#define SRCH_MONSTERS  0x0001      /* active monsters in the room          */
#define SRCH_USERS     0x0002      /* players in the room                  */
#define SRCH_INVENTORY 0x0004      /* anything the player carries          */
#define SRCH_UNWORN    0x0008      /*   only carried items not in use      */
#define SRCH_FLOOR     0x0010      /* items in the room                    */
#define SRCH_SPELLS    0x0020      /* spells in the player's spell book    */
#define SRCH_WORN      0x0040      /*   only items in use (worn, readied   */
                                   /*   light, wielded weapon)             */
#define SRCH_NOTSELF   0x0080      /* players: leave out the searcher      */
#define SRCH_FOOD      0x0100      /* inventory: food only                 */
#define SRCH_DRINK     0x0200      /* inventory: drinks only               */
#define SRCH_LIGHT     0x0400      /* inventory: light sources only        */
#define SRCH_CHARMLAST 0x0800      /* monsters: charmed ones in a second   */
                                   /*   pass, after all the others         */

/*
What find_action_target() found (its *type result).  LJNACTS.C and
LJNCMDA.C use the same values under the same names.
*/
#define FTT_NONE       0x00        /* nothing matched the name             */
#define FTT_USER       0x01        /* a player (the id is a channel)       */
#define FTT_MONSTER    0x02        /* an active monster                    */
#define FTT_FLOOR      0x04        /* an item in the room                  */
#define FTT_INVENTORY  0x08        /* an item the player carries           */
#define FTT_SPELL      0x10        /* a spell in the player's spell book   */
#define FTT_MULTIPLE   0x20        /* added when more than one matched     */

#define MAXPASSES      50          /* most searches while dropping words   */
                                   /*   from the end of the input          */

/*
This file has no variables of its own.  Its data segment (seg74, 0x17A
bytes) holds nothing but its string literals: the SYSOP DEBUG texts the
searches print and the error-log texts they report with internal_error()
("find result: %d/%d/%d\r" at seg74:0000 through "find item result:
%d/%d\r" at seg74:0161).  Every function here is public (all five are
exported, @575 to @579), so there are no STATIC prototypes and no
function-static variables.
*/

/*
The general target search behind most commands that act on something:
attack, look, track, rob, follow, drag, invite, uninvite, aid, ask,
greet, forgive, use, cast, give and the social actions (20 call sites).
It turns the name the player typed into the thing it means.  The caller
says in flags (SRCH_xxx) which kinds of thing to look for, and they are
tried in this order:

  SRCH_MONSTERS   the active monsters in the room (*type FTT_MONSTER).
                  With SRCH_CHARMLAST as well, the monsters that are not
                  charmed (AMF_CHARMED) are searched first and the charmed
                  ones only in a second pass.
  SRCH_USERS      the players in the room (*type FTT_USER).  With
                  SRCH_NOTSELF the searching player is left out.  A hidden
                  player can be named only by himself or by a searcher who
                  can see hidden things (ST_SEEHIDDEN).
  SRCH_INVENTORY  what the player carries (*type FTT_INVENTORY); also
                  SRCH_UNWORN or SRCH_WORN, see find_item_in_inventory().
  SRCH_FLOOR      the items in the room (*type FTT_FLOOR), see
                  find_item_in_room().
  SRCH_SPELLS     the spells in the player's spell book (*type FTT_SPELL),
                  see find_spell_in_spellbook().

Names are compared with h_ljnsame(), which accepts an abbreviation of any
word of the name (see LJNUTIL.C).  Each candidate is counted in *count and
offered to the "which one did you mean?" list (add_multiple_option(); the
caller decides afterwards whether the player sees that list).  A name
given in full (sameas()) ends the search at once; for a monster that holds
only before any word has been dropped.  When the searches end with more
than one candidate, FTT_MULTIPLE is added to *type, except when the last
kind found was a monster (why monsters are left out is not known).

The monster search drops trailing words of the input one at a time and
searches again (so "attack orc fiercely" finds the orc), and puts them
back afterwards.  Because its stop flag is never set (see the (sic) in
the code), it goes on dropping words after a partial match too, until a
full name matches, one word is left or MAXPASSES passes were made; a
monster that fits on several passes is counted, and offered to the list,
on each.  The player search looks at the first word only.

Quirks of the floor search, kept as they are (CONFIRMED by reading the
code).  find_item_in_room() remembers a partial match only when *count
was 0 on entry, so after a monster, player or inventory candidate has
been counted a floor item is returned only for its exact name (or when it
is hidden but revealed or ungettable).  And a hidden item that fits but
stays hidden still makes *hidden true, so a visible item that matched
partly in the same search is dropped here as well when it can be picked
up.  In both cases the items are still counted in *count.

Returns the thing found: an active monster number, a channel number, an
item number or a spell number (*type says which), or 0 when nothing
matched or an argument was missing.  With several candidates it comes
from the last kind that found any: the first monster that fitted, the
last player, or the item or spell the item and spell searches chose.  A
player on channel 0 comes back as 0 as well; only *type tells him from
"nothing".  *extra is only cleared (nothing sets it).  While SYSOP DEBUG is
on (uflags[usrnum].debug not 0) every return also shows the result as
"find result: count/type/number" on the current user's screen.
*/
long EXPORT
find_action_target(                /* find what a typed name refers to     */
long room,                         /*   room to search                     */
long map,                          /*   map of that room                   */
char *name,                        /*   the text the player typed          */
int *type,                         /*   out: what kind of thing was found  */
int *extra,                        /*   out: always set to 0               */
int *count,                        /*   out: number of candidates found    */
unsigned flags)                    /*   what to search, see above          */
{
     struct actmon *mon;           /* the monster being looked at          */
     long found;                   /* result: monster, channel, item, spell */
     int i;                        /* room monster slot, or channel number */
     struct room *rm;              /* the room being searched              */
     struct item *itm;             /* item returned by a sub-search        */
     struct spell *spl;            /* spell returned by the spell search   */
     struct player *vplr;          /* the other player being looked at     */
     struct player *plr;           /* the searching player                 */
     int charges;                  /* the item and spell searches fill in  */
     char hidden;                  /*   these too; only hidden and         */
     int words;                    /*   revealed (floor items) are used    */
     char slot;                    /*   here, the rest are thrown away     */
     char revealed;
     int passes;                   /* word-dropping passes made so far     */
     char done;                    /* stop flag of the monster passes      */
     char cnt;                     /* words cut off the input; in the      */
                                   /*   player search, the character that  */
                                   /*   the cut replaced                   */
#ifdef GCWINNT
     char *cp;                /* cursor in the input (huge pointer)   */
#else
     char huge *cp;                /* cursor in the input (huge pointer)   */
#endif

     found=0L;
     rm=get_room_data(room,map);    /* the room's record (cached)          */

     /* every pointer argument is required, or nothing is found */
     if (type == NULL) {
          return(0L);
     }
     *type=FTT_NONE;
     if (name == NULL || rm == NULL || extra == NULL || count == NULL) {
          return(0L);
     }
     *extra=0;
     *count=0;

     /*
     Step 1, SRCH_MONSTERS: the active monsters in the room.  Each pass
     looks at every monster slot of the room; passes after the first work
     on a shorter input (see below).
     */
     if (flags&SRCH_MONSTERS) {
          passes=0;
          done=0;
          cnt=0;                   /* words cut off the input so far       */
          do {
               passes++;
               for (i=0 ; i < NROOMMONS ; i++) {
                    if (rm->monsters[i] != 0L) {
                         mon=get_monster_data(rm->monsters[i]);
                         if (mon != NULL) {
                              /*
                              With SRCH_CHARMLAST, charmed monsters wait
                              for the second pass below.
                              */
                              if (!(flags&SRCH_CHARMLAST)
                               || !(mon->flags&AMF_CHARMED)) {
                                   if (h_ljnsame(name,mon->name)) {
                                        /*
                                        (sic) The stop flag is cleared
                                        where it was evidently meant to be
                                        set, so a partial match does not
                                        end the word dropping (inferred).
                                        */
                                        done=0;
                                        *type=FTT_MONSTER;
                                        /* the first fit is the answer */
                                        if (*count == 0) {
                                             found=mon->number;
                                        }
                                        (*count)++;
                                        /*
                                        The full name, before any words
                                        were dropped, is an exact match
                                        and ends the search.
                                        */
                                        if (cnt == 0
                                         && sameas(name,mon->name)) {
                                             if (uflags[usrnum].debug) {
                                                  prf("find result: "
                                                      "%d/%d/%d\r",*count,
                                                      *type,(int)found);
                                                  tell_user(usrnum);
                                             }
                                             return(mon->number);
                                        }
                                        add_multiple_option(mon->name);
                                   }
                              }
                         }
                         else {
                              /*
                              The room lists a monster that is not in
                              memory: report it in the error log and drop
                              it from the room (rm->changed marks the room
                              record to be saved).
                              */
                              internal_error(spr("f_nomon %d/%d (%d) ",
                                   (int)rm->roomnum,(int)rm->mapnum,
                                   (int)rm->monsters[i]),usrnum);
                              rm->changed=1;
                              rm->monsters[i]=0L;
                         }
                    }
               }
               /*
               Cut off the last word of the input (end the text at the
               blank before it) and search again.  The cuts are undone
               below.
               */
               if (!done) {
                    cp=lastwd(name);
#ifdef GCWINNT
                    if (cp != NULL && cp != (char *)name) {
#else
                    if (cp != NULL && cp != (char huge *)name) {
#endif
                         cp[-1]='\0';
                         cnt++;
                    }
               }
#ifdef GCWINNT
          } while (!done && cp != (char *)name && passes < MAXPASSES);
#else
          } while (!done && cp != (char huge *)name && passes < MAXPASSES);
#endif
          /* put the dropped words back: each cut becomes a space again */
          for (cp=name ; cnt != 0 ; cnt--) {
               while (*cp != '\0') {
                    cp++;
               }
               *cp=' ';
          }

          /*
          SRCH_CHARMLAST: a second pass, the same way, for the charmed
          monsters only (done is always 0 here, see above).  The only
          differences are the AMF_CHARMED test and the error text.
          */
          if ((flags&SRCH_CHARMLAST) && !done) {
               passes=0;
               done=0;
               cnt=0;
               do {
                    passes++;
                    for (i=0 ; i < NROOMMONS ; i++) {
                         if (rm->monsters[i] != 0L) {
                              mon=get_monster_data(rm->monsters[i]);
                              if (mon != NULL) {
                                   if (mon->flags&AMF_CHARMED) {
                                        if (h_ljnsame(name,mon->name)) {
                                             done=0;     /* (sic) as above */
                                             *type=FTT_MONSTER;
                                             if (*count == 0) {
                                                  found=mon->number;
                                             }
                                             (*count)++;
                                             /* full name: done, as above */
                                             if (cnt == 0
                                              && sameas(name,mon->name)) {
                                                  if (uflags[usrnum].debug) {
                                                       prf("find result: "
                                                           "%d/%d/%d\r",
                                                           *count,*type,
                                                           (int)found);
                                                       tell_user(usrnum);
                                                  }
                                                  return(mon->number);
                                             }
                                             add_multiple_option(mon->name);
                                        }
                                   }
                              }
                              else {
                                   /*
                                   Monster not in memory: report it and drop
                                   it as above (the text "fc_nomon" is
                                   probably "find, charmed pass" (inferred)).
                                   */
                                   internal_error("fc_nomon",usrnum);
                                   rm->changed=1;
                                   rm->monsters[i]=0L;
                              }
                         }
                    }
                    /* cut off the last word and try again, as above */
                    if (!done) {
                         cp=lastwd(name);
#ifdef GCWINNT
                         if (cp != NULL && cp != (char *)name) {
#else
                         if (cp != NULL && cp != (char huge *)name) {
#endif
                              cp[-1]='\0';
                              cnt++;
                         }
                    }
#ifdef GCWINNT
               } while (!done && cp != (char *)name
                     && passes < MAXPASSES);
#else
               } while (!done && cp != (char huge *)name
                     && passes < MAXPASSES);
#endif
               /* put the dropped words back, as above */
               for (cp=name ; cnt != 0 ; cnt--) {
                    while (*cp != '\0') {
                         cp++;
                    }
                    *cp=' ';
               }
          }
     }

     /* Step 2, SRCH_USERS: the players in the room */
     if (flags&SRCH_USERS) {
          plr=get_player(usrnum);  /* the searcher, for See Hidden         */
          /*
          Only the first word can name a player: end the text after it for
          the search (cnt keeps the character that was there).  With
          nothing after the first word there is nothing to undo.
          */
          cp=skpwrd(name);
          if (cp != NULL) {
               if (*cp != '\0') {
                    cnt=*cp;
                    *cp='\0';
               }
               else {
                    cp=NULL;
               }
          }
          /* every channel of the BBS: only players in the realm count */
          for (i=0 ; i < nterms ; i++) {
               /* SRCH_NOTSELF: never the searching player himself */
               if (user_is_in_game(i)
                && (usrnum != i || !(flags&SRCH_NOTSELF))) {
                    /* in this room, and the name fits */
                    vplr=get_player(i);
                    if (vplr != NULL && vplr->room == room
                     && vplr->map == map
                     && h_ljnsame(name,vplr->firstname)) {
                         /*
                         A hidden player can be named only by himself or
                         by someone who can see hidden things.
                         */
                         if (!vplr->hidden || usrnum == i
                          || (plr->status&ST_SEEHIDDEN)) {
                              found=i;               /* the channel number */
                              *type=FTT_USER;
                              (*count)++;
                              /* the full name ends the search */
                              if (sameas(name,vplr->firstname)) {
                                   if (uflags[usrnum].debug) {
                                        prf("find result: %d/%d/%d\r",
                                            *count,*type,(int)found);
                                        tell_user(usrnum);
                                   }
                                   if (cp != NULL) {
                                        *cp=cnt;         /* undo the cut   */
                                   }
                                   return(found);
                              }
                              add_multiple_option(vplr->firstname);
                         }
                    }
               }
          }
          if (cp != NULL) {
               *cp=cnt;                      /* undo the cut               */
          }
     }

     /*
     Step 3, the player's inventory.  SRCH_UNWORN or SRCH_WORN alone also
     ask for it; the item filters (food, drink, light, worn, unworn) travel
     on in flags.
     */
     if ((flags&SRCH_INVENTORY) || (flags&SRCH_UNWORN)
      || (flags&SRCH_WORN)) {
          itm=find_item_in_inventory(usrnum,name,&charges,&words,&slot,count,
                                     flags);
          if (itm != NULL) {
               found=itm->number;
               *type=FTT_INVENTORY;
               /* *count is 0 after an exact name (inventory search) */
               if (*count == 0) {
                    if (uflags[usrnum].debug) {
#ifdef GCWINNT
                         prf("find result: %d/%d/%d\r",*count,
                                                  *type,(int)found);
#else
                         prf("find result: %d/%d/%d\r",*count,
                             FTT_INVENTORY,(int)found);
#endif
                         tell_user(usrnum);
                    }
                    return(found);
               }
          }
     }

     /* Step 4, SRCH_FLOOR: the items lying in the room */
     if (flags&SRCH_FLOOR) {
          itm=find_item_in_room(room,map,name,&hidden,&charges,&revealed,
                                count);
          /*
          When a hidden item matched, the item counts only if the hidden
          item was revealed (found earlier by a search) or the returned
          item cannot be picked up anyway (see the quirks above).
          */
          if (itm != NULL && (!hidden || (hidden && revealed)
                              || (hidden && itm->gettable == 0))) {
               found=itm->number;
               *type=FTT_FLOOR;
               /* *count is 0 after an exact name (floor search) */
               if (*count == 0) {
                    if (uflags[usrnum].debug) {
#ifdef GCWINNT
                         prf("find result: %d/%d/%d\r",*count,*type,
                                                  (int)found);
#else
                         prf("find result: %d/%d/%d\r",*count,FTT_FLOOR,
                             (int)found);
#endif
                         tell_user(usrnum);
                    }
                    return(found);
               }
          }
     }

     /* Step 5, SRCH_SPELLS: the player's spell book */
     if (flags&SRCH_SPELLS) {
          /* the 1 allows abbreviated spell names, not only the short name */
          spl=find_spell_in_spellbook(usrnum,name,&words,1,count);
          if (spl != NULL) {
               found=(unsigned)spl->number;   /* widened without sign      */
               *type=FTT_SPELL;
               /* *count is 0 after an exact name (spell search) */
               if (*count == 0) {
                    if (uflags[usrnum].debug) {
#ifdef GCWINNT
                         prf("find result: %d/%d/%d\r",*count,*type,
                                                  (int)found);
#else
                         prf("find result: %d/%d/%d\r",*count,FTT_SPELL,
                             (int)found);
#endif
                         tell_user(usrnum);
                    }
                    return(found);
               }
          }
     }

     /*
     No exact match anywhere.  More than one candidate means the name was
     ambiguous: say so in *type (but not when the last kind found was a
     monster).
     */
     if (*count > 1 && *type != FTT_MONSTER) {
          *type|=FTT_MULTIPLE;
     }
     if (uflags[usrnum].debug) {
          prf("find result: %d/%d/%d\r",*count,*type,(int)found);
          tell_user(usrnum);
     }
     return(found);
}

/*
The simple search used by TRACK, INVITE, UNINVITE, PROMOTE and DEMOTE, for
a name that can be anyone in the game, not only in the player's room: is
it a player who is in the realm, or else a monster that
find_monster_in_memory() finds?  The first player whose name fits
(h_ljnsame(), which accepts abbreviations of the first name) wins and
*type is set to FTT_USER; otherwise *type is set to FTT_MONSTER when
find_monster_in_memory() returns a number other than 0 (it looks through
the active monsters held in memory).  Returns the channel or the monster
number, or 0 (with *type FTT_NONE) when nothing matched or an argument
was missing.  room and map are not used.  It has no SYSOP DEBUG output.

Quirk, kept as it is: the channel loop stops when it has a non-zero
result, so a player on channel 0 (who is returned as 0 with *type
FTT_USER) does not stop it, and a later player whose name fits replaces
him.  Only *type tells channel 0 from "nothing".
*/
long EXPORT
find_any_action_target(            /* find a player or monster anywhere    */
long room,                         /*   (not used)                         */
long map,                          /*   (not used)                         */
char *name,                        /*   the text the player typed          */
int *type)                         /*   out: FTT_xxx kind found            */
{
     long found;                   /* result: channel or monster number    */
     unsigned long i;              /* channel counter, then monster number */

     found=0L;
     /* the type pointer is required (a missing name just finds nothing) */
     if (type == NULL) {
#ifdef GCWINNT
          return(found);
#else
          return(0L);
#endif
     }
     *type=FTT_NONE;
#ifdef GCWINNT
     if (name == NULL) {
          return(found);
     }
     /* the players in the realm, until one matches */
     for (i=0 ; i < nterms && found == 0L ; i++) {
          if (user_is_in_game(i)) {
               if (h_ljnsame(name,get_user_name(i))) {
                    found=i;
                    *type=FTT_USER;
#else
     if (name != NULL) {
          /* the players in the realm, until one matches */
          for (i=0 ; i < nterms && found == 0L ; i++) {
               if (user_is_in_game(i)) {
                    if (h_ljnsame(name,get_user_name(i))) {
                         found=i;
                         *type=FTT_USER;
                    }
#endif
               }
          }
#ifdef GCWINNT
     }
     /* no player: try the active monsters held in memory */
     if (*type == FTT_NONE) {
          i=find_monster_in_memory(name);
          if (i != 0L) {
               found=i;
               *type=FTT_MONSTER;
#else
          /* no player: try the active monsters held in memory */
          if (*type == FTT_NONE) {
               i=find_monster_in_memory(name);
               if (i != 0L) {
                    found=i;
                    *type=FTT_MONSTER;
               }
#endif
          }
     }
     return(found);
}

/*
Finds an item a player carries by the name typed.  The inventory slots
are searched first; when no exact match turns up there, the key ring
(player.keys) is searched as well.  Used by find_action_target() and by
the item commands (sell, wear, remove, rob, stock, open, use, drop, hide,
light, eat, drink, give, equip, ready weapon, and the pending-input
handler; 16 call sites).  Names are compared with ljnsame(), which accepts
an abbreviation of any word of the item's name (see LJNUTIL.C).

flags narrows what counts as a match:
  SRCH_FOOD, SRCH_DRINK, SRCH_LIGHT  only items of that type;
  SRCH_UNWORN  only items not in use (not worn, not the readied light
               source, not the wielded weapon);
  SRCH_WORN    only items in use (worn, readied or wielded).
The key ring ignores these filters.

Every candidate is counted in *count and offered to the "which one did
you mean?" list (add_multiple_option(); extra copies of the first
candidate are not counted again).  The first candidate of this search,
and an exact name (sameas()), set *charges (its uses left) and, for an
inventory slot, *slot (keys do not change *slot, which stays -1 unless an
inventory item was taken first).  An exact name ends the search.

When nothing fits, the last word of the input is cut off and the search
runs again, until something fits, one word is left or MAXPASSES passes
were made; the cut words are put back afterwards.  When the result is
unique, *words is set to the number of words that named the item.  The
key ring is searched the same way, but never with more words cut off than
the inventory search needed; a key that fits with fewer words cut off
replaces the inventory candidates (it throws away the list built so far
with terminate_multiple_matches(1)).

Returns the item's record (get_item_data()) or NULL.  On an exact match
*count is set to 0.  Inventory slots holding an item number that is no
longer in the item file are reported with internal_error() and cleared,
key slots are cleared (uses -2), and a key slot count above NKEYS is cut
back.  While SYSOP DEBUG is on, the filters and the result are shown on
the screen of the current user (usrnum), which is not always unum.
*/
struct item * EXPORT
find_item_in_inventory(            /* find an item a player carries        */
int unum,                          /*   whose inventory to search          */
char *name,                        /*   the text the player typed          */
int *charges,                      /*   out: uses left on the item         */
int *words,                        /*   out: words of the text used        */
char *slot,                        /*   out: inventory slot, -1 if none    */
int *count,                        /*   in/out: number of candidates found */
unsigned flags)                    /*   which items count, see above       */
{
     struct player *plr;           /* the player whose items to search     */
     struct item *itm;             /* the item being looked at             */
     int i;                        /* inventory or key slot                */
     int j;                        /* worn-item slot                       */
     int ndropped;                 /* words cut off the input so far       */
     char exact;                   /* an exact name was found              */
     char matched;                 /* something fits: stop dropping words  */
     char *cp;                     /* cursor in the input                  */
     int passes;                   /* word-dropping passes made so far     */
     long lastnum;                 /* item number of the first candidate   */
     int startcnt;                 /* *count when this search began        */
     char ok;                      /* the item passes the caller's filters */
     int invdropped;               /* words the inventory pass dropped     */

     plr=get_player(unum);          /* the player whose items to search    */
     ndropped=0;
     exact=0;
     matched=0;
     cp=name;
     lastnum=0L;

     /* every pointer argument is required, or nothing is found */
     if (plr == NULL || name == NULL || charges == NULL || words == NULL
      || slot == NULL || count == NULL) {
          return(NULL);
     }
     startcnt=*count;              /* candidates found before this search  */
     *charges=0;
     *slot=-1;                     /* -1: no inventory slot (yet)          */

     /*
     Step 1, the inventory slots.  Each pass checks every slot; when
     nothing fits, the last word of the input is cut off and the next
     pass tries again.
     */
     passes=0;
     do {
          passes++;
          /* every slot, until an exact name turns up */
          for (i=0 ; i < NINVITEMS && !exact ; i++) {
               if (plr->items[i] != 0L) {
                    itm=get_item_data(plr->items[i]);
                    if (itm == NULL) {
                         /*
                         An item number that is no longer in the item
                         file: report it in the error log and clear the
                         slot.
                         */
                         internal_error(spr("find_item: Item not found: %d",
                                        (int)plr->items[i]),unum);
                         plr->items[i]=0L;
                    }
                    else if (ljnsame(name,itm->name)) {
                         /*
                         The name fits: do the caller's filters agree?
                         First the item type (food, drink, light).
                         */
                         ok=1;
                         if ((flags&SRCH_FOOD) && itm->type != ITEM_FOOD) {
                              ok=0;
                         }
                         if ((flags&SRCH_DRINK) && itm->type != ITEM_DRINK) {
                              ok=0;
                         }
                         if ((flags&SRCH_LIGHT) && itm->type != ITEM_LIGHT) {
                              ok=0;
                         }
                         if (flags&SRCH_UNWORN) {
                              /*
                              Only items not in use: not worn, not the
                              readied light source, not the weapon.
                              */
                              if (uflags[usrnum].debug) {
                                   prf("only unworn, looking at: %s\r",
                                       itm->name);
                                   tell_user(usrnum);
                              }
                              for (j=0 ; j < NWORN ; j++) {
                                   if (plr->worn[j] == itm->number) {
                                        ok=0;          /* it is being worn */
                                   }
                              }
                              if (plr->readied == i) {
                                   if (uflags[usrnum].debug) {
                                        prf("only unworn, found %s as a "
                                            "light source\r",itm->name);
                                        tell_user(usrnum);
                                   }
                                   ok=0;
                              }
                              if (itm->number == plr->weapon) {
                                   if (uflags[usrnum].debug) {
                                        prf("only unworn, found %s as a "
                                            "current weapon\r",itm->name);
                                        tell_user(usrnum);
                                   }
                                   ok=0;
                              }
                         }
                         else if (flags&SRCH_WORN) {
                              /*
                              Only items in use: worn, the readied light
                              source or the weapon.
                              */
                              if (uflags[usrnum].debug) {
                                   prf("only worn, looking at: %s\r",
                                       itm->name);
                                   tell_user(usrnum);
                              }
                              ok=0;                   /* until proven worn */
                              for (j=0 ; j < NWORN ; j++) {
                                   if (plr->worn[j] == itm->number) {
                                        if (uflags[usrnum].debug) {
                                             prf("only worn, found %s at %d\r",
                                                 itm->name,j);
                                             tell_user(usrnum);
                                        }
                                        ok=1;
                                   }
                              }
                              if (plr->readied == i) {
                                   if (uflags[usrnum].debug) {
                                        prf("only worn, found %s as a "
                                            "light source\r",itm->name);
                                        tell_user(usrnum);
                                   }
                                   ok=1;
                              }
                              if (itm->number == plr->weapon) {
                                   if (uflags[usrnum].debug) {
                                        prf("only worn, found %s as a "
                                            "current weapon\r",itm->name);
                                        tell_user(usrnum);
                                   }
                                   ok=1;
                              }
                         }
                         if (ok) {
                              /*
                              A candidate, unless it is another copy of the
                              first candidate (those count only once).
                              */
#ifdef GCWINNT
                              if (lastnum != itm->number) {
#else
                              if (itm->number != lastnum) {
#endif
                                   matched=1;
                                   (*count)++;
                                   /* the first candidate is taken */
                                   if (*count == startcnt+1) {
                                        lastnum=itm->number;
                                        *slot=i;
                                        *charges=plr->itemuses[i];
                                   }
                                   add_multiple_option(itm->name);
                                   /* an exact name wins and ends it */
                                   if (sameas(name,itm->name)) {
                                        lastnum=itm->number;
                                        *slot=i;
                                        *charges=plr->itemuses[i];
                                        exact=1;
                                   }
                              }
                         }
                         else if (uflags[usrnum].debug) {
                              /*
                              Filtered out.  itm is never NULL here, so the
                              "unknown" is never printed (the original's
                              test is redundant; it is kept because the
                              string is part of the data image).
                              */
                              prf("cannot use: %s\r",
                                  itm != NULL ? itm->name : "unknown");
                              tell_user(usrnum);
                         }
                    }
               }
          }
          /* nothing yet: cut off the last word and try again */
          if (!matched) {
               cp=lastwd(name);
               if (cp != NULL && cp != name) {
                    cp[-1]='\0';
                    ndropped++;
               }
          }
     } while (!matched && cp != name && passes < MAXPASSES);

     /*
     One item named (exactly, or the only candidate): count the words of
     the text that named it, which is one more than its blanks.
     */
     if (exact || *count == startcnt+1) {
          cp=name;
          *words=1;
          while (*cp != '\0') {
               cp++;
               if (isspace(*cp)) {
                    (*words)++;
               }
          }
     }
     /* put the dropped words back, remembering how many there were */
     cp=name;
     invdropped=ndropped;
     while (ndropped != 0) {
          while (*cp != '\0') {
               cp++;
          }
          *cp=' ';
          ndropped--;
     }

     /*
     Step 2, the key ring, only when no exact name was found above.  It is
     searched the same way, from the full input again.
     */
     matched=0;
     if (!exact) {
          if (plr->nkeyslots > NKEYS) {
               plr->nkeyslots=NKEYS;         /* repair a bad slot count    */
          }
          passes=0;
          do {
               passes++;
               /* every key slot, until an exact name turns up */
               for (i=0 ; i < plr->nkeyslots && !exact ; i++) {
                    if (plr->keys[i] != 0L) {
                         itm=get_item_data(plr->keys[i]);
                         if (itm == NULL) {
                              /* no longer in the item file: clear the slot */
                              plr->keys[i]=0L;
                              plr->keyuses[i]=-2;   /* -2: meaning unknown */
                         }
                         else if (ljnsame(name,itm->name)) {
                              /* a candidate, unless a copy of the first */
#ifdef GCWINNT
                              if (lastnum != itm->number) {
#else
                              if (itm->number != lastnum) {
#endif
                                   matched=1;
                                   (*count)++;
                                   /* the first candidate is taken */
                                   if (*count == startcnt+1) {
                                        lastnum=itm->number;
                                        *charges=plr->keyuses[i];
                                   }
                                   /*
                                   Fewer words dropped than the inventory
                                   match needed: this key is the better
                                   match, so it replaces those candidates.
                                   */
                                   if (ndropped < invdropped) {
                                        invdropped=0;
                                        *count=startcnt+1;
                                        lastnum=itm->number;
                                        *charges=plr->keyuses[i];
                                        terminate_multiple_matches(1);
                                   }
                                   add_multiple_option(itm->name);
                                   /* an exact name wins and ends it */
                                   if (sameas(name,itm->name)) {
                                        lastnum=itm->number;
                                        *charges=plr->keyuses[i];
                                        exact=1;
                                   }
                              }
                         }
                    }
               }
               /*
               Nothing yet: stop where the inventory pass stopped, else cut
               off the last word and try again.
               */
               if (!matched) {
                    if (ndropped == invdropped) {
                         matched=1;
                    }
                    else {
                         cp=lastwd(name);
                         if (cp != NULL && cp != name) {
                              cp[-1]='\0';
                              ndropped++;
                         }
                    }
               }
          } while (!matched && cp != name && passes < MAXPASSES);
          /* one item named: count its words, as above */
          if (exact || *count == startcnt+1) {
               cp=name;
               *words=1;
               while (*cp != '\0') {
                    cp++;
                    if (isspace(*cp)) {
                         (*words)++;
                    }
               }
          }
          /* put the dropped words back, as above */
          cp=name;
          while (ndropped != 0) {
               while (*cp != '\0') {
                    cp++;
               }
               *cp=' ';
               ndropped--;
          }
     }

     /* Step 3: fetch the record of the item chosen (lastnum), if any */
     if (lastnum != 0L) {
          itm=get_item_data(lastnum);
          /* an exact match is never ambiguous */
          if (exact && itm != NULL && *count != startcnt) {
               *count=0;
          }
     }
     else {
          itm=NULL;
     }
     /* SYSOP DEBUG: show the count and the item number (-1 for none) */
     if (uflags[usrnum].debug) {
          prf("find item result: %d/%d\r",*count,
              itm != NULL ? (int)itm->number : -1);
          tell_user(usrnum);
     }
     return(itm);
}

/*
Finds an item in a room by the name typed: first among the items lying in
plain view (room.items), then among the room's hidden items
(room.hiditems).  Called only by find_action_target() (SRCH_FLOOR).  Names
are compared with h_ljnsame().

Every candidate is counted in *count and offered to the "which one did you
mean?" list (add_multiple_option(); extra copies of the first candidate
are not counted again; a hidden item is offered only when it is taken at
once, see below).  The candidate that makes *count 1 is remembered
and its uses go to *charges, so this works as intended only when *count
was 0 on entry; otherwise a partial match is not remembered and the
function returns NULL for it.  An exact name (sameas()) is returned at
once, with *count set to 0.

Any hidden item that fits sets *hidden, even when the item finally
returned is a visible one.  A hidden item that was already found by a
search (its bit in room.foundmask), or that can never be picked up, is
taken at once, exact name or not, and *revealed is set; any other hidden
item only by its exact name.

Returns the item's record, or NULL when nothing matched or an argument
was missing.  Unlike the inventory search, the typed text is used as it
is (no words are dropped).  There is no SYSOP DEBUG output.
*/
struct item * EXPORT
find_item_in_room(                 /* find an item lying in a room         */
long room,                         /*   room to search                     */
long map,                          /*   map of that room                   */
char *name,                        /*   the text the player typed          */
char *hidden,                      /*   out: 1 if a hidden item matched    */
int *charges,                      /*   out: uses left on the item         */
char *revealed,                    /*   out: 1 if it may be taken          */
int *count)                        /*   in/out: number of candidates found */
{
     struct item *itm;             /* the item being looked at             */
     struct room *rm;              /* the room being searched              */
     int i;                        /* item slot                            */
     long lastnum;                 /* item number of the first candidate   */
     long bit;                     /* this hidden slot's bit in foundmask  */
#ifndef GCWINNT

#endif
     rm=get_room_data(room,map);    /* the room's record (cached)          */
     lastnum=0L;                   /* the first candidate's item number    */
     *hidden=0;                    /* (sic) written before the NULL check  */
#ifndef GCWINNT

#endif
     /* every pointer argument is required, or nothing is found */
     if (rm == NULL || name == NULL || hidden == NULL || charges == NULL
      || revealed == NULL || count == NULL) {
          return(NULL);
     }
     *revealed=0;                  /* nothing hidden has fitted yet        */
     *hidden=0;
#ifndef GCWINNT

#endif
     /* Step 1: the items in plain view */
     for (i=0 ; i < NROOMITEMS ; i++) {
          if (rm->items[i] != 0L) {
               itm=get_item_data(rm->items[i]);
               if (itm != NULL && h_ljnsame(name,itm->name)) {
                    /* extra copies of the first candidate count once */
#ifdef GCWINNT
                    if (lastnum != itm->number) {
#else
                    if (itm->number != lastnum) {
#endif
                         (*count)++;
                         /* the first candidate is remembered */
                         if (*count == 1) {
                              lastnum=itm->number;
                              *charges=rm->itemuses[i];
                         }
                         add_multiple_option(itm->name);
                         /* an exact name is taken at once */
                         if (sameas(name,itm->name)) {
                              *count=0;          /* exact: not ambiguous   */
                              *charges=rm->itemuses[i];
                              return(itm);
                         }
                    }
               }
          }
     }
#ifndef GCWINNT

#endif
     /* Step 2: the hidden items */
     for (i=0 ; i < NHIDITEMS ; i++) {
          if (rm->hiditems[i] != 0L) {
               itm=get_item_data(rm->hiditems[i]);
#ifdef GCWINNT
               if (itm != NULL && h_ljnsame(name,itm->name)
                && lastnum != itm->number) {
#else
               if (itm != NULL && h_ljnsame(name,itm->name)
                && itm->number != lastnum) {
#endif
                    *hidden=1;               /* a hidden item fits         */
                    (*count)++;
                    /* the first candidate is remembered */
                    if (*count == 1) {
                         lastnum=itm->number;
                         *charges=rm->hiduses[i];
                    }
                    /*
                    This slot's bit in room.foundmask: slot i has bit i,
                    that is 1L<<i (written as a switch because that is
                    the code shape the original compiled to, inferred).
                    The default case, a slot past the 15 hidden ones
                    (NHIDITEMS), cannot happen.
                    */
                    switch (i) {
                    default:
                         return(NULL);
                    case 0:
                         bit=0x0001L;
                         break;
                    case 1:
                         bit=0x0002L;
                         break;
                    case 2:
                         bit=0x0004L;
                         break;
                    case 3:
                         bit=0x0008L;
                         break;
                    case 4:
                         bit=0x0010L;
                         break;
                    case 5:
                         bit=0x0020L;
                         break;
                    case 6:
                         bit=0x0040L;
                         break;
                    case 7:
                         bit=0x0080L;
                         break;
                    case 8:
                         bit=0x0100L;
                         break;
                    case 9:
                         bit=0x0200L;
                         break;
                    case 10:
                         bit=0x0400L;
                         break;
                    case 11:
                         bit=0x0800L;
                         break;
                    case 12:
                         bit=0x1000L;
                         break;
                    case 13:
                         bit=0x2000L;
                         break;
                    case 14:
                         bit=0x4000L;
                         break;
                    }
                    /*
                    Already found by a search, or never gettable: it is
                    visible to the player, so take it straight away.
                    */
                    if ((rm->foundmask&bit) || itm->gettable == 0) {
                         *revealed=1;
                         add_multiple_option(itm->name);
                         *count=0;
                         *charges=rm->hiduses[i];
                         return(itm);
                    }
                    /* still hidden: only the exact name finds it */
                    if (sameas(name,itm->name)) {
                         *count=0;
                         *charges=rm->hiduses[i];
                         return(itm);
                    }
               }
          }
     }
#ifndef GCWINNT

#endif
     /*
     No exact match: return the first candidate's record, if one was
     remembered (see the description above).
     */
     if (lastnum != 0L) {
          itm=get_item_data(lastnum);
     }
     else {
          itm=NULL;
     }
     return(itm);
}

/*
Looks up a spell in a player's spell book by the name the player typed.
It is called by the casting and purge commands (cmd_cast, cmd_purge), by
the "use" command when no target is given (use_no_target), by the
pending-input handler (execute_input) and by find_action_target() when its
flags ask for the spell book (SRCH_SPELLS).

Each occupied spell book slot is compared with the typed text.  A spell
that has a short command name (such as "mmis") is an exact match when the
text equals that short name (sameas()); only when partial is set may the
text also be an abbreviation of the spell's full name (ljnsame()).  A
spell without a short name is always matched by abbreviation.  Every
abbreviation candidate is offered to the "which one did you mean?" list
(add_multiple_option(); a short-name hit is not), and the text equalling
the full name counts as an exact match.  An exact match ends the search at
once.

When nothing matches, the last word of the typed text is cut off and the
search runs again, so "cast magic missile goblin" finds "magic missile"
and leaves "goblin" for the caller.  This goes on until something
matches, no words are left to drop, the book is empty, or MAXPASSES (50)
passes have been made.  The dropped words are put back (their
separators restored to spaces) before returning, and *words tells the
caller how many words of the text named the spell.

*count is increased once for every candidate found, so the caller can
tell an ambiguous name from a unique one; it is reset to 0 when an exact
match was found (an exact match is never ambiguous).  Returns the spell's
record, or NULL when nothing matched or an argument was missing.
Side effects: book slots holding a spell number that no longer exists in
WCCSPELS are cleared, and a slot count above NSPELLBOOK (100) is cut back
to it.  There is no SYSOP DEBUG output.
*/
struct spell * EXPORT
find_spell_in_spellbook(           /* find a spell in a player's book      */
int unum,                          /*   whose spell book to search         */
char *name,                        /*   the text the player typed          */
int *words,                        /*   out: words of the text used        */
char partial,                      /*   also accept abbreviated names?     */
int *count)                        /*   in/out: number of candidates found */
{
     struct player *plr;           /* the player whose book to search      */
     struct spell *spl;            /* the spell being looked at            */
     int i;                        /* spell book slot                      */
     int ndropped;                 /* words cut off the text so far        */
     char exact;                   /* an exact name was found              */
     char matched;                 /* something fits: stop dropping words  */
     char *cp;                     /* cursor in the text                   */
     int passes;                   /* word-dropping passes made so far     */
     int spellnum;                 /* number of the spell found            */
     int nknown;                   /* occupied slots seen (0: empty book)  */

     /* the player's record; nothing dropped or matched yet */
     plr=get_player(unum);
     ndropped=0;
     exact=0;
     matched=0;
     cp=name;
     spellnum=0;
     nknown=0;

     /* every pointer argument is required, or nothing is found */
     if (plr == NULL || name == NULL || words == NULL || count == NULL) {
          return(NULL);
     }

     /* repair a slot count that is larger than the book itself */
     if (plr->nspellslots > NSPELLBOOK) {
          plr->nspellslots=NSPELLBOOK;
     }

     /* one pass per word dropped from the end of the text */
     passes=0;
     do {
          passes++;

          /* look at each slot of the book until an exact match turns up */
          for (i=0 ; i < plr->nspellslots && !exact ; i++) {
               if (plr->spellbook[i] == 0) {
                    continue;              /* empty slot                   */
               }
               nknown++;
               spl=get_spell_data(plr->spellbook[i]);
               if (spl == NULL) {
                    /* the spell no longer exists: forget it */
                    plr->spellbook[i]=0;
               }
               else if (spl->shortnm[0] != '\0') {
                    /* spell with a short command name: try that first */
                    if (sameas(name,spl->shortnm)) {
                         exact=1;
                         matched=1;
                         (*count)++;
                         spellnum=spl->number;
                    }
                    else if (partial) {
                         /* then, if allowed, an abbreviation of the name */
                         if (ljnsame(name,spl->name)) {
                              (*count)++;
                              add_multiple_option(spl->name);
                              matched=1;
                              spellnum=spl->number;
                              if (sameas(name,spl->name)) {
                                   exact=1;  /* the full name, spelled out */
                              }
                         }
                    }
               }
               else if (ljnsame(name,spl->name)) {
                    /* no short name: the text may abbreviate the name */
                    add_multiple_option(spl->name);
                    (*count)++;
                    matched=1;
                    spellnum=spl->number;
                    if (sameas(name,spl->name)) {
                         exact=1;          /* the full name, spelled out   */
                    }
               }
          }

          /* nothing matched: cut the last word off the text and retry */
          if (!matched) {
               cp=lastwd(name);
               if (cp != NULL && cp != name) {
                    cp[-1]='\0';           /* end the text before it       */
                    ndropped++;
               }
          }
     } while (!matched && cp != name && nknown != 0 && passes < MAXPASSES);

     /* count the words of what is left of the text: the spell's name */
     if (matched) {
          cp=name;
          *words=1;
          while (*cp != '\0') {
               cp++;
               if (isspace(*cp)) {
                    (*words)++;
               }
          }
     }

     /* put the dropped words back: each cut becomes a space again */
     for (cp=name ; ndropped != 0 ; ndropped--) {
          while (*cp != '\0') {
               cp++;
          }
          *cp=' ';
     }

     /* hand back the spell's record (looked up again by number) */
     if (spellnum != 0) {
          spl=get_spell_data(spellnum);
     }
     else {
          spl=NULL;
     }

     /* an exact match is never ambiguous */
     if (exact) {
          *count=0;
     }
     return(spl);
}
