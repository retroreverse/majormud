/***************************************************************************
 *                                                                         *
 *   LJNTABLE.C                                                            *
 *                                                                         *
 *   The game's fixed name tables, which turn the numbers stored in the    *
 *   Btrieve records into the words that players and sysops see:           *
 *   directions, the type names of exits, rooms, shops, monsters, items,   *
 *   spells and currencies, alignments, wear locations, the hair and eye   *
 *   colours of character descriptions, and the gang houses.  Movement     *
 *   and exit code (LJNUTIL.C, LJNEXITS.C, LJNPEND.C), the display code    *
 *   (LJNDISP.C), the sysop's record dumps (LJNMAP.C), the character       *
 *   editor and others read them; all are declared extern in MAJORMUD.H.   *
 *   Some entries are rewritten while the game runs: the slow background   *
 *   cycle (LJNBKGND.C) puts random letters into the direction names, and  *
 *   the module's reload (LJNGAME.C) copies the sysop's own currency name  *
 *   over the fifth currency.  The file also holds get_race_name() and     *
 *   get_class_name(), which read a race's or a class's name from the      *
 *   WCCRACE or WCCCLASS file.                                             *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
The variables below are in the order of the original data segment
(seg39): the tables first, in exactly this order, then the two name
buffers of the lookups.  The compiler stores the strings after them, in
the order in which they first appear in this file, and stores a string
that is written more than once only once ("Normal", "Key", "General",
"Worn" and others are shared by several tables; "Guard" in montypes[] is
the tail of "Block Guard" in exittypes[]).  Keeping the order, the
entries and the spelling of every string exactly as they are keeps the
build byte-identical with the original DLL.  The array sizes must also
agree with the extern declarations in MAJORMUD.H.

Most tables end with a NULL entry that marks the end of the list
(inferred from the data: no code was traced that walks a table to its
NULL).  The direction tables and pronouns[] have no NULL entry.
*/

/*
The opposite of each direction, indexed by direction (DIR_ values):
revdir[DIR_NORTH] is DIR_SOUTH, revdir[DIR_UP] is DIR_DOWN, and so on.
The game uses it wherever it needs "the way back".  For example, when
a player yells, a neighbouring room that lies to the north hears
"Someone yells from the south" (LJNPEND.C), and when a player enters a
room, the room to its east hears "You hear movement to the west"
(display_entry_movement(), LJNDISP.C).
*/
int revdir[NDIRS]={                /* opposite of each direction           */
     DIR_SOUTH,                    /*   north -> south                     */
     DIR_NORTH,                    /*   south -> north                     */
     DIR_WEST,                     /*   east -> west                       */
     DIR_EAST,                     /*   west -> east                       */
     DIR_SW,                       /*   northeast -> southwest             */
     DIR_SE,                       /*   northwest -> southeast             */
     DIR_NW,                       /*   southeast -> northwest             */
     DIR_NE,                       /*   southwest -> northeast             */
     DIR_DOWN,                     /*   up -> down                         */
     DIR_UP                        /*   down -> up                         */
};

/*
The direction names, in three copies, indexed by direction (DIR_
values).  Each name holds a two-character trick: a space that serves as
a slot for one letter, followed by a backspace ("\b").  Every slow
background cycle, background_slow() (LJNBKGND.C) writes a random
capital letter A-Z into the slot: at position 1 of each dirnames[]
entry, position 2 of each dirnames2[] entry and position 3 of each
dirnames3[] entry.  On the player's terminal the backspace moves the
cursor back over that letter and the next character overwrites it, so
the player simply reads "north"; but the bytes sent differ from cycle
to cycle and from copy to copy.  move_user() (LJNUTIL.C) picks one of
the three copies at random for the "just left to the ..." message that
the room left behind sees.  The evident purpose is to stop terminal
scripts from reacting to the exact text of movement messages
(inferred: no comment or string says so).

dirnames[] is the copy the rest of the game uses (exit lists, doors,
movement messages; over a hundred places).  Because the game writes
into these strings, they must stay ordinary, writable, unshared
literals.  dirnames3[DIR_UP] has its slot after a second space, so it
would show as "up " with a trailing space; move_user() never prints the
up and down entries of dirnames2[] and dirnames3[], because it has its
own "upwards" and "downwards" messages.
*/
char *dirnames[NDIRS]={            /* direction names, letter slot at 1    */
     "n \borth","s \bouth","e \bast","w \best","n \bortheast","n \borthwest",
     "s \boutheast","s \bouthwest","u \bp","d \bown"
};

char *dirnames2[NDIRS]={           /* the same, letter slot at 2           */
     "no \brth","so \buth","ea \bst","we \bst","no \brtheast","no \brthwest",
     "so \butheast","so \buthwest","up \b","do \bwn"
};

char *dirnames3[NDIRS]={           /* the same, letter slot at 3           */
     "nor \bth","sou \bth","eas \bt","wes \bt","nor \btheast","nor \bthwest",
     "sou \btheast","sou \bthwest","up  \b","dow \bn"
};

/*
Short direction commands, indexed by direction (DIR_ values).  The
automatic-play emulation (generate_autoplay_input(), LJNBKGND.C), which
plays for a player whose emulation the sysop has switched on, copies
one of them into that player's input line to walk him through a
random exit of his room.
*/
char *dirabbrs[NDIRS]={            /* direction commands N S E W ... D     */
     "N","S","E","W","NE","NW","SE","SW","U","D"
};

/*
Exit type names, indexed by an exit's type (struct room exittypes[],
EXIT_ values).  No code in this DLL reads this table (no reference was
found to it); it is kept because the data segment holds it.
*/
char *exittypes[26]={              /* exit type names (EXIT_)              */
     "Normal","Spell","Key","Item","Toll","Action","Hidden","Door",
     "Map Change","Trap","Text","Gate","Remote Action","Class","Race",
     "Level","Timed","Ticket","User Count","Block Guard","Alignment","Delay",
     "Cast","Ability","Spell Trap",NULL
};

/*
Room type names, indexed by a room's type (struct room type, ROOM_
values).  "Colliseum" is the original's spelling (sic).  No code in
this DLL reads this table.
*/
char *roomtypes[9]={               /* room type names (ROOM_)              */
     "Normal","Shop","Arena","Lair","Hotel","Colliseum","Jail","Library",
     NULL
};

/*
Shop type names, indexed by a shop's type (struct shop type, SHOP_
values).  Printed by the sysop's shop dump (dump_shop_file(), LJNMAP.C,
"Shop Type:").
*/
char *shoptypes[14]={              /* shop type names (SHOP_)              */
     "General","Weapons","Armour","Items","Spells","Hospital","Tavern",
     "Bank","Training","Inn","Specific","Gang Shop","Deed Shop",NULL
};

/*
Monster type names, indexed by a monster's type (struct monster and
struct actmon montype, MTYPE_ values).  Types 6 to 35 are the thirty
numbered monster groups (MTYPE_GROUP1 to MTYPE_GROUP30).  Printed by
the sysop's monster dump (dump_monster_file(), LJNMAP.C) and the debug
room display (display_debug_room_stats(), LJNDISP.C).
*/
char *montypes[40]={               /* monster type names (MTYPE_)          */
     "Lair","Wanderer","NPC","Living","Random","Guard","Group 1","Group 2",
     "Group 3","Group 4","Group 5","Group 6","Group 7","Group 8","Group 9",
     "Group 10","Group 11","Group 12","Group 13","Group 14","Group 15",
     "Group 16","Group 17","Group 18","Group 19","Group 20","Group 21",
     "Group 22","Group 23","Group 24","Group 25","Group 26","Group 27",
     "Group 28","Group 29","Group 30","Arena","Angel","Quest",NULL
};

/*
Pronouns, indexed by a monster's gender (struct monster gender, GENDER_
values), capitalised to start a sentence.  Used when a monster is
described to a player (display_monster_desc(), LJNDISP.C).
*/
char *pronouns[3]={                /* "It", "He", "She" by gender          */
     "It","He","She"
};

/*
Group roles of a monster, indexed by struct monster grouprole (FOLLOW_
values): whether it moves alone, leads a group, follows a leader or
never moves.  Printed by the sysop's monster dump ("Follower:").
*/
char *followtypes[5]={             /* monster group roles (FOLLOW_)        */
     "Solo","Leader","Follower","Stationary",NULL
};

/*
Alignment names, indexed by a monster's alignment (ALIGN_ values).
Printed by the sysop's monster dump ("Alignment:").
*/
char *alignments[8]={              /* alignment names (ALIGN_)             */
     "Good","Evil","Chaotic Evil","Neutral","Lawful Good","Neutral Evil",
     "Lawful Evil",NULL
};

/*
Item type names, meant to be indexed by an item's type (struct item
type).  The table has an entry "Shield" at index 2 that the item types
do not have (the code numbers them as the ITEM_ values in MAJORMUD.H:
2 is a projectile).  Every name from index 2 on is therefore printed
for the wrong type: a projectile shows as "Shield", a special item as
"Projectile", food as "Special", and so on (sic).  The original
shipped it this way; the item list (display_list_of_all_items(),
LJNDISP.C) and the sysop's item dump (dump_item_file(), LJNMAP.C)
print from it.
*/
char *itemtypes[13]={              /* item type names (shifted, sic)       */
     "Armour",                     /*   ITEM_ARMOUR 0                      */
     "Weapon",                     /*   ITEM_WEAPON 1                      */
     "Shield",                     /*   (sic) no item type; shown for 2    */
     "Projectile",                 /*   shown for ITEM_SPECIAL 3           */
     "Special",                    /*   shown for ITEM_FOOD 4              */
     "Food",                       /*   shown for ITEM_DRINK 5             */
     "Drink",                      /*   shown for ITEM_LIGHT 6             */
     "Light",                      /*   shown for ITEM_KEY 7               */
     "Key",                        /*   shown for ITEM_CONTAINER 8         */
     "Container",                  /*   shown for ITEM_SCROLL 9            */
     "Scroll",                     /*   shown for ITEM_GENERAL 10          */
     "General",                    /*   shown for type 11                  */
     NULL                          /*   end of the table                   */
};

/*
Material names (MAT_ values).  No code in this DLL reads this table,
and no record field is known to hold a material.
*/
char *materials[8]={               /* material names (MAT_), unused        */
     "Iron","Steel","Bronze","Silver","Gold","Platinum","Cotton",NULL
};

/*
Magic school names, indexed by struct spell magery and struct class
magery (MAGERY_ values).  Printed by the sysop's class dump ("Magery
Group:").
*/
char *magerytypes[7]={             /* magic schools (MAGERY_)              */
     "None","Mage","Priest","Druid","Bard","Kai",NULL
};

/*
Weapon type names, indexed by struct item wpntype (WPN_ values).
Printed by the sysop's item dump ("Weapon Type:").
*/
char *weapontypes[5]={             /* weapon type names (WPN_)             */
     "1-Handed Blunt","2-Handed Blunt","1-Handed Sharp","2-Handed Sharp",
     NULL
};

/*
Armour type names, indexed by struct item armtype and struct class
armour (ARM_ values), from the lightest to the heaviest.  Printed by
the sysop's item dump ("Armour Type:") and class dump ("Max Armour
Type").
*/
char *armourtypes[11]={            /* armour type names (ARM_)             */
     "Natural","Robes","Padded","Soft Leather","Soft Studded Leather",
     "Rigid Leather","Studded Rigid Leather","Chainmail","Scalemail",
     "Platemail",NULL
};

/*
The weapons a class may use, indexed by struct class weapon (WCLS_
values).  Printed by the sysop's class dump ("Max Weapon Type:").
*/
char *weaponclasses[11]={          /* weapons a class may use (WCLS_)      */
     "1-handed Blunt","2-handed Blunt","1-handed Sharp","2-handed Sharp",
     "Any 1-handed","Any 2-handed","Any Sharp","Any Blunt","All Weapons",
     "Limited",NULL
};

/*
Where an item is worn, indexed by struct item worn (WORN_ values).
Some names appear twice because a player has two of those slots (two
rings, two bracelets, two "Worn" slots); the compiler stores each such
string once.  Used by the character description, the inventory list
and the sysop's item dump ("Location Worn:").
*/
char *wornlocs[21]={               /* wear locations (WORN_)               */
     "Nowhere","Worn","Head","Hands","Finger","Feet","Arms","Back","Neck",
     "Legs","Waist","Torso","Off-Hand","Finger","Wrist","Ears","Worn",
     "Wrist","Eyes","Face",NULL
};

/*
What a player sees on looking at coins, indexed by currency (CUR_
values).  display_coin_description() (LJNDISP.C) matches the word the
player typed against currnames[] and formats the matching entry here
with that currency's plural name; only the fifth entry, for the
sysop-named currency, uses it (the "%s").
*/
char *coindescs[6]={               /* coin descriptions (CUR_)             */
     "The copper farthings look like they've been around forever.",
     "The silver nobles glitter with use.",
     "The gold crowns are rustic and used.",
     "The platinum pieces shine as though they were new.",
     "The %s glitter like nothing you have ever seen before.",
     NULL
};

/*
Currency names, plural (currnames[]) and singular (currname1[]),
indexed by currency (CUR_ values).  The fifth currency has no fixed
name: its entry in both tables points to the same 31-character
placeholder "User Defined Currency Type ....", and the module's reload
(reload__wccmmud(), LJNGAME.C) copies the sysop's USRCURNM option (at
most 28 characters, "runic coins" by default) over that placeholder.
The placeholder must therefore stay exactly as long as it is, and the
fifth currency uses the same text in the singular and the plural.
The plural table is used when coins are got, given or stolen; the
singular one by proper_currency_name() (LJNSUPP.C) and the exchange
rate display (display_conversion_rates(), LJNDISP.C).
*/
char *currnames[6]={               /* currency names, plural (CUR_)        */
     "copper farthings",           /*   CUR_COPPER                         */
     "silver nobles",              /*   CUR_SILVER                         */
     "gold crowns",                /*   CUR_GOLD                           */
     "platinum pieces",            /*   CUR_PLATINUM                       */
     "User Defined Currency Type ....", /* CUR_RUNIC, set at reload        */
     NULL                          /*   end of the table                   */
};

char *currname1[7]={               /* currency names, singular (CUR_)      */
     "copper farthing",            /*   CUR_COPPER                         */
     "silver noble",               /*   CUR_SILVER                         */
     "gold crown",                 /*   CUR_GOLD                           */
     "platinum piece",             /*   CUR_PLATINUM                       */
     "User Defined Currency Type ....", /* same buffer as currnames[4]     */
     "Undefined",                  /*   CUR_UNDEFINED                      */
     NULL                          /*   end of the table                   */
};

/*
Names of the kinds of owner an item can have, indexed by struct itemown
owntype (OWN_ values in MAJORMUD.H: a room, a character, a monster).
"Unknown" (OWN_UNKNOWN) is never set.  No code in this DLL reads this
table.
*/
char *objtypes[5]={                /* item owner kinds (OWN_), unused      */
     "Room","Character","Monster","Unknown",NULL
};

/*
Spell type names, indexed by struct spell type (SPT_ values).  "Change
me" is a left-over placeholder name that the original shipped.  Printed
by the sysop's spell dump ("Type:").
*/
char *spelltypes[5]={              /* spell type names (SPT_)              */
     "Auto-Combat","Poison","Change me","General",NULL
};

/*
Element names, indexed by struct spell element (ELEM_ values).
"Lightening" is the original's spelling (sic).  No code in this DLL
reads this table.
*/
char *resisttypes[8]={             /* spell elements (ELEM_), unused       */
     "Cold","Hot","Stone","Lightening","Normal","Water","Poison",NULL
};

/*
Who a spell can be cast at, indexed by struct spell target (TGT_
values).  Printed by the sysop's spell dump ("Target:").
*/
char *spelltargets[15]={           /* spell target names (TGT_)            */
     "Single","Self","Self or Single","Divided Area Not You","Monster",
     "Divided Area Incl. You","Any","Item","Monster or Single",
     "Divided Attack Area","Divided Party Area","Full Area",
     "Full Attack Area","Full Party Area",NULL
};

/*
The choices for a character's looks: hair colour, hair length and eye
colour.  The character editor (edit_character_stats(), LJNGAME.C) offers
them, and the public user information (retrieve_public_userinfo(),
LJNADDON.C) shows them.  "chesnut-brown" is the original's spelling
(sic).
*/
char *haircolors[11]={             /* hair colours                         */
     "black","white","silver","red","brown","dark-brown","blonde","green",
     "blue","grey",NULL
};

char *hairlengths[7]={             /* hair lengths                         */
     "none","short","shoulder-length","long","waist-length","ankle-length",
     NULL
};

char *eyecolors[18]={              /* eye colours                          */
     "black","crimson","yellow","pale-blue","sea-blue","dark-blue",
     "grey-blue","slate-grey","bright-green","forest-green","pale-green",
     "chesnut-brown","dark-brown","hazel","violet","lavender","golden",
     NULL
};

/*
Names of the character statistics, indexed by struct spell resstat
(RSTAT_ values), the statistic that resists a spell (inferred: no game
code reads that field).  Printed by the sysop's spell dump ("Resist
Message:").
*/
char *statnames[8]={               /* statistic names (RSTAT_)             */
     "Magic Resistance","Strength","Agility","Health","Intellect","Wisdom",
     "Charm",NULL
};

#ifdef GCWINNT
/*
Gang house names, indexed by struct room ganghouse (GH_ values): which
gang house a room belongs to, 0 for none.  Used by the list of limited
items (display_new_list_of_limited_items(), LJNDISP.C).
*/
#else
/*
Gang house names, indexed by struct room ganghouse (GH_ values): which
gang house a room belongs to, 0 for none.  Used by the list of limited
items (display_new_list_of_limited_item(), LJNDISP.C).
*/
#endif
char *ganghouses[12]={             /* gang house names (GH_)               */
     "None","Red Gang House","Orange Gang House","Yellow Gang House",
     "Green Gang House","Violet Gang House","Blue Gang House",
     "Black Gang House","Silver Gang House","Gold Gang House",
     "White Gang House",NULL
};

static char racename[30];          /* result buffer of get_race_name()     */
static char classname[30];         /* result buffer of get_class_name()    */

/*
Looks up the name of a race by its number, for display: the status
screen, a character's description, the sysop's player dump and the
users' item cross-reference (xref_users_items_polling_routine(),
LJNUPDT.C) use it.  It reads the race's record from the WCCRACE file
(key 0, the race number) and returns its name.  When no race has that
number (for example, when a character's race was deleted from the
file), it returns the error marker "Race E0!" instead.  The name is
copied into a buffer of this file, so the result stays valid only
until the next call.  The Btrieve file that was current before the
call is current again afterwards.
*/
char * EXPORT
get_race_name(                     /* look up a race's name in WCCRACE     */
int racenum)                       /*   race number (key 0 of WCCRACE)     */
{
     struct race racerec;          /* the race's record, read from disk    */

     /* make WCCRACE the current Btrieve file, remembering the old one */
#ifdef GCWINNT
     dfaSetBlk(racebb);
#else
     setbtv(racebb);
#endif
     /* read the record whose race number equals racenum, if any */
#ifdef GCWINNT
     if (dfaAcqEQ(&racerec,&racenum,0)) {
#else
     if (acqbtv(&racerec,&racenum,0)) {
#endif
          /* found: hand back the race's name */
          strcpy(racename,racerec.name);
     }
     else {
          /* no such race: hand back the error marker instead */
          strcpy(racename,"Race E0!");
     }
     /* make the previously current Btrieve file current again */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(racename);
}

/*
The same lookup for classes: returns the name of the class with the
given number from the WCCCLASS file, or "Class E0!" when there is no
such class.  Used by the status screen, the top-ten lists, a
character's description, the party display, the sysop's player and
shop dumps, and the users' item cross-reference.  The result lives in a
buffer of this file until the next call; the previously current
Btrieve file is restored.
*/
char * EXPORT
get_class_name(                    /* look up a class's name in WCCCLASS   */
int classnum)                      /*   class number (key 0 of WCCCLASS)   */
{
     struct class classrec;        /* the class's record, read from disk   */

     /* make WCCCLASS the current Btrieve file, remembering the old one */
#ifdef GCWINNT
     dfaSetBlk(classbb);
#else
     setbtv(classbb);
#endif
     /* read the record whose class number equals classnum, if any */
#ifdef GCWINNT
     if (dfaAcqEQ(&classrec,&classnum,0)) {
#else
     if (acqbtv(&classrec,&classnum,0)) {
#endif
          /* found: hand back the class's name */
          strcpy(classname,classrec.name);
     }
     else {
          /* no such class: hand back the error marker instead */
          strcpy(classname,"Class E0!");
     }
     /* make the previously current Btrieve file current again */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
     return(classname);
}
