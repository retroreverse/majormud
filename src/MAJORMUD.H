#ifdef GCWINNT
/***************************************************************************
 *                                                                         *
 *   MAJORMUD.H                                                            *
 *                                                                         *
 *   MajorMUD 1.11p (WCCMMUD.DLL) shared declarations: record layouts,     *
 *   run-time structures, cross-object variables and public functions.     *
 *                                                                         *
 *   Include after "gcomm.h" and "majorbbs.h".  This is the Worldgroup 3   *
 *   NT build: Borland C++ 5.0 (BCC32), char unsigned (-K), structures     *
 *   byte packed; the options are in config.py.                            *
 *                                                                         *
 *   Addresses such as 2:5B9A, seg43:00BE or ds42:0112 in the comments of  *
 *   all files, and remarks on BC 4.52, belong to the 16-bit WCCMMUD.DLL   *
 *   of the same version, whose source these files are based on.  They     *
 *   are not addresses in the NT DLL.                                      *
 *                                                                         *
 *   Field names and meanings come from how the code uses each field,      *
 *   checked against the module's documentation and data files.  Each      *
 *   struct member's comment starts with its offset.  "(inf)" marks an     *
 *   inferred meaning.                                                     *
 *                                                                         *
 *   Function names are lower case, as the module's own debug strings      *
 *   write them; TLINK links case-insensitively and exports them in upper  *
 *   case.  Prototypes follow the SDK headers: "(void)", named             *
 *   parameters, no space after commas, EXPORT on exported functions.      *
 *                                                                         *
 **************************************************************************/
#else
/***************************************************************************
 *                                                                         *
 *   MAJORMUD.H                                                            *
 *                                                                         *
 *   MajorMUD 1.11p (WCCMMUD.DLL) shared declarations: record layouts,     *
 *   run-time structures, cross-object variables and public functions.     *
 *                                                                         *
 *   Include after "gcomm.h" and "majorbbs.h".  Borland C++ 4.52 with the  *
 *   SDK's MAKDLL.CFG: huge model (every pointer is far, 4 bytes), char    *
 *   unsigned (-K), no -a, so struct members are byte packed.  (Global     *
 *   variables are still placed on even offsets; that is a property of     *
 *   each object's data segment, not of this header.)                      *
 *                                                                         *
 *   Field names and meanings come from how the code uses each field,      *
 *   checked against the module's documentation and data files.  Each      *
 *   struct member's comment starts with its offset.  "(inf)" marks an     *
 *   inferred meaning.                                                     *
 *                                                                         *
 *   Function names are lower case, as the module's own debug strings      *
 *   write them; TLINK links case-insensitively and exports them in upper  *
 *   case.  Prototypes follow the SDK headers: "(void)", named             *
 *   parameters, no space after commas, EXPORT on exported functions.      *
 *                                                                         *
 **************************************************************************/
#endif

#ifdef GCWINNT
#ifndef MAJORMUD_H
#define MAJORMUD_H

#ifndef STATIC
#define STATIC static          /* functions private to one file (as in the WG2 SDK) */
#endif

/*
Fetch a cached record again after calls that may have reloaded the cache: the
old pointer is dropped first, so it can never be used by mistake.
*/
#define FRESH_RECORD(ptr,fetch) for (;;) {(ptr)=NULL; (ptr)=(fetch); break;}

struct saunam;                     /* GCSP.H (client/server name block)    */

/*--- array sizes ---------------------------------------------------------*/

#define NSPELLCAST   10            /* spells cast on a character           */
#define NINVITEMS   100            /* inventory slots                      */
#define NKEYS        50            /* key slots                            */
#define NSPELLBOOK  100            /* spellbook slots                      */
#define NTRAIL       20            /* rooms a character remembers (track)  */
#define NWORN        20            /* worn-item slots                      */
#define NGROUP        5            /* other members of a group             */
#define NABILITY     30            /* character abilities                  */
#define NDIRS        10            /* directions: n s e w ne nw se sw u d  */
#define NROOMITEMS   17            /* visible items in a room              */
#define NHIDITEMS    15            /* hidden items in a room               */
#define NROOMMONS    15            /* active monsters in a room            */
#define NPLACED      10            /* placed items of a room               */
#define NCURRENCY     5            /* runic, platinum, gold, silver, copper */
#define NITEMABILS   20            /* abilities of an item                 */
#define NSHOPITEMS   20            /* item slots of a shop                 */
#define NRECABILS    10            /* ability slots of a spell/class/race  */
#define NMONITEMS    10            /* items a monster carries              */
#define NMONATTACKS   5            /* attack slots of a monster            */
#define NMONSPELLS    5            /* spell slots of a monster             */
#define NAMTRAIL     10            /* rooms an active monster remembers    */
#define NTOPLIST    100            /* entries of the top list              */
#define NACTTEXTS    11            /* message texts of a social action     */
#define TEXTSIZE   2000            /* text bytes of one WCCTEXT record     */

/*--- flag bits -----------------------------------------------------------*/

#define RF_PROTECTED  0x01         /* room.flags: protected room           */
#define RF_PATROL     0x02         /*   patrollable                        */
#define RF_OWNED      0x04         /*   owned room: owner can CREATE (inf) */
#define RF_SPECALIVE  0x08         /*   specific monster is alive          */
#define RF_CLEANUP    0x10         /*   delete items at cleanup            */
#define RF_ENTRYSPELL 0x20         /*   also cast roomspell on entering    */
#define RF_GANGHOUSE  0x40         /*   gang house                         */

#define GF_DISBANDED  0x01         /* gang.flags: disbanded                */
#define GF_DELETE     0x02         /*   delete at cleanup                  */
#define GF_HIDDEN     0x04         /*   hidden from the top gangs list     */
#define GF_OVERFLOW   0x08         /*   experience has overflowed          */

#define AT_SINGLE     0x01         /* action.targets: no target            */
#define AT_USER       0x02         /*   another user                       */
#define AT_MONSTER    0x04         /*   a monster                          */
#define AT_INVENTORY  0x08         /*   an inventory item                  */
#define AT_FLOOR      0x10         /*   an item on the floor               */
#define AT_KEEP       0x40         /*   not replaced by the database update */

#define AMF_CHARMED   0x01         /* actmon.flags: charmed                */
#define AMF_FOUGHT    0x02         /*   fought this round                  */
#define AMF_TARGETED  0x04         /*   counted as a target                */
#define AMF_DOWN      0x08         /*   knocked down                       */
#define AMF_ATKPEN    0x200        /*   attack penalty                     */

#define USF_TOPTEN    0x01         /* usrstate.flags: TOPTEN list paging   */
#define USF_GANGTOP   0x02         /*   gang TOPTEN list (unused in 1.11p) */
#define USF_GANGLIST  0x04         /*   gang member list paging            */
#define USF_REPORT    0x08         /*   reported-user list paging          */
#define USF_CHARMODE  0x10         /*   character-mode input (inf)         */
#define USF_INACTWARN 0x20         /*   inactivity warning given (inf)     */
#define USF_SYSOPLIST 0x40         /*   sysop user display in progress (inf) */

#define OWN_ROOM      0            /* itemown.owntype: lying in a room     */
#define OWN_USER      1            /*   carried by a player                */
#define OWN_MONSTER   2            /*   carried by an active monster       */
#define OWN_UNKNOWN   3            /*   "Unknown" (objtypes[]); never set  */

#define UPD_RACE      1            /* updrec.type: record that follows     */
#define UPD_CLASS     2
#define UPD_ROOM      3
#define UPD_SHOP      4
#define UPD_ITEM      5
#define UPD_SPELL     6
#define UPD_KNMON     7
#define UPD_MESSAGE   8
#define UPD_TEXT      9
#define UPD_ACTION   10

/***************************************************************************
 *   Named constants                                                       *
 ***************************************************************************/

/*
Names for the numbers the game stores in its records and passes around at
run time: the flag bits of the player record, the type codes of rooms,
exits, shops, items, monsters and spells (each one the index into the
name table in LJNTABLE.C that prints it), the ability numbers, the
user substates of the input handler, and the screen-control strings that
many files repeat.  A name stands for exactly the number or string it
replaces, so a file that switches from a bare number to the name should
compile to the same bytes (a long or
unsigned use may still need its suffix or cast).  Each value was checked
against the code that uses it and against the name table or data file it
comes from.
*/

/*--- player state and option bits ----------------------------------------*/

/*
The four flag words of the player record (struct player): status and
status2 hold the state of the moment (resting, blinded, held, ...),
settings and flags the options a player chooses with SET and notices
that wait for the next logon.  The *_FROMABILS masks are the bits that
come from abilities; update_dynamic_stats() clears them before it applies
the abilities again.  Bits not listed here are never touched by the DLL.
*/

/* player.status: state flags (ST_) */
#define ST_SUICIDE         0x0001  /* player.status: SUICIDE confirmed;    */
                                   /*   the character is deleted           */
#define ST_DRAGGING        0x0002  /*   dragging the player in dragging    */
#define ST_SNEAKING        0x0004  /*   sneaking                           */
#define ST_EXITING         0x0008  /*   leaving the game (X) after a wait  */
#define ST_SEARCHED        0x0010  /*   found hidden items in this room    */
                                   /*   (counted in room.searchers)        */
#define ST_HUNGUP          0x0020  /*   hung up while playing; punished    */
                                   /*   at the next logon                  */
#define ST_JUSTARRIVED     0x0040  /*   entered the room this round; a     */
                                   /*   sneaker is not seen or attacked    */
#define ST_CONFUSED        0x0080  /*   ability Confusion                  */
#define ST_MUTE            0x0100  /*   ability Mute: cannot speak         */
#define ST_TARGETGONE      0x0200  /*   player fought in autocombat has    */
                                   /*   left the room                      */
#define ST_RESTING         0x0400  /*   resting (REST)                     */
#define ST_PARALYSED       0x0800  /*   ability Paralyze                   */
#define ST_BLIND           0x1000  /*   ability Blind User                 */
#define ST_SEEHIDDEN       0x2000  /*   ability See Hidden                 */
#define ST_SPOTTED         0x8000  /*   seen or fought this round: hiding  */
                                   /*   and sneaking are harder            */
#define ST_FROMABILS       0x3980  /*   the bits set from abilities,       */
                                   /*   cleared before re-applying them    */

/* player.status2: more state flags (ST2_) */
#define ST2_NAMECHECK      0x0001  /* player.status2: name check of a new  */
                                   /*   character in progress              */
#define ST2_SLOWED         0x0002  /*   ability Slowness                   */
#define ST2_QUICKENED      0x0004  /*   ability Quickness                  */
#define ST2_ATTACKED       0x0008  /*   attacked this round (becomes       */
                                   /*   ST_SPOTTED at the next round)      */
#define ST2_AREATARGET     0x0010  /*   counted as a target of the area    */
                                   /*   spell being cast                   */
#define ST2_HELD           0x0020  /*   ability Hold person                */
#define ST2_STATRESET      0x0040  /*   stats reset on loading an old      */
                                   /*   record; not yet in the realm       */
#define ST2_AFRAID         0x0080  /*   ability Flee: too afraid to fight  */
#define ST2_MEDITATING     0x0100  /*   meditating (MEDITATE)              */
#define ST2_KNOCKEDDOWN    0x0200  /*   smashed to the ground (stunned)    */
#define ST2_EXPMARKED      0x2000  /*   set by SYSOP EXPERIENCE after a    */
                                   /*   restructure; never tested          */
#define ST2_FROMABILS      0x00A6  /*   the bits set from abilities,       */
                                   /*   cleared before re-applying them    */

/* player.settings: options and account state (PS_) */
#define PS_BLINDFOLLOW     0x0001  /* player.settings: follow mode Blind   */
#define PS_ATKINTERRUPT    0x0002  /*   attack interrupts on               */
#define PS_CANCAST         0x0004  /*   may still cast this round (set     */
                                   /*   each round, cleared by a cast)     */
#define PS_NORECEIVE       0x0008  /*   receiving items disabled           */
#define PS_EVILWARN        0x0010  /*   warn before an evil act            */
#define PS_NOTELEPATH      0x0020  /*   telepaths (whispers) not allowed   */
#define PS_EVILADDED       0x0040  /*   evil points were charged; never    */
                                   /*   tested (meaning inferred)          */
#define PS_OLDBLOCKENT     0x0080  /*   old place of the block-entrance    */
                                   /*   option, moved to PF_NOENTRYMSG     */
#define PS_BRIEFTALK       0x0100  /*   talking responses Brief            */
#define PS_NOACTIONS       0x0200  /*   social actions turned off          */
#define PS_KEEPEXP         0x0400  /*   keep some exp on death             */
#define PS_TECHNICAL       0x0800  /*   message style Technical            */
#define PS_VALIDATED       0x2000  /*   name checked; record may be saved  */
#define PS_NOTOPTEN        0x4000  /*   left out of TOPTEN (sysop)         */
#define PS_PAYING          0x8000  /*   account had the save key when      */
                                   /*   entering (paying account)          */

/* player.flags: options and pending notices (PF_) */
#define PF_NOENTRYMSG      0x0001  /* player.flags: block entrance message */
#define PF_NOGOSSIP        0x0002  /*   gossip off                         */
#define PF_NOAUCTION       0x0004  /*   auction off                        */
#define PF_GANGONLINE      0x0008  /*   view gang members: online only     */
#define PF_SPLITSCREEN     0x0010  /*   ANSI split-screen mode; never set  */
                                   /*   by the DLL (inferred)              */
#define PF_CLASSSTEALTH    0x0020  /*   stealth from Class Stealth         */
#define PF_RACESTEALTH     0x0040  /*   stealth from Race Stealth          */
#define PF_RACECHANGED     0x0080  /*   one-time race/class change used    */
#define PF_LIEUTENANT      0x0100  /*   gang lieutenant                    */
#define PF_PROMOTED        0x0200  /*   promoted while offline (notice)    */
#define PF_DEMOTED         0x0400  /*   demoted while offline (notice)     */
#define PF_HOUSECLOSED     0x0800  /*   gang house closed (notice)         */
#define PF_HOUSEITEMS      0x1000  /*   gang house items taken (notice)    */
#define PF_NEWEXP          0x2000  /*   experience is on the 1.11 system   */
#define PF_SOLDDEED        0x4000  /*   sold to a deed shop; may not buy   */
                                   /*   a deed again                       */

/*--- exit and spell flags ------------------------------------------------*/

/* room.exitpar1s of a Hidden exit: flags (EXF_) */
#define EXF_PASSABLE       0x0001  /* Hidden exit, exitpar1s: passable     */
#define EXF_NEEDSEARCH     0x0002  /*   must be found by searching         */
#define EXF_VISSEARCHED    0x0004  /*   found by a search, now visible;    */
                                   /*   hidden again by the background     */
#define EXF_VISBLOCKED     0x0008  /*   visible but blocked                */
#define EXF_BLOCKED1       0x0010  /*   "FLAG_BLOCKED_1"; BLOCKED_1..n are */
                                   /*   set together when the exit is      */
                                   /*   blocked again, n = |exitpar2s|     */
#define EXF_BLOCKED2       0x0020  /*   "FLAG_BLOCKED_2"                   */
#define EXF_BLOCKED3       0x0040  /*   "FLAG_BLOCKED_3"                   */
#define EXF_BLOCKED4       0x0080  /*   "FLAG_BLOCKED_4"                   */
#define EXF_BLOCKED5       0x0100  /*   "FLAG_BLOCKED_5"                   */
#define EXF_BLOCKED6       0x0200  /*   "FLAG_BLOCKED_6"                   */
#define EXF_BLOCKED7       0x0400  /*   "FLAG_BLOCKED_7"                   */
#define EXF_BLOCKED8       0x0800  /*   "FLAG_BLOCKED_8"                   */
#define EXF_BLOCKED9       0x1000  /*   "FLAG_BLOCKED_9"                   */
#define EXF_BLOCKED10      0x2000  /*   "FLAG_BLOCKED_10"                  */

/* spell.flags (SPF_) */
#define SPF_ALTMSG           0x01  /* spell.flags: alternate messaging     */

/*--- record type codes ---------------------------------------------------*/

/*
Type codes of the records.  Most groups number the entries of a name
table in LJNTABLE.C (named in each heading), and the comment quotes the
table's text, so the name matches what the sysop sees.  The exceptions
are said in the heading: ITEM_ follows the code, not itemtypes[], whose
stray "Shield" entry shifts every name from type 2 up (an original
defect the table bytes keep); MATK_, SRES_, MLV_ and SL_ have no table.
*/

/* directions: index of room.exits[] and dirnames[] (DIR_) */
#define DIR_NORTH               0  /* direction: north                     */
#define DIR_SOUTH               1  /*   south                              */
#define DIR_EAST                2  /*   east                               */
#define DIR_WEST                3  /*   west                               */
#define DIR_NE                  4  /*   northeast                          */
#define DIR_NW                  5  /*   northwest                          */
#define DIR_SE                  6  /*   southeast                          */
#define DIR_SW                  7  /*   southwest                          */
#define DIR_UP                  8  /*   up                                 */
#define DIR_DOWN                9  /*   down                               */
#define DIR_AUTOUSE            11  /* use_..._target() dir: Auto Use in    */
                                   /*   combat, not a direction            */

/* room.exittypes[]: exit types, exittypes[] (EXIT_) */
#define EXIT_NORMAL             0  /* exit type: "Normal"                  */
#define EXIT_SPELL              1  /*   "Spell"                            */
#define EXIT_KEY                2  /*   "Key" (PICKLOCK, BASH, OPEN)       */
#define EXIT_ITEM               3  /*   "Item"                             */
#define EXIT_TOLL               4  /*   "Toll"                             */
#define EXIT_ACTION             5  /*   "Action"                           */
#define EXIT_HIDDEN             6  /*   "Hidden" (EXF_ flags in par1)      */
#define EXIT_DOOR               7  /*   "Door" (BASH, OPEN)                */
#define EXIT_MAPCHANGE          8  /*   "Map Change"                       */
#define EXIT_TRAP               9  /*   "Trap"                             */
#define EXIT_TEXT              10  /*   "Text"                             */
#define EXIT_GATE              11  /*   "Gate"                             */
#define EXIT_REMOTE            12  /*   "Remote Action"                    */
#define EXIT_CLASS             13  /*   "Class"                            */
#define EXIT_RACE              14  /*   "Race"                             */
#define EXIT_LEVEL             15  /*   "Level"                            */
#define EXIT_TIMED             16  /*   "Timed"                            */
#define EXIT_TICKET            17  /*   "Ticket"                           */
#define EXIT_USERCOUNT         18  /*   "User Count"                       */
#define EXIT_BLOCKGUARD        19  /*   "Block Guard"                      */
#define EXIT_ALIGNMENT         20  /*   "Alignment"                        */
#define EXIT_DELAY             21  /*   "Delay"                            */
#define EXIT_CAST              22  /*   "Cast"                             */
#define EXIT_ABILITY           23  /*   "Ability"                          */
#define EXIT_SPELLTRAP         24  /*   "Spell Trap"                       */

/* room.type: room types, roomtypes[] (ROOM_) */
#define ROOM_NORMAL             0  /* room type: "Normal"                  */
#define ROOM_SHOP               1  /*   "Shop" (shopnum is the shop)       */
#define ROOM_ARENA              2  /*   "Arena"                            */
#define ROOM_LAIR               3  /*   "Lair" (monsters are generated)    */
#define ROOM_HOTEL              4  /*   "Hotel"                            */
#define ROOM_COLLISEUM          5  /*   "Colliseum" (sic)                  */
#define ROOM_JAIL               6  /*   "Jail"                             */
#define ROOM_LIBRARY            7  /*   "Library"                          */

/* room.ganghouse: gang houses, ganghouses[] (GH_) */
#define GH_NONE                 0  /* gang house: "None"                   */
#define GH_RED                  1  /*   "Red Gang House"                   */
#define GH_ORANGE               2  /*   "Orange Gang House"                */
#define GH_YELLOW               3  /*   "Yellow Gang House"                */
#define GH_GREEN                4  /*   "Green Gang House"                 */
#define GH_VIOLET               5  /*   "Violet Gang House"                */
#define GH_BLUE                 6  /*   "Blue Gang House"                  */
#define GH_BLACK                7  /*   "Black Gang House"                 */
#define GH_SILVER               8  /*   "Silver Gang House"                */
#define GH_GOLD                 9  /*   "Gold Gang House"                  */
#define GH_WHITE               10  /*   "White Gang House" (the last)      */

/* shop.type: shop types, shoptypes[] (SHOP_) */
#define SHOP_GENERAL            0  /* shop type: "General"                 */
#define SHOP_WEAPONS            1  /*   "Weapons"                          */
#define SHOP_ARMOUR             2  /*   "Armour"                           */
#define SHOP_ITEMS              3  /*   "Items"                            */
#define SHOP_SPELLS             4  /*   "Spells"                           */
#define SHOP_HOSPITAL           5  /*   "Hospital"                         */
#define SHOP_TAVERN             6  /*   "Tavern"                           */
#define SHOP_BANK               7  /*   "Bank" (DEPOSIT, WITHDRAW)         */
#define SHOP_TRAINING           8  /*   "Training" (TRAIN)                 */
#define SHOP_INN                9  /*   "Inn"                              */
#define SHOP_SPECIFIC          10  /*   "Specific"                         */
#define SHOP_GANG              11  /*   "Gang Shop" (STOCK, UNSTOCK)       */
#define SHOP_DEED              12  /*   "Deed Shop" (gang house deeds)     */

/* item.type: item types (ITEM_); itemtypes[] has a stray "Shield" */
#define ITEM_ARMOUR             0  /* item type: armour                    */
#define ITEM_WEAPON             1  /*   weapon                             */
#define ITEM_PROJECTILE         2  /*   projectile (thrown)                */
#define ITEM_SPECIAL            3  /*   special (statues etc., inferred)   */
#define ITEM_FOOD               4  /*   food (EAT)                         */
#define ITEM_DRINK              5  /*   drink (DRINK)                      */
#define ITEM_LIGHT              6  /*   light source (LIGHT)               */
#define ITEM_KEY                7  /*   key (kept in the key slots)        */
#define ITEM_CONTAINER          8  /*   container (OPEN)                   */
#define ITEM_SCROLL             9  /*   scroll (Link to Spell)             */
#define ITEM_GENERAL           10  /*   general (inferred)                 */

/* item.worn: wear locations, wornlocs[] (WORN_) */
#define WORN_NOWHERE            0  /* worn location: "Nowhere"             */
#define WORN_WORN               1  /*   "Worn"                             */
#define WORN_HEAD               2  /*   "Head"                             */
#define WORN_HANDS              3  /*   "Hands"                            */
#define WORN_FINGER             4  /*   "Finger" (first ring)              */
#define WORN_FEET               5  /*   "Feet"                             */
#define WORN_ARMS               6  /*   "Arms"                             */
#define WORN_BACK               7  /*   "Back"                             */
#define WORN_NECK               8  /*   "Neck"                             */
#define WORN_LEGS               9  /*   "Legs"                             */
#define WORN_WAIST             10  /*   "Waist"                            */
#define WORN_TORSO             11  /*   "Torso"                            */
#define WORN_OFFHAND           12  /*   "Off-Hand" (shield)                */
#define WORN_FINGER2           13  /*   "Finger" (second ring)             */
#define WORN_WRIST             14  /*   "Wrist" (first bracelet)           */
#define WORN_EARS              15  /*   "Ears"                             */
#define WORN_WORN2             16  /*   "Worn" (second)                    */
#define WORN_WRIST2            17  /*   "Wrist" (second bracelet)          */
#define WORN_EYES              18  /*   "Eyes"                             */
#define WORN_FACE              19  /*   "Face"                             */

/* item.wpntype: weapon types, weapontypes[] (WPN_) */
#define WPN_1HBLUNT             0  /* weapon type: "1-Handed Blunt"        */
#define WPN_2HBLUNT             1  /*   "2-Handed Blunt"                   */
#define WPN_1HSHARP             2  /*   "1-Handed Sharp"                   */
#define WPN_2HSHARP             3  /*   "2-Handed Sharp"                   */

/* item.armtype, class.armour: armour types, armourtypes[] (ARM_) */
#define ARM_NATURAL             0  /* armour type: "Natural"               */
#define ARM_ROBES               1  /*   "Robes"                            */
#define ARM_PADDED              2  /*   "Padded"                           */
#define ARM_SOFTLEATHER         3  /*   "Soft Leather"                     */
#define ARM_SOFTSTUDDED         4  /*   "Soft Studded Leather"             */
#define ARM_RIGIDLEATHER        5  /*   "Rigid Leather"                    */
#define ARM_RIGIDSTUDDED        6  /*   "Studded Rigid Leather"            */
#define ARM_CHAINMAIL           7  /*   "Chainmail"                        */
#define ARM_SCALEMAIL           8  /*   "Scalemail"                        */
#define ARM_PLATEMAIL           9  /*   "Platemail"                        */

/* class.weapon: weapons a class may use, weaponclasses[] (WCLS_) */
#define WCLS_1HBLUNT            0  /* class weapons: "1-handed Blunt"      */
#define WCLS_2HBLUNT            1  /*   "2-handed Blunt"                   */
#define WCLS_1HSHARP            2  /*   "1-handed Sharp"                   */
#define WCLS_2HSHARP            3  /*   "2-handed Sharp"                   */
#define WCLS_ANY1H              4  /*   "Any 1-handed"                     */
#define WCLS_ANY2H              5  /*   "Any 2-handed"                     */
#define WCLS_ANYSHARP           6  /*   "Any Sharp"                        */
#define WCLS_ANYBLUNT           7  /*   "Any Blunt"                        */
#define WCLS_ALL                8  /*   "All Weapons"                      */
#define WCLS_LIMITED            9  /*   "Limited"                          */

/* item.currency: currencies, currnames[] (CUR_) */
#define CUR_COPPER              0  /* currency: copper farthings           */
#define CUR_SILVER              1  /*   silver nobles                      */
#define CUR_GOLD                2  /*   gold crowns                        */
#define CUR_PLATINUM            3  /*   platinum pieces                    */
#define CUR_RUNIC               4  /*   the sysop-named fifth currency     */
#define CUR_UNDEFINED           5  /*   "Undefined" (currname1[] only)     */

/* monster.montype, actmon.montype: monster types, montypes[] (MTYPE_) */
#define MTYPE_LAIR              0  /* monster type: "Lair"                 */
#define MTYPE_WANDERER          1  /*   "Wanderer"                         */
#define MTYPE_NPC               2  /*   "NPC"                              */
#define MTYPE_LIVING            3  /*   "Living"                           */
#define MTYPE_RANDOM            4  /*   "Random"                           */
#define MTYPE_GUARD             5  /*   "Guard"                            */
#define MTYPE_GROUP1            6  /*   "Group 1"                          */
#define MTYPE_GROUP2            7  /*   "Group 2"                          */
#define MTYPE_GROUP3            8  /*   "Group 3"                          */
#define MTYPE_GROUP4            9  /*   "Group 4"                          */
#define MTYPE_GROUP5           10  /*   "Group 5"                          */
#define MTYPE_GROUP6           11  /*   "Group 6"                          */
#define MTYPE_GROUP7           12  /*   "Group 7"                          */
#define MTYPE_GROUP8           13  /*   "Group 8"                          */
#define MTYPE_GROUP9           14  /*   "Group 9"                          */
#define MTYPE_GROUP10          15  /*   "Group 10"                         */
#define MTYPE_GROUP11          16  /*   "Group 11"                         */
#define MTYPE_GROUP12          17  /*   "Group 12"                         */
#define MTYPE_GROUP13          18  /*   "Group 13"                         */
#define MTYPE_GROUP14          19  /*   "Group 14"                         */
#define MTYPE_GROUP15          20  /*   "Group 15"                         */
#define MTYPE_GROUP16          21  /*   "Group 16"                         */
#define MTYPE_GROUP17          22  /*   "Group 17"                         */
#define MTYPE_GROUP18          23  /*   "Group 18"                         */
#define MTYPE_GROUP19          24  /*   "Group 19"                         */
#define MTYPE_GROUP20          25  /*   "Group 20"                         */
#define MTYPE_GROUP21          26  /*   "Group 21"                         */
#define MTYPE_GROUP22          27  /*   "Group 22"                         */
#define MTYPE_GROUP23          28  /*   "Group 23"                         */
#define MTYPE_GROUP24          29  /*   "Group 24"                         */
#define MTYPE_GROUP25          30  /*   "Group 25"                         */
#define MTYPE_GROUP26          31  /*   "Group 26"                         */
#define MTYPE_GROUP27          32  /*   "Group 27"                         */
#define MTYPE_GROUP28          33  /*   "Group 28"                         */
#define MTYPE_GROUP29          34  /*   "Group 29"                         */
#define MTYPE_GROUP30          35  /*   "Group 30"                         */
#define MTYPE_ARENA            36  /*   "Arena"                            */
#define MTYPE_ANGEL            37  /*   "Angel"                            */
#define MTYPE_QUEST            38  /*   "Quest"                            */

/* monster.alignment, actmon.alignment: alignments[] (ALIGN_) */
#define ALIGN_GOOD              0  /* alignment: "Good"                    */
#define ALIGN_EVIL              1  /*   "Evil"                             */
#define ALIGN_CHAOTICEVIL       2  /*   "Chaotic Evil"                     */
#define ALIGN_NEUTRAL           3  /*   "Neutral"                          */
#define ALIGN_LAWFULGOOD        4  /*   "Lawful Good"                      */
#define ALIGN_NEUTRALEVIL       5  /*   "Neutral Evil"                     */
#define ALIGN_LAWFULEVIL        6  /*   "Lawful Evil"                      */

/* monster.grouprole, actmon.grouprole: followtypes[] (FOLLOW_) */
#define FOLLOW_SOLO             0  /* group role: "Solo"                   */
#define FOLLOW_LEADER           1  /*   "Leader" (others follow it)        */
#define FOLLOW_FOLLOWER         2  /*   "Follower" (follows a leader)      */
#define FOLLOW_STATIONARY       3  /*   "Stationary" (never moves)         */

/* monster.gender: pronouns[] (GENDER_) */
#define GENDER_IT               0  /* monster gender: "It"                 */
#define GENDER_HE               1  /*   "He"                               */
#define GENDER_SHE              2  /*   "She"                              */

/* monster.atktypes[]: attack types (MATK_) */
#define MATK_NONE               0  /* monster attack: unused slot          */
#define MATK_NORMAL             1  /*   normal (weapon) attack             */
#define MATK_SPELL              2  /*   casts a spell                      */
#define MATK_ROB                3  /*   robs the player                    */

/* spell.type: spell types, spelltypes[] (SPT_) */
#define SPT_AUTOCOMBAT          0  /* spell type: "Auto-Combat"            */
#define SPT_POISON              1  /*   "Poison"                           */
#define SPT_CHANGEME            2  /*   "Change me" (sic, placeholder)     */
#define SPT_GENERAL             3  /*   "General"                          */

/* spell.target: spell targets, spelltargets[] (TGT_) */
#define TGT_SINGLE              0  /* spell target: "Single"               */
#define TGT_SELF                1  /*   "Self"                             */
#define TGT_SELFORSINGLE        2  /*   "Self or Single"                   */
#define TGT_DIVAREA             3  /*   "Divided Area Not You"             */
#define TGT_MONSTER             4  /*   "Monster"                          */
#define TGT_DIVAREAINCL         5  /*   "Divided Area Incl. You"           */
#define TGT_ANY                 6  /*   "Any"                              */
#define TGT_ITEM                7  /*   "Item"                             */
#define TGT_MONORSINGLE         8  /*   "Monster or Single"                */
#define TGT_DIVATTACK           9  /*   "Divided Attack Area"              */
#define TGT_DIVPARTY           10  /*   "Divided Party Area"               */
#define TGT_FULLAREA           11  /*   "Full Area"                        */
#define TGT_FULLATTACK         12  /*   "Full Attack Area"                 */
#define TGT_FULLPARTY          13  /*   "Full Party Area"                  */

/* spell.magery, class.magery: magerytypes[] (MAGERY_) */
#define MAGERY_NONE             0  /* magery: "None"                       */
#define MAGERY_MAGE             1  /*   "Mage"                             */
#define MAGERY_PRIEST           2  /*   "Priest"                           */
#define MAGERY_DRUID            3  /*   "Druid"                            */
#define MAGERY_BARD             4  /*   "Bard"                             */
#define MAGERY_KAI              5  /*   "Kai" (powers, kai not mana)       */

/* spell.element: attack elements, resisttypes[] (ELEM_) */
#define ELEM_COLD               0  /* spell element: "Cold"                */
#define ELEM_HOT                1  /*   "Hot"                              */
#define ELEM_STONE              2  /*   "Stone"                            */
#define ELEM_LIGHTNING          3  /*   "Lightening" (sic)                 */
#define ELEM_NORMAL             4  /*   "Normal"                           */
#define ELEM_WATER              5  /*   "Water"                            */
#define ELEM_POISON             6  /*   "Poison"                           */

/* spell.resstat: stat that resists, statnames[] (RSTAT_) */
#define RSTAT_MR                0  /* resist stat: "Magic Resistance"      */
#define RSTAT_STR               1  /*   "Strength"                         */
#define RSTAT_AGI               2  /*   "Agility"                          */
#define RSTAT_HEA               3  /*   "Health"                           */
#define RSTAT_INT               4  /*   "Intellect"                        */
#define RSTAT_WIS               5  /*   "Wisdom"                           */
#define RSTAT_CHA               6  /*   "Charm"                            */

/* spell.resmode: when magic resistance is rolled (SRES_) */
#define SRES_NEVER              0  /* resist mode: never                   */
#define SRES_ANTIMAG            1  /*   only if the target has Anti Magic  */
#define SRES_ALWAYS             2  /*   always                             */

/* player.msglevel: message levels (MLV_) */
#define MLV_HIGH                0  /* message level: "High"                */
#define MLV_MEDIUM             10  /*   "Medium"                           */
#define MLV_LOW                20  /*   "Low"                              */

/* player.statline: status line modes (SL_) */
#define SL_OFF                  0  /* status line: "Off"                   */
#define SL_ON                   1  /*   "On"                               */
#define SL_FULL                 2  /*   "Full"                             */

/* materials[]: item materials (MAT_); unused table */
#define MAT_IRON                0  /* material: "Iron" (no field known)    */
#define MAT_STEEL               1  /*   "Steel"                            */
#define MAT_BRONZE              2  /*   "Bronze"                           */
#define MAT_SILVER              3  /*   "Silver"                           */
#define MAT_GOLD                4  /*   "Gold"                             */
#define MAT_PLATINUM            5  /*   "Platinum"                         */
#define MAT_COTTON              6  /*   "Cotton"                           */

/*--- ability numbers -----------------------------------------------------*/

/*
Ability numbers.  Characters (player.abils[]), items (item.abilities[]),
spells, classes, races and known monsters (abilities[]) carry ability
slots: an ability number with a value beside it (abilvals[]).  The number
picks what the slot does, the value says how much (or which spell, room,
item or text block it refers to).  The names are the module's own: the
number is the index into abilnames[] (LJNABIL, seg45:0000), and each
comment below quotes that table's text exactly.  get_user_ability_value()
and its relatives (LJNABIL) total a number over everything a character or
monster carries; the spell, combat and item code test the numbers directly.
*/
/* ability numbers: index into abilnames[], text quoted */
#define ABL_NONE                0  /* "No ability"                         */
#define ABL_DAMAGENOARMOUR      1  /* "Inflict Damage Ignoring Armour"     */
#define ABL_DEFENCE             2  /* "Alter Defence Value"                */
#define ABL_COLDDEFENCE         3  /* "Alter Cold Attack Damage (Defence)" */
#define ABL_DAMAGE              4  /* "Alter Damage (Attacking)"           */
#define ABL_HOTDEFENCE          5  /* "Alter Hot Attack Damage (Defence)"  */
#define ABL_ENSLAVE             6  /* "Enslave Creature"                   */
#define ABL_DAMAGERESIST        7  /* "Alter Damage Resistance Value"      */
#define ABL_STEALHP             8  /* "Steal Hit Points"                   */
#define ABL_SHADOWSTEALTH       9  /* "Shadow Stealth"                     */
#define ABL_SHIELD             10  /* "Protective Shield"                  */
#define ABL_ENERGY             11  /* "Alter Energy Level"                 */
#define ABL_SUMMON             12  /* "Summon Creature"                    */
#define ABL_USERLIGHT          13  /* "Alter User Light"                   */
#define ABL_ROOMLIGHT          14  /* "Alter Room Light"                   */
#define ABL_HUNGER             15  /* "Alter Hunger"                       */
#define ABL_THIRST             16  /* "Alter Thirst"                       */
#define ABL_DAMAGEARMOUR       17  /* "Inflict Damage on Armour"           */
#define ABL_HEAL               18  /* "Heal"                               */
#define ABL_POISON             19  /* "Poison"                             */
#define ABL_CUREPOISON         20  /* "Cure Poison"                        */
#define ABL_POISONIMMUNE       21  /* "Poison Immunity"                    */
#define ABL_AVBLESS            22  /* "Alter AV (Bless)"                   */
#define ABL_KILLDEAD           23  /* "Kill Dead"                          */
#define ABL_DEFVSEVIL          24  /* "Alter defence against Evil"         */
#define ABL_DEFVSGOOD          25  /* "Alter defence against Good"         */
#define ABL_DETECTMAGIC        26  /* "Detect Magic"                       */
#define ABL_STEALTH            27  /* "Stealth"                            */
#define ABL_MAGICAL            28  /* "Magical"                            */
#define ABL_PUNCH              29  /* "Punch"                              */
#define ABL_KICK               30  /* "Kick"                               */
#define ABL_BASH               31  /* "Bash"                               */
#define ABL_SMASH              32  /* "Smash"                              */
#define ABL_KILLBLOW           33  /* "Killblow"                           */
#define ABL_DODGE              34  /* "Dodge"                              */
#define ABL_JUMPKICK           35  /* "Jumpkick"                           */
#define ABL_MAGICRESIST        36  /* "Magic Resistance"                   */
#define ABL_PICKLOCKS          37  /* "Picklocks"                          */
#define ABL_TRACKING           38  /* "Tracking"                           */
#define ABL_THIEVERY           39  /* "Thievery"                           */
#define ABL_FINDTRAPS          40  /* "Find Traps"                         */
#define ABL_DISARMTRAPS        41  /* "Disarm Traps"                       */
#define ABL_LINKSPELL          42  /* "Link to Spell"                      */
#define ABL_ONETIMECAST        43  /* "One Time Cast"                      */
#define ABL_INTELLECT          44  /* "Alter Intellect"                    */
#define ABL_WISDOM             45  /* "Alter Wisdom"                       */
#define ABL_STRENGTH           46  /* "Alter Strength"                     */
#define ABL_HEALTH             47  /* "Alter Health"                       */
#define ABL_AGILITY            48  /* "Alter Agility"                      */
#define ABL_CHARM              49  /* "Alter Charm"                        */
#define ABL_QUEST              50  /* "Quest"                              */
#define ABL_ANTIMAGIC          51  /* "Anti Magic"                         */
#define ABL_EVILINCOMBAT       52  /* "Evil in Combat"                     */
#define ABL_BLINDINGLIGHT      53  /* "Blinding Light"                     */
#define ABL_GENLIGHT           54  /* "Alter General Light"                */
#define ABL_GENLIGHTTIME       55  /* "Alter General Light Duration"       */
#define ABL_RECHARGE           56  /* "Recharge Item"                      */
#define ABL_SEEHIDDEN          57  /* "See Hidden"                         */
#define ABL_CRITICAL           58  /* "Alter Critical Hit Chance"          */
#define ABL_CLASSITEM          59  /* "Class Item Inclusion"               */
#define ABL_FLEE               60  /* "Flee"                               */
#define ABL_AFFECTEXIT         61  /* "Affect Exit"                        */
#define ABL_EVILCHANCE         62  /* "Alter Evil Chance"                  */
#define ABL_EXPERIENCE         63  /* "Alter Experience"                   */
#define ABL_ADDCP              64  /* "Add CP"                             */
#define ABL_RESISTSTONE        65  /* "Resist Stone"                       */
#define ABL_RESISTLIGHTNING    66  /* "Resist Lightning"                   */
#define ABL_QUICKNESS          67  /* "Quickness"                          */
#define ABL_SLOWNESS           68  /* "Slowness"                           */
#define ABL_MANA               69  /* "Mana"                               */
#define ABL_SPELLCASTING       70  /* "Spellcasting"                       */
#define ABL_CONFUSION          71  /* "Confusion"                          */
#define ABL_DAMAGESHIELD       72  /* "Damaging shield"                    */
#define ABL_DISPELMAGIC        73  /* "Dispell magic"                      */
#define ABL_HOLDPERSON         74  /* "Hold person"                        */
#define ABL_PARALYZE           75  /* "Paralyze"                           */
#define ABL_MUTE               76  /* "Mute"                               */
#define ABL_PERCEPTION         77  /* "Perception"                         */
#define ABL_ANIMAL             78  /* "Animal"                             */
#define ABL_MAGEBIND           79  /* "Magebind"                           */
#define ABL_AFFECTSANIMAL      80  /* "Affects Animal"                     */
#define ABL_FREEDOM            81  /* "Freedom"                            */
#define ABL_CURSED             82  /* "Cursed"                             */
#define ABL_MAJORCURSE         83  /* "Major Curse"                        */
#define ABL_REMOVECURSE        84  /* "Remove Curse"                       */
#define ABL_SHATTER            85  /* "Shatter"                            */
#define ABL_QUALITY            86  /* "Quality"                            */
#define ABL_ENERGYUSE          87  /* "Alter Energy Usage"                 */
#define ABL_ALTERHP            88  /* "Alter HP"                           */
#define ABL_PUNCHAV            89  /* "Alter Punch AV"                     */
#define ABL_KICKAV             90  /* "Alter Kick AV"                      */
#define ABL_JUMPKICKAV         91  /* "Alter Jumpkick AV"                  */
#define ABL_PUNCHDMG           92  /* "Alter Punch DMG"                    */
#define ABL_KICKDMG            93  /* "Alter Kick DMG"                     */
#define ABL_JUMPKICKDMG        94  /* "Alter Jumpkick DMG"                 */
#define ABL_SLAY               95  /* "Slay"                               */
#define ABL_ENCUMBRANCE        96  /* "Alter Encumbrance"                  */
#define ABL_GOOD               97  /* "Good Aligned"                       */
#define ABL_EVIL               98  /* "Evil Aligned"                       */
#define ABL_DRPERCENT          99  /* "Alter DR by percent"                */
#define ABL_LOYALITEM         100  /* "Loyal Item"                         */
#define ABL_CONFUSEMSG        101  /* "Confuse Message"                    */
#define ABL_RACESTEALTH       102  /* "Race Stealth"                       */
#define ABL_CLASSSTEALTH      103  /* "Class Stealth"                      */
#define ABL_DEFENCEMOD        104  /* "Defence Modifier"                   */
#define ABL_AVCURSE           105  /* "Alter AV (Curse)"                   */
#define ABL_AVTHIRD           106  /* "3rd Alter Attack Value"             */
#define ABL_BLINDUSER         107  /* "Blind User"                         */
#define ABL_AFFECTSLIVING     108  /* "Affects Living"                     */
#define ABL_NONLIVING         109  /* "Non Living"                         */
#define ABL_NOTGOOD           110  /* "Not Good Aligned"                   */
#define ABL_NOTEVIL           111  /* "Not Evil Aligned"                   */
#define ABL_NEUTRAL           112  /* "Neutral Aligned"                    */
#define ABL_NOTNEUTRAL        113  /* "Not Neutral Aligned"                */
#define ABL_AUTOUSE           114  /* "Auto Use Abilities"                 */
#define ABL_DESCMSG           115  /* "Descriptive Message"                */
#define ABL_BACKSTABAV        116  /* "Alter Backstab Attack Value"        */
#define ABL_BACKSTABMIN       117  /* "Alter Backstab Min. Damage"         */
#define ABL_BACKSTABMAX       118  /* "Alter Backstab Max. Damage"         */
#define ABL_DELCLEANUP        119  /* "Delete at cleanup"                  */
#define ABL_STARTMSG          120  /* "Starting Message"                   */
#define ABL_RECHARGECLEANUP   121  /* "Recharge at cleanup"                */
#define ABL_REMOVESPELL       122  /* "Remove spell"                       */
#define ABL_HEALRATE          123  /* "Alter healing rate"                 */
#define ABL_NEGATE            124  /* "Negate ability"                     */
#define ABL_QUEST1            125  /* "Quest type one"                     */
#define ABL_QUEST2            126  /* "Quest type two"                     */
#define ABL_QUEST3            127  /* "Quest type three"                   */
#define ABL_QUEST4            128  /* "Quest type four"                    */
#define ABL_QUEST5            129  /* "Quest type five"                    */
#define ABL_QUEST6            130  /* "Quest type six"                     */
#define ABL_QUEST7            131  /* "Quest type seven"                   */
#define ABL_QUEST8            132  /* "Quest type eight"                   */
#define ABL_QUEST9            133  /* "Quest type nine"                    */
#define ABL_QUEST10           134  /* "Quest type ten"                     */
#define ABL_MINLEVEL          135  /* "Minimum level allowed"              */
#define ABL_MAXLEVEL          136  /* "Maximum level allowed"              */
#define ABL_SHOCKMSG          137  /* "Shockshield Message"                */
#define ABL_VISIBLEPLACED     138  /* "Visible Placed Item"                */
#define ABL_SPELLIMMUNE       139  /* "Spell Immunity"                     */
#define ABL_TELEPORTROOM      140  /* "Teleport Room"                      */
#define ABL_TELEPORTMAP       141  /* "Teleport Map"                       */
#define ABL_HITMAGICAL        142  /* "Hit Magical"                        */
#define ABL_CLEARITEM         143  /* "Clear Item"                         */
#define ABL_NONMAGICAL        144  /* "Non Magical Spell"                  */
#define ABL_MANARATE          145  /* "Alter Mana Regeneration"            */
#define ABL_GUARDED           146  /* "Guarded by Monster"                 */
#define ABL_RESISTWATER       147  /* "Resist Water"                       */
#define ABL_TEXTBLOCK         148  /* "Trigger Text Block"                 */
#define ABL_DELINVCLEANUP     149  /* "Delete from inventory at cleanup"   */
#define ABL_HEALMANA          150  /* "Heal Mana"                          */
#define ABL_ENDCAST           151  /* "Cast on ending"                     */
#define ABL_RUNE              152  /* "Rune"                               */
#define ABL_TERMSPELL         153  /* "Terminate Spell"                    */
#define ABL_KEEPVISIBLE       154  /* "Remain Visible at cleanup"          */
#define ABL_DEATHTEXT         155  /* "Death text block"                   */
#define ABL_QUESTITEM         156  /* "Quest item"                         */
#define ABL_SCATTER           157  /* "Scatter items"                      */
#define ABL_REQTOHIT          158  /* "Required to hit"                    */
#define ABL_KAIBIND           159  /* "Kai Bind"                           */
#define ABL_GIVESPELL         160  /* "Give Spell (temporarily)"           */
#define ABL_OPENDOOR          161  /* "Open Door"                          */
#define ABL_LORE              162  /* "Lore"                               */
#define ABL_COMPONENT         163  /* "Spell Component"                    */
#define ABL_ENDCASTCHANCE     164  /* "Cast on ending chance"              */
#define ABL_SPELLDAMAGE       165  /* "Alter spell damage"                 */
#define ABL_SPELLDURATION     166  /* "Alter spell duration"               */
#define ABL_UNEQUIP           167  /* "Unequip item"                       */
#define ABL_EQUIP             168  /* "Equip item"                         */
#define ABL_CANNOTWEAR        169  /* "Cannot wear location"               */
#define ABL_SLEEP             170  /* "Put to sleep"                       */
#define ABL_INVISIBLE         171  /* "Invisibility"                       */
#define ABL_SEEINVISIBLE      172  /* "See Invisible"                      */
#define ABL_SCRY              173  /* "Scry"                               */
#define ABL_STEALMANA         174  /* "Steal Mana"                         */
#define ABL_STEALHPTOMANA     175  /* "Steal HP to Mana"                   */
#define ABL_STEALMANATOHP     176  /* "Steal Mana to HP"                   */
#define ABL_SPELLCOLOURS      177  /* "Spell Colours"                      */
#define ABL_SHADOWFORM        178  /* "Shadowform"                         */
#define ABL_FINDTRAPSVAL      179  /* "Find traps value"                   */
#define ABL_PICKLOCKSVAL      180  /* "Picklocks value"                    */
#define ABL_GANGDEED          181  /* "Gang House Deed"                    */
#define ABL_GANGTAX           182  /* "Gang House Tax"                     */
#define ABL_GANGITEM          183  /* "Gang House Item"                    */
#define ABL_GANGSHOPITEM      184  /* "Gang Shop Item (controller)"        */
#define ABL_NOATTACKITEM      185  /* "Do not Attack if Item Nmbr"         */
#define ABL_PERFECTSTEALTH    186  /* "Perfect Stealth"                    */
#define ABL_MEDITATE          187  /* "Meditate"                           */

/*--- run-time codes ------------------------------------------------------*/

/*
Run-time codes.  These are the numbers the module keeps per channel while a
user is on line: the substate that tells ljngame_sttrou() which question the
user is answering (usrptr->substt), the activity codes of the developer
status line (update_sysop_status()), the codes held in uflags[] and
ustate[], and the selector arguments of tell_game() and tell_room().  The
last groups name the screen-control strings that many files repeat.
*/

/* user substates: usrptr->substt (struct user, MAJORBBS.H) */
#define SUBST_START         0      /* first call after selecting MajorMUD  */
#define SUBST_PLAY_ALT      1      /* handled as SUBST_PLAYING; nothing in */
                                   /*   1.11p sets it (purpose unknown)    */
#define SUBST_SYSOP_MENU    11     /* sysop menu ([MAJORMUD Sysop] prompt) */
#define SUBST_UPDATE_FILE   12     /* sysop: name of the update file?      */
#define SUBST_UPDATING      13     /* database update running (polling)    */
#define SUBST_CLEARING      14     /* clearing evil points or profiles, X  */
#define SUBST_REINDEXING    15     /* reindexing limited items, X stops    */
#define SUBST_XREF_USERS    16     /* checking for deleted users, X stops  */
#define SUBST_XREF_DELETE   17     /* "Delete this user?" (Y = delete)     */
#define SUBST_XREF_STRIP    18     /* "Remove ALL limited items from this  */
                                   /*   user?" (Y = remove)                */
#define SUBST_XREF_ITEMS    19     /* checking users with limited items    */
#define SUBST_VALIDATING    20     /* new name being checked (polling)     */
#define SUBST_NEW_NAME      21     /* name refused: new name, or X to exit */
#define SUBST_PURGE_MINUTES 22     /* sysop: new defunct minutes limit     */
#define SUBST_PURGE_DAYS    23     /* sysop: new days-not-played limit     */
#define SUBST_PURGE_EXP     24     /* sysop: new experience limit          */
#define SUBST_ADDON_NUMBER  25     /* sysop: add code for which add-on?    */
#define SUBST_ADDON_CODE    26     /* sysop: enter the add-on code given   */
#define SUBST_NEW_RACE      51     /* new character: choose a race         */
#define SUBST_NEW_CLASS     52     /* new character: choose a class        */
#define SUBST_NEW_CHAR      54     /* new character: show the race list;   */
                                   /*   nothing in 1.11p sets it           */
#define SUBST_MAIN_MENU     56     /* main menu ([MAJORMUD] prompt)        */
#define SUBST_HELP          57     /* main menu: "Enter Help Topic"        */
#define SUBST_NEW_LAWFUL    58     /* new character: "Do you want to be    */
                                   /*   Lawful?" (Y/N)                     */
#define SUBST_VACATION      59     /* vacation menu                        */
#define SUBST_CLIENT_INFO   60     /* developer mode: awaits the reply to  */
                                   /*   MUDCHARINFO, then SUBST_ENTER      */
#define SUBST_ENTER         61     /* entering: set the channel up, show   */
                                   /*   the main menu (passed through)     */
#define SUBST_CHG_READHELP  70     /* race change: read the help files?    */
#define SUBST_CHG_TIMELIMIT 71     /* race change: short time to undo?     */
#define SUBST_CHG_NOSYSOP   72     /* race change: sysop cannot undo it?   */
#define SUBST_CHG_RACE      73     /* race change: choose the new race     */
#define SUBST_CHG_CLASS     74     /* race change: choose the new class    */
#define SUBST_PLAYING       130    /* in the realm: input is a command;    */
                                   /*   every value from here up is in it  */
#define SUBST_LISTING       131    /* TOPTEN or gang list paging, key ends */
#define SUBST_SUICIDE_OLDPW 132    /* SET SUICIDE: current password        */
#define SUBST_SUICIDE_NEWPW 133    /* SET SUICIDE: new suicide password    */
#define SUBST_SUICIDE       134    /* SUICIDE: enter the suicide password  */
#define SUBST_USER_REPORT   135    /* sysop user report paging, key stops  */
#define SUBST_DISBAND       136    /* "Are you sure you want to disband?"  */

/* update_sysop_status() codes: what the channel is running */
#define UST_STARTUP    0           /* loading and generating buffers       */
#define UST_MIDNIGHT   1           /* midnight cleanup (ljngame_mcurou)    */
#define UST_COMMAND    2           /* executing a game command             */
#define UST_AUTOPLAY   3           /* generating autoplay input            */
#define UST_ENERGY     4           /* background: energy cycle             */
#define UST_SLOW       5           /* background: slow cycle               */
#define UST_MEDIUM     6           /* background: medium cycle             */
#define UST_FAST       7           /* background: fast cycle               */
#define UST_OTHER      8           /* background: other cycle              */
#define UST_MONCREATE  9           /* background: monster creation         */
#define UST_SAVEBUFS   10          /* background: saving buffers           */
#define UST_IDLE       11          /* done: back to the kernel             */
#define UST_RESTOCK    12          /* restocking shops                     */
#define UST_POLLING    13          /* in-game polling routine              */
                                   /*   (ljngame_user_polling_routine)     */
#define UST_VALIDATE   14          /* new name being checked (polling)     */
#define UST_LOGON      15          /* user logon (ljngame_lonrou)          */
#define UST_LOGOFF     16          /* user logoff (ljngame_lofrou)         */
#define UST_AUTOUPDATE 17          /* automatic database update polling    */
#define UST_UPDATE     18          /* database update polling              */
#define UST_INPUT      19          /* input handler (ljngame_sttrou)       */

/* uflags[].debug: sysop debug level (SYSOP DEBUG) */
#define DBG_OFF     0              /* "off"                                */
#define DBG_ON      1              /* "on"                                 */
#define DBG_PARTIAL 2              /* "partial"                            */
#define DBG_BUFFERS 3              /* "buffers": buffer statistics (inf)   */

/* uflags[].ingame: progress of a C/S client (ISGCSU) channel */
#define UIG_OUTSIDE 0              /* not entered, or has left             */
#define UIG_MODULE  1              /* in the module, not the realm (inf)   */
#define UIG_REALM   2              /* in the realm (agent_enter_realm)     */
#define UIG_VTMODULE 3             /* C/S terminal window: in the module   */
#define UIG_VTREALM 4              /* C/S terminal window: in the realm    */

/* uflags[].listslot: user list rank (0 up), or one of these */
#define ULS_NOTPLAYING (-1)        /* not in the game                      */
#define ULS_UNRANKED   (-2)        /* in the game, not yet ranked          */

/* ustate[].escstate: escape sequence parser (handle_CHAR_input) */
#define ESS_NONE 0                 /* no escape sequence in progress       */
#define ESS_ESC  1                 /* ESC received                         */
#define ESS_CSI  2                 /* ESC [ received, final letter next    */

/*
Command codes (CMD_).  parse_command() (LJNPARSE) turns the first word of
a game command into one of these numbers; handle_commands() (LJNCMDS,
the switch at 4:0158) runs the command for it, and most cmd_...()
functions get the number as their cmd argument.  Letters are compared
without regard to case.  A part in brackets may be typed in full, in
part or not at all: "AT", "ATTA" and "ATTACK" all give CMD_ATTACK.  "..."
means the parser stops reading there and accepts any text after it
("'hello" is a broadcast).  Codes 0-9 are also the DIR_ numbers.  "No
case in handle_commands" means the word is recognised, but
handle_commands() has no case for it and returns 0.  The table was
recovered by running the original parse_command() (seg5:0000) on every
possible word (re/experiments/ljnparse_cmds/).
*/
/* command codes: parse_command() result (CMD_) */
#define CMD_NORTH           0      /* N, NORTH: cmd_move()                 */
#define CMD_SOUTH           1      /* S, SOUTH: cmd_move()                 */
#define CMD_EAST            2      /* E, EAS[T]: cmd_move()                */
#define CMD_WEST            3      /* W, WEST: cmd_move()                  */
#define CMD_NE              4      /* NE, NORTHE[AST]: cmd_move()          */
#define CMD_NW              5      /* NW, NORTHW[EST]: cmd_move()          */
#define CMD_SE              6      /* SE, SOUTHE[AST]: cmd_move()          */
#define CMD_SW              7      /* SW, SOUTHW[EST]: cmd_move()          */
#define CMD_UP              8      /* U[P]: cmd_move()                     */
#define CMD_DOWN            9      /* D, DOW[N]: cmd_move()                */
#define CMD_NONE            10     /* no command matched                   */
#define CMD_ATTACK          11     /* A, AT[TACK], AU: cmd_attack()        */
#define CMD_HELP            12     /* ?, HEL[P]: help_text()               */
#define CMD_SAVE            13     /* SA[VE]: refused, with a message      */
#define CMD_LOOK            14     /* L[OOK]: cmd_look()                   */
#define CMD_SOUND           15     /* SOUN[D]: no case in handle_commands  */
#define CMD_MAP             16     /* MA[P]: cmd_map()                     */
#define CMD_STATUS          17     /* ST[ATUS]: show_status()              */
#define CMD_HEALTH          18     /* HE[ALTH]: show_health()              */
#define CMD_INVENTORY       19     /* I, INVE[NTORY]:                      */
                                   /*   display_inventory_items()          */
#define CMD_SPELLS          20     /* SP[ELLS]: display_users_spells()     */
#define CMD_LIGHT           21     /* LIG[HT]: cmd_light()                 */
#define CMD_USE             22     /* US[E]: cmd_use()                     */
#define CMD_KEYS            23     /* KE[YS]: display_users_keys()         */
#define CMD_EAT             24     /* EAT: cmd_eat()                       */
#define CMD_DRINK           25     /* DRI[NK]: cmd_drink()                 */
#define CMD_GET             26     /* G[ET]: cmd_get()                     */
#define CMD_DROP            27     /* DRO[P]: cmd_drop()                   */
#define CMD_TRACK           28     /* TRAC[K]: cmd_track()                 */
#define CMD_TAME            29     /* TAM[E]: cmd_tame()                   */
#define CMD_MESMERIZE       30     /* ME[SMERIZE]: cmd_mesmerize()         */
#define CMD_CAST            31     /* C[AST]: cmd_cast()                   */
#define CMD_GIVE            32     /* GI[VE]: cmd_give()                   */
#define CMD_THROW           33     /* TH[ROW]: no case in handle_commands  */
#define CMD_FIRE            34     /* FI[RE]: no case in handle_commands   */
#define CMD_ROB             35     /* RO[B]: cmd_rob()                     */
#define CMD_LIST            36     /* LIS[T]: cmd_list()                   */
#define CMD_BUY             37     /* BU[Y], ORD[ER]: cmd_buy()            */
#define CMD_SELL            38     /* SEL[L]: cmd_sell()                   */
#define CMD_DONATE          39     /* DON[ATE]: no case in handle_commands */
#define CMD_PLAY            40     /* PL[AY]: no case in handle_commands   */
#define CMD_WHISPER         41     /* /..., WHI[SPER]: cmd_whisper()       */
#define CMD_JOIN            42     /* JO[IN]: cmd_join()                   */
#define CMD_BROADCAST       43     /* '..., -..., BR[OADCAST]:             */
                                   /*   cmd_broadcast()                    */
#define CMD_SUICIDE         44     /* SUICIDE: cmd_suicide()               */
#define CMD_READY           45     /* REA, READY: cmd_equip()              */
#define CMD_WEAR            46     /* WEA[R]: cmd_equip()                  */
#define CMD_UNREADY         47     /* UNR[EADY]: ready_weapon()            */
#define CMD_FOLLOW          48     /* FO[LLOW]: cmd_follow()               */
#define CMD_REROLL          49     /* REROLL: cmd_suicide()                */
#define CMD_IDENTITY        50     /* ID[ENTITY]: cmd_identity()           */
#define CMD_TOPTEN          51     /* TO[PTEN]: cmd_topten()               */
#define CMD_QUIET           52     /* QU[IET]: set_user_display_mode()     */
#define CMD_VERBOSE         53     /* VERB...: set_user_display_mode()     */
#define CMD_SHOOT           54     /* SHO[OT]: no case in handle_commands  */
#define CMD_TAKE            55     /* TAK[E]: no case in handle_commands   */
#define CMD_LEAVE           56     /* LE[AVE]: cmd_leave()                 */
#define CMD_TALK            57     /* TAL[K]: set_user_talk_fast()         */
#define CMD_SCAN            58     /* SC[AN], WHO: display_scan_of_users() */
#define CMD_STOCK           59     /* STO[CK]: cmd_stock()                 */
#define CMD_SMASH           60     /* SMA[SH]: cmd_smash()                 */
#define CMD_KILLBLOW        61     /* KIL[LLBLO] (sic): cmd_killblow()     */
#define CMD_BACKSTAB        62     /* BS, BACKS[TAB]: cmd_backstab()       */
#define CMD_GUARD           63     /* GU[ARD]: cmd_guard()                 */
#define CMD_SNEAK           64     /* SN[EAK]: cmd_sneak()                 */
#define CMD_HIDE            65     /* HID[E]: cmd_hide()                   */
#define CMD_PICKLOCK        66     /* PI[CKLOCK]: cmd_picklock()           */
#define CMD_SEARCH          67     /* SEA[RCH]: cmd_search()               */
#define CMD_DISARM          68     /* DI[SARM]: cmd_disarm()               */
#define CMD_REMOVE          69     /* REM[OVE]: remove_armour()            */
#define CMD_REST            70     /* REST: rest (inline)                  */
#define CMD_BRIEF           71     /* BRI[EF]: set_user_display_mode()     */
#define CMD_TEXT            72     /* TE[XT]: no case in handle_commands   */
#define CMD_EXITS           73     /* EXI[TS]: exit list (inline)          */
#define CMD_STATLINE        74     /* STATL[INE]: status line (inline)     */
#define CMD_PROFILE         75     /* PR[OFILE]: display_profile()         */
#define CMD_DEPOSIT         76     /* DEP[OSIT]: cmd_deposit()             */
#define CMD_WITHDRAW        77     /* WIT[HDRAW]: cmd_withdraw()           */
#define CMD_BORROW          78     /* BO[RROW]: cmd_borrow()               */
#define CMD_REPAY           79     /* REP[AY]: cmd_repay()                 */
#define CMD_BANKBOOK        80     /* BAL[ANCE], BAN[KBOOK]:               */
                                   /*   cmd_bankbook()                     */
#define CMD_OPEN            81     /* OP[EN]: cmd_open()                   */
#define CMD_CLOSE           82     /* CL[OSE]: cmd_close()                 */
#define CMD_BREAK           83     /* BRE[AK]: stop dragging (inline)      */
#define CMD_AID             84     /* AI[D]: cmd_aid()                     */
#define CMD_DRAG            85     /* DRA[G]: cmd_drag()                   */
#define CMD_AUTOCOMBAT      86     /* AUT[OCOMBAT]: no case in             */
                                   /*   handle_commands                    */
#define CMD_SYSOP           87     /* SY[SOP]: cmd_sysop()                 */
#define CMD_BASH            88     /* AA, AL[LOUT], BAS[H], FORC[E]:       */
                                   /*   cmd_bash()                         */
#define CMD_DEFEND          89     /* DEF[END]: no case in handle_commands */
#define CMD_KICK            90     /* KIC[K]: cmd_kick()                   */
#define CMD_EQUIP           91     /* EQ[UIP]: cmd_equip()                 */
#define CMD_INVITE          92     /* INVI[TE]: cmd_invite()               */
#define CMD_UNINVITE        93     /* UNI[NVITE]: cmd_uninvite()           */
#define CMD_BACKRANK        94     /* BACKR[ANK]: change_user_rank()       */
#define CMD_FRONTRANK       95     /* FR[ONTRANK]: change_user_rank()      */
#define CMD_STASH           96     /* STAS[H]: cmd_hide()                  */
#define CMD_PUNCH           97     /* PU, PUN[CH], PUR[G]: cmd_punch()     */
#define CMD_ARM             98     /* AR[M]: cmd_equip()                   */
#define CMD_WIELD           99     /* WIE[LD]: cmd_equip()                 */
#define CMD_TRAIN           100    /* TRAI[N]: cmd_train()                 */
#define CMD_PARTY           101    /* PAR[TY]: display_party()             */
#define CMD_PAGE            102    /* PAG[E]: page (inline)                */
#define CMD_LOCK            103    /* LOC[K]: cmd_lock()                   */
#define CMD_SET             104    /* SET: cmd_set()                       */
#define CMD_JUMPKICK        105    /* JU[MPKICK]: cmd_jumpkick()           */
#define CMD_EXPERIENCE      106    /* EXP[ERIENCE]: cmd_experience()       */
#define CMD_POWERS          107    /* PO[WERS]: display_users_spells()     */
#define CMD_INVOKE          108    /* INVO[KE]: cmd_cast()                 */
#define CMD_HUNT            109    /* HU[NT]: no case in handle_commands   */
#define CMD_READ            110    /* READ: cmd_use()                      */
#define CMD_DISMISS         111    /* DISM[ISS]: no case in                */
                                   /*   handle_commands                    */
#define CMD_CREATE          112    /* CR[EATE]: cmd_create()               */
#define CMD_FEEDBACK        113    /* FE[EDBACK]: send_feedback_mail()     */
#define CMD_BROADGANG       114    /* BG, GB, BROADG[ANG]: cmd_broadgang() */
#define CMD_ASK             115    /* AS[K]: cmd_ask()                     */
#define CMD_GREET           116    /* GR[EET]: cmd_greet()                 */
#define CMD_DISBAND         117    /* DISB[AND]: cmd_disband()             */
#define CMD_RESEARCH        118    /* RESE[ARCH]: no case in               */
                                   /*   handle_commands                    */
#define CMD_FORGIVE         119    /* FORG[IVE]: cmd_forgive()             */
#define CMD_MIDRANK         120    /* MI[DRANK]: change_user_rank()        */
#define CMD_QUIT            121    /* Q, QUIT: cmd_quit()                  */
#define CMD_SHARE           122    /* SHA[RE]: cmd_share()                 */
#define CMD_WEALTH          123    /* WEAL[TH]: display_user_money()       */
#define CMD_ACTION          124    /* AC[TION]: display_list_of_actions()  */
#define CMD_DIRECTMSG       125    /* >...: cmd_direct_message()           */
#define CMD_GOSSIP          126    /* GOS[SIP]: cmd_gossip()               */
#define CMD_APPRAISE        127    /* AP[PRAISE]: cmd_appraise()           */
#define CMD_AUCTION         128    /* AUC[TION]: cmd_auction()             */
#define CMD_PURGE           129    /* PURGE: cmd_purge()                   */
#define CMD_GLOBAL          130    /* GLO[BAL]: cmd_global()               */
#define CMD_FORGET          131    /* FORGE[T]: cmd_forget()               */
#define CMD_PROMOTE         132    /* PROM[OTE]: cmd_promote()             */
#define CMD_DEMOTE          133    /* DEM[OTE]: cmd_demote()               */
#define CMD_UNSTOCK         134    /* UNS[TOCK]: cmd_unstock()             */
#define CMD_MARKUP          135    /* MAR[KUP]: cmd_markup()               */
#define CMD_MEDITATE        136    /* MED[ITATE]: meditate (inline)        */
#define CMD_VERSION         137    /* VERS...: version (inline)            */

/* tell_game() mask: 0, or the player.flags bit that blocks it */
#define TGM_ALL 0x0000             /* everyone in the game hears it; the   */
                                   /*   other masks are PF_NOENTRYMSG,     */
                                   /*   PF_NOGOSSIP and PF_NOAUCTION (the  */
                                   /*   last two are also capped per       */
                                   /*   listener by gossmax and auctmax)   */

/* tell_room() noise: how minor a room message is (see MLV_) */
#define TRN_ALWAYS 0               /* every listener gets it               */
#define TRN_MEDIUM 10              /* not for players at MLV_LOW           */
#define TRN_HIGH   20              /* only for players at MLV_HIGH         */

/* tell_room() tell_blind: may blinded listeners get it? */
#define TRB_SIGHT 0                /* no: only seen (skips ST_BLIND)       */
#define TRB_ALL   1                /* yes: blinded players get it too      */

/* tell_game()/tell_room() prompt and colour arguments */
#define TELL_NOPROMPT 0            /* message only                         */
#define TELL_PROMPT   1            /* follow with the listener's prompt    */
#define TELL_NOCOLOR  0xFF         /* no colour prefix (above maxclr)      */

/* clrtbl[] rows the prompt code indexes directly (LJNPRMPT) */
#define COL_PROMPT    2            /* prompt text; ends a coloured value   */
#define COL_PROMPTVAL 3            /* prompt values; hit points above 1/2  */
#define COL_HPHURT    4            /* hit points at 1/2 or less, above 1/4 */
#define COL_HPLOW     5            /* hit points at 1/4 or less            */

/* clrtbl[] rows passed to tell_game()/tell_room() as colour */
#define COL_MOVENAME  9            /* name of a player coming or going     */
#define COL_LINEEND   10           /* end of a movement line (CR)          */
#define COL_MOVETEXT  11           /* "just left to", "walks into the"     */
#define COL_ACTION    12           /* social action seen in the room       */
#define COL_BROADCAST 14           /* gossip and auction lines             */

/* clrtbl[] rows the room, spell and telepathy display code indexes */
#define COL_EXITS     0            /* "Obvious exits:" label (LJNDISP)     */
#define COL_ALSOHERE  1            /* "Also here:" label and closing "."   */
#define COL_SPELLGEN  6            /* messages of SPT_GENERAL spells       */
#define COL_SPELLOTH  7            /* messages of all other spell types    */
#define COL_HERENAMES 8            /* names listed after "Also here:"      */
#define COL_TELEPATH  13           /* telepathed words (cmd_whisper)       */

/* punhup: hang-up punishment level, PUNHUP option (PUN_) */
#define PUN_HIGH   1               /* punish every hang-up (also what an   */
                                   /*   unknown option value becomes)      */
#define PUN_MEDIUM 2               /* only in auto-combat or under attack  */
#define PUN_LOW    3               /* only in player-vs-player combat      */
#define PUN_NONE   4               /* never punish a hang-up               */

/*--- screen-control strings ----------------------------------------------*/

/*
Galacticomm's "if-ANSI" strings: ESC [ [ <ANSI text> | <plain text> ]
sends the ANSI text to users with ANSI and the plain text to the others
(stpans(), GCOMM.H; MBBSEmu ProcessIfANSI()).  MajorMUD's plain text is
always pairs of space and backspace, which print nothing visible and keep
the line about as long as the ANSI version (purpose inferred).
Adjacent macros concatenate into one literal (ANSI_CLRLINE ANSI_LTRED),
which the compiler then merges with identical literals as usual.
*/

/* if-ANSI screen strings repeated across objects */

/* column 1, erase the line: wipes a half-shown prompt before a message */
#define ANSI_CLRLINE   "\x1B[[\x1B[79D\x1B[K| \b \b \b \b]"
/* reset: grey on black, not bright */
#define ANSI_NORMAL    "\x1B[[\x1B[0;37;40m| \b \b \b \b \b]"
/* bright red */
#define ANSI_LTRED     "\x1B[[\x1B[1;31m| \b \b \b \b]"
/* bright red on black */
#define ANSI_LTREDBLK  "\x1B[[\x1B[1;31;40m| \b \b \b \b \b]"
/* grey (normal white) */
#define ANSI_GREY      "\x1B[[\x1B[0;37m| \b \b \b \b]"
/* brown (dark yellow) */
#define ANSI_BROWN     "\x1B[[\x1B[0;33m| \b \b \b \b]"
/* bright white */
#define ANSI_WHITE     "\x1B[[\x1B[1;37m| \b \b \b \b]"
/* green */
#define ANSI_GREEN     "\x1B[[\x1B[0;32m| \b \b \b \b]"
/* cyan */
#define ANSI_CYAN      "\x1B[[\x1B[0;36m| \b \b \b \b]"
/* yellow (bright) */
#define ANSI_YELLOW    "\x1B[[\x1B[1;33m| \b \b \b \b]"
/* bright blue */
#define ANSI_LTBLUE    "\x1B[[\x1B[1;34m| \b \b \b \b]"
/* magenta */
#define ANSI_MAGENTA   "\x1B[[\x1B[0;35m| \b \b \b \b]"
/* bright cyan */
#define ANSI_LTCYAN    "\x1B[[\x1B[1;36m| \b \b \b \b]"
/* red (normal intensity) */
#define ANSI_RED       "\x1B[[\x1B[0;31m| \b \b \b \b]"
/* bright on, colour kept */
#define ANSI_BOLD      "\x1B[[\x1B[1m| \b \b \b]"
/* red, intensity kept */
#define ANSI_FGRED     "\x1B[[\x1B[31m| \b \b \b]"
/* brown/yellow, intensity kept */
#define ANSI_FGBROWN   "\x1B[[\x1B[33m| \b \b \b]"
/* cyan, intensity kept */
#define ANSI_FGCYAN    "\x1B[[\x1B[36m| \b \b \b]"
/* grey/white, intensity kept */
#define ANSI_FGGREY    "\x1B[[\x1B[37m| \b \b \b]"
/* green, intensity kept */
#define ANSI_FGGREEN   "\x1B[[\x1B[32m| \b \b \b]"

/* repeated prompts (always written after "\r" except in LJNGAME) */

/* the sysop menu prompt */
#define PROMPT_SYSOP  "\x1B[1;30m[\x1B[0mMAJORMUD Sysop\x1B[1;30m]\x1B[0m: "

/***************************************************************************
 *   Btrieve records                                                       *
 ***************************************************************************/

struct player {                    /* WCCUSERS record and the per-channel  */
                                   /* copy (get_player), 1998 bytes        */
     char userid[30];              /* +0x000  BBS user-id (key 0)          */
     char firstname[11];           /* +0x01E  first name (key 1)           */
     char lastname[19];            /* +0x029  last name                    */
     unsigned long exp;            /* +0x03C  experience total (key 2)     */
     USHORT spells[NSPELLCAST];  /* +0x040  spells cast on the character */
     SHORT spellvals[NSPELLCAST];    /* +0x054  value rolled for each        */
     SHORT spellrnds[NSPELLCAST];    /* +0x068  rounds left for each         */
     char title[20];               /* +0x07C  title                        */
     USHORT race;                /* +0x090  race number (WCCRACE)        */
     USHORT class;               /* +0x092  class number (WCCCLASS)      */
     USHORT level;               /* +0x094  level                        */
     USHORT basint;              /* +0x096  base stats: intellect        */
     USHORT baswil;              /* +0x098    willpower                  */
     USHORT basstr;              /* +0x09A    strength                   */
     USHORT bashea;              /* +0x09C    health                     */
     USHORT basagi;              /* +0x09E    agility                    */
     USHORT bascha;              /* +0x0A0    charm                      */
     USHORT intel;               /* +0x0A2  current stats, same order    */
     USHORT wil;                 /* +0x0A4                               */
     USHORT str;                 /* +0x0A6                               */
     USHORT hea;                 /* +0x0A8                               */
     USHORT agi;                 /* +0x0AA                               */
     USHORT cha;                 /* +0x0AC                               */
     SHORT maxhp;                    /* +0x0AE  maximum hit points           */
     SHORT hp;                       /* +0x0B0  hit points                   */
     USHORT maxwgt;                /* +0x0B2  carrying capacity            */
     USHORT wgt;                 /* +0x0B4  weight carried               */
     SHORT baseenergy;             /* +0x0B6  1000 at creation, never read */
     USHORT maxenergy;           /* +0x0B8  energy per round (inf)       */
     USHORT energy;              /* +0x0BA  energy left this round (inf) */
     SHORT startval2;              /* +0x0BC  125 at creation, never read  */
     SHORT poison;                   /* +0x0BE  poison level, >0 poisoned    */
     USHORT maxmr;               /* +0x0C0  computed magic resistance    */
     USHORT mr;                  /* +0x0C2  magic resistance (shown)     */
     long map;                     /* +0x0C4  map of the current room      */
     long room;                    /* +0x0C8  room number                  */
     SHORT light;                    /* +0x0CC  personal light level         */
     SHORT hunger;                   /* +0x0CE  food level                   */
     SHORT thirst;                   /* +0x0D0  drink level                  */
     SHORT sparetimer;             /* +0x0D2  countdown, nothing sets it   */
     unsigned char spareflag;      /* +0x0D4  0/1 toggle, kept in permrec  */
     unsigned char ninvslots;      /* +0x0D5  100 at creation (inf)        */
     long items[NINVITEMS];        /* +0x0D6  inventory item numbers       */
     SHORT itemuses[NINVITEMS];      /* +0x266  uses per inventory slot      */
     unsigned char nkeyslots;      /* +0x32E  key slots (max 50)           */
     long keys[NKEYS];             /* +0x32F  key item numbers             */
     SHORT keyuses[NKEYS];           /* +0x3F7  uses per key slot            */
     unsigned long qflags2;        /* +0x45B  "set" flags 33..64 (texts)   */
     unsigned long spareqflags;    /* +0x45F  cleared with qflags2         */
     long hpbonus;                 /* +0x463  added to max hit points      */
     long manabonus;               /* +0x467  added to max mana            */
     unsigned long expbil;         /* +0x46B  experience, billions         */
     unsigned long exprem;         /* +0x46F  experience below a billion   */
     unsigned char nspellslots;    /* +0x473  spellbook slots              */
     USHORT spellbook[NSPELLBOOK]; /* +0x474  known spell numbers          */
     SHORT evil;                     /* +0x53C  evil points                  */
     signed char lawful;           /* +0x53E  -10 = forced lawful          */
     char sparechars[6];           /* +0x53F  zeroed at creation           */
     SHORT sparenum;               /* +0x545  zeroed at creation           */
     long trailmaps[NTRAIL];       /* +0x547  maps of the last rooms       */
     long trailrooms[NTRAIL];      /* +0x597  last rooms                   */
     unsigned char verbose;        /* +0x5E7  1 verbose, 0 brief           */
     SHORT bchannel;                 /* +0x5E8  broadcast channel            */
     unsigned char fasttalk;       /* +0x5EA  1 fast, 0 slow talking       */
     unsigned char statline;       /* +0x5EB  0 off, 1, 2 full, else custom */
     unsigned char hidden;         /* +0x5EC  1 = hidden                   */
     SHORT perception;               /* +0x5ED  perception                   */
     SHORT stealth;                  /* +0x5EF  stealth                      */
     SHORT martial;                  /* +0x5F1  martial arts                 */
     SHORT thievery;                 /* +0x5F3  thievery                     */
     USHORT maxmana;             /* +0x5F5  maximum mana / kai           */
     SHORT mana;                     /* +0x5F7  mana / kai                   */
     SHORT spellcast;                /* +0x5F9  spellcasting                 */
     SHORT traps;                    /* +0x5FB  traps                        */
     SHORT disarm;                   /* +0x5FD  disarm traps                 */
     SHORT picklocks;                /* +0x5FF  picklocks                    */
     SHORT tracking;                 /* +0x601  tracking                     */
     unsigned long runic;          /* +0x603  coins carried: runic         */
     unsigned long platinum;       /* +0x607  platinum                     */
     unsigned long gold;           /* +0x60B  gold                         */
     unsigned long silver;         /* +0x60F  silver                       */
     unsigned long copper;         /* +0x613  copper                       */
     long weapon;                  /* +0x617  wielded weapon item number   */
     long spareweapon;             /* +0x61B  cleared with weapon          */
     long worn[NWORN];             /* +0x61F  worn item numbers            */
     SHORT wornuses[NWORN];          /* +0x66F  uses per worn item           */
     SHORT autoengage;               /* +0x697  auto-engage on attack (inf)  */
     SHORT lives;                    /* +0x699  lives left                   */
     unsigned char aided;          /* +0x69B  aided while down             */
     SHORT leader;                   /* +0x69C  channel of group leader, -1  */
     unsigned char rank;           /* +0x69E  group rank: 1 front, 2 back  */
     SHORT group[NGROUP];            /* +0x69F  channels of members, -1      */
     SHORT lighttime;                /* +0x6A9  time left on personal light  */
     signed char readied;          /* +0x6AB  inventory slot readied, -1   */
     unsigned char delay;          /* +0x6AC  command delay ticks          */
     SHORT roomlight;                /* +0x6AD  "Alter Room Light" total     */
     char spareblk1[10];           /* +0x6AF  never referenced             */
     char gang[20];                /* +0x6B9  gang name, "" = none         */
     unsigned char hairlen;        /* +0x6CD  hair length 0..5             */
     unsigned char haircol;        /* +0x6CE  hair colour 0..9             */
     unsigned char sparelook1;     /* +0x6CF  kept in permrec only         */
     unsigned char eyecol;         /* +0x6D0  eye colour 0..16             */
     unsigned char sparelook2;     /* +0x6D1  kept in permrec only         */
     unsigned char paging;         /* +0x6D2  1 = paging allowed           */
     SHORT cp;                       /* +0x6D3  unspent character points     */
     char suicpw[9];               /* +0x6D5  suicide password             */
     long attackers;               /* +0x6DE  enemies engaging (inf)       */
     SHORT status;                 /* +0x6E2  status flags                 */
     SHORT movedir;                  /* +0x6E4  pending move direction, -1   */
     SHORT dragging;                 /* +0x6E6  channel being dragged, -1    */
     SHORT totalcp;                /* +0x6E8  character points ever earned */
     unsigned char immortal;       /* +0x6EA  " -- Immortal !"             */
     unsigned char pagecnt;        /* +0x6EB  pages this period            */
     unsigned char pagemax;        /* +0x6EC  pages allowed per 3 seconds  */
     SHORT settings;               /* +0x6ED  option flags                 */
     unsigned char gossmax;        /* +0x6EF  gossips allowed per 3 s      */
     unsigned char auctmax;        /* +0x6F0  auctions allowed per 3 s     */
     unsigned char gosscnt;        /* +0x6F1  gossips this period          */
     unsigned char auctcnt;        /* +0x6F2  auctions this period         */
     SHORT sesstime;                 /* +0x6F3  time online this login (inf) */
     SHORT encumpct;                 /* +0x6F5  encumbrance percent          */
     SHORT avbonus;                  /* +0x6F7  best "Alter AV" value        */
     SHORT acbonus;                  /* +0x6F9  "Alter Defence Value" total  */
     SHORT dmgbonus;                 /* +0x6FB  "Alter Damage" total         */
     unsigned char mabase;         /* +0x6FD  martial-arts base 1..75      */
     SHORT arenahp;                  /* +0x6FE  arena hit points (inf)       */
     long sparelong;               /* +0x700  never referenced             */
     char sparechar;               /* +0x704  never referenced             */
     unsigned long qflags;         /* +0x705  "set" flags 1..32            */
     SHORT version;                  /* +0x709  record version (22 = 1.11p)  */
     unsigned char msglevel;       /* +0x70B  0 high, 10 medium, 20 low    */
     unsigned char pvpcnt;         /* +0x70C  player attacks counted (inf) */
     unsigned char randomhp;       /* +0x70D  random hit points (training) */
     char spareblk2[20];           /* +0x70E  never referenced             */
     SHORT abils[NABILITY];          /* +0x722  ability numbers              */
     SHORT abilvals[NABILITY];       /* +0x75E  ability values               */
     unsigned char resttick;       /* +0x79A  resting counter              */
     SHORT critbonus;                /* +0x79B  "Alter Critical Hit Chance"  */
     SHORT drbonus;                  /* +0x79D  "Alter Damage Resistance"    */
     SHORT drpct;                    /* +0x79F  "Alter DR by percent"        */
     SHORT energyuse;                /* +0x7A1  "Alter Energy Usage"         */
     SHORT shield;                   /* +0x7A3  "Protective Shield"          */
     SHORT defmod;                   /* +0x7A5  "Defence Modifier"           */
     unsigned long lifemins;       /* +0x7A7  minutes played, earlier logins */
     unsigned char moves;          /* +0x7AB  moves this tick (inf)        */
     SHORT lastdate;             /* +0x7AC  date last on, today() (inf)  */
     SHORT status2;                /* +0x7AE  more status flags            */
     long scanpos;                 /* +0x7B0  Btrieve position, name check */
     unsigned char palette;        /* +0x7B4  colour palette               */
     USHORT deathdate;           /* +0x7B5  date of last death           */
     SHORT flags;                  /* +0x7B7  option/state flags           */
     unsigned char sex;            /* +0x7B9  'M' or 'F'                   */
     SHORT healrate;                 /* +0x7BA  "Alter healing rate"         */
     SHORT manarate;                 /* +0x7BC  "Alter Mana Regeneration"    */
     unsigned long racechg;        /* +0x7BE  lifemins at race change      */
     SHORT sparestat1;             /* +0x7C2  kept in permrec only         */
     SHORT sparestat2;             /* +0x7C4  kept in permrec only         */
     long lastmon;                 /* +0x7C6  no-attack item not honoured  */
     USHORT lastmoncnt;          /* +0x7CA  countdown for lastmon (inf)  */
     unsigned char pvptimer;       /* +0x7CC  blows left knocked down      */
     unsigned char medtick;        /* +0x7CD  meditation counter           */
};

struct permrec {                   /* genbb record "WCC PERMANENT USER", 205 */
     char userid[30];              /* +0x00  key part 1                    */
     char modnam[25];              /* +0x1E  "WCC PERMANENT USER"          */
     USHORT deathdate;           /* +0x37  player.deathdate              */
     unsigned char palette;        /* +0x39  player.palette                */
     unsigned char msglevel;       /* +0x3A  player.msglevel               */
     USHORT settings;            /* +0x3B  player.settings               */
     unsigned char pagemax;        /* +0x3D  player.pagemax                */
     unsigned char hairlen;        /* +0x3E  player.hairlen                */
     unsigned char haircol;        /* +0x3F  player.haircol                */
     unsigned char sparelook1;     /* +0x40  player.sparelook1             */
     unsigned char eyecol;         /* +0x41  player.eyecol                 */
     unsigned char sparelook2;     /* +0x42  player.sparelook2             */
     unsigned char statline;       /* +0x43  player.statline               */
     unsigned char fasttalk;       /* +0x44  player.fasttalk               */
     unsigned char verbose;        /* +0x45  player.verbose                */
     unsigned char spareflag;      /* +0x46  player.spareflag              */
     unsigned long exp;            /* +0x47  player.exp (saved as 0)       */
     char firstname[11];           /* +0x4B  player.firstname              */
     char lastname[19];            /* +0x56  player.lastname               */
     USHORT flags;               /* +0x69  player.flags                  */
     char statfmt[61];             /* +0x6B  usrstate.statline             */
     unsigned char gossmax;        /* +0xA8  player.gossmax                */
     unsigned char auctmax;        /* +0xA9  player.auctmax                */
     unsigned char daybyte;        /* +0xAA  usrstate.daybyte, same day only */
     SHORT sparestat1;             /* +0xAB  player.sparestat1             */
     SHORT sparestat2;             /* +0xAD  player.sparestat2             */
     unsigned long expbil;         /* +0xAF  kept experience, billions     */
     unsigned long exprem;         /* +0xB3  kept experience, remainder    */
     char spareblk[22];            /* +0xB7  never written                 */
};

struct evilrec {                   /* genbb record "WCC MAJOR MUD EVIL", 57 */
     char userid[30];              /* +0x00  key part 1                    */
     char modnam[25];              /* +0x1E  "WCC MAJOR MUD EVIL"          */
     SHORT evil;                     /* +0x37  evil points kept over a death */
};

struct roomkey {                   /* WCCMP001 key 0 as built on the stack */
     unsigned long mapnum;         /* +0x00  map number                    */
     unsigned long roomnum;        /* +0x04  room number                   */
};

struct room {                      /* WCCMP001 record and cache slot, 1528 */
     unsigned long mapnum;         /* +0x000  map number (key 0)           */
     unsigned long roomnum;        /* +0x004  room number (key 0)          */
     char spareblk[253];           /* +0x008  not used by the DLL          */
     char name[53];                /* +0x105  room name                    */
     char desc[7][71];             /* +0x13A  long description             */
     char mapfile[13];             /* +0x32B  ANSI map file                */
     unsigned long exits[NDIRS];   /* +0x338  destination room, 0 = none   */
     USHORT exittypes[NDIRS];      /* +0x360  exit type (seg39 exittypes)  */
     unsigned long exitpar1s[NDIRS]; /* +0x374  exit parameters; meaning   */
     SHORT exitpar2s[NDIRS];         /* +0x39C    depends on the exit type   */
     long exitpar3s[NDIRS];        /* +0x3B0                               */
     long exitpar4s[NDIRS];        /* +0x3D8                               */
     unsigned long monsters[NROOMMONS]; /* +0x400  active monsters here    */
     USHORT type;                  /* +0x43C  room type (seg39 roomtypes)  */
     long shopnum;                 /* +0x43E  shop/bank/trainer, 0 = none  */
     char owner[30];               /* +0x442  owner's user-id (RF_OWNED)   */
     USHORT minlevel;              /* +0x460  generation: min level        */
     USHORT maxlevel;              /* +0x462  max level (arena: player max) */
     long genmonster;              /* +0x464  generation monster number    */
     SHORT light;                    /* +0x468  light level, <0 dark         */
     USHORT ganghouse;           /* +0x46A  gang house number 0..10      */
     long items[NROOMITEMS];       /* +0x46C  visible items                */
     SHORT itemuses[NROOMITEMS];     /* +0x4B0  uses of each, -1 none        */
     long hiditems[NHIDITEMS];     /* +0x4D2  hidden items                 */
     SHORT hiduses[NHIDITEMS];       /* +0x50E  uses of each hidden item     */
     unsigned long runic;          /* +0x52C  coins lying here             */
     unsigned long platinum;       /* +0x530                               */
     unsigned long gold;           /* +0x534                               */
     unsigned long silver;         /* +0x538                               */
     unsigned long copper;         /* +0x53C                               */
     unsigned long hidrunic;       /* +0x540  hidden coins                 */
     unsigned long hidplatinum;    /* +0x544                               */
     unsigned long hidgold;        /* +0x548                               */
     unsigned long hidsilver;      /* +0x54C                               */
     unsigned long hidcopper;      /* +0x550                               */
     unsigned char maxmonsters;    /* +0x554  most monsters generated here */
     SHORT sparegen;               /* +0x555  copied by the update only    */
     USHORT mongroup;              /* +0x557  monster group                */
     USHORT lastkill;            /* +0x559  minute of last kill (run time) */
     unsigned long flags;          /* +0x55B  RF_xxx                       */
     unsigned long foundmask;      /* +0x55F  hidden slots found (run time) */
     unsigned long deathroom;      /* +0x563  reincarnation room, 0 default */
     unsigned long huproom;        /* +0x567  room for a hang-up here      */
     SHORT itemcounts[NROOMITEMS];   /* +0x56B  extra copies per items[] slot */
     SHORT hidcounts[NHIDITEMS];     /* +0x58D  extra copies per hiditems[]  */
     long cmdtext;                 /* +0x5AB  WCCTEXT block: room command  */
     long sparetext;               /* +0x5AF  copied by the update only    */
     SHORT regendelay;               /* +0x5B3  minutes between regenerations */
     SHORT areamax;                  /* +0x5B5  area monster maximum         */
     SHORT areacount;                /* +0x5B7  area monsters now (run time) */
     unsigned long ctlroom;        /* +0x5B9  controlling room, 0 = none   */
     long specmon;                 /* +0x5BD  specific monster (known #)   */
     long placed[NPLACED];         /* +0x5C1  placed items                 */
     long protmsg;                 /* +0x5E9  WCCTEXT: protected reason    */
     char changed;                 /* +0x5ED  cache slot modified          */
     SHORT picktrap;                 /* +0x5EE  spell on a failed pick-lock  */
     char sparechar1;              /* +0x5F0  never referenced             */
     long roomspell;               /* +0x5F1  occupant spell, medium cycle */
     char sparechar2;              /* +0x5F5  never referenced             */
     unsigned char searchers;      /* +0x5F6  players who found hidden items */
     unsigned char nummonsters;    /* +0x5F7  monsters generated here now  */
};

struct item {                      /* WCCITEMS record, 1061                */
     long number;                  /* +0x000  item number (key 0)          */
     USHORT level;               /* +0x004  detect power to show hiddesc */
     USHORT limit;               /* +0x006  copies allowed, 0 unlimited  */
     char spareblk1[165];          /* +0x008  never referenced             */
     char name[30];                /* +0x0AD  item name                    */
     char desc[6][61];             /* +0x0CB  description                  */
     char hiddesc[3][61];          /* +0x239  hidden description           */
     USHORT active;              /* +0x2F0  copies in play (limited item) */
     USHORT weight;                /* +0x2F2  encumbrance                  */
     USHORT type;                  /* +0x2F4  item type (seg39 itemtypes)  */
     USHORT abilities[NITEMABILS]; /* +0x2F6  ability numbers              */
     SHORT charges;                  /* +0x31E  uses of a new copy, -1 none  */
     USHORT energy;                /* +0x320  energy to use                */
     USHORT cost;                /* +0x322  price in 'currency' units    */
     USHORT classes[10];             /* +0x324  classes allowed, all 0 = any */
     SHORT spareattr1;             /* +0x338  copied by the update only    */
     SHORT spareattr2;             /* +0x33A                               */
     SHORT spareattr3;             /* +0x33C                               */
     USHORT mindmg;                /* +0x33E  weapon damage, minimum       */
     USHORT maxdmg;                /* +0x340  weapon damage, maximum       */
     USHORT ac;                    /* +0x342  armour class                 */
     long races[10];               /* +0x344  races allowed, all 0 = any   */
     long negates[10];             /* +0x36C  spells negated while worn    */
     SHORT wpntype;                  /* +0x394  weapon type                  */
     SHORT armtype;                  /* +0x396  armour type                  */
     unsigned char worn;           /* +0x398  wear location                */
     SHORT accuracy;                 /* +0x399  accuracy bonus               */
     USHORT dr;                    /* +0x39B  damage resistance            */
     SHORT gettable;                 /* +0x39D  may be picked up             */
     SHORT strreq;                   /* +0x39F  strength required            */
     long sparelong1;              /* +0x3A1  copied by the update only    */
     long sparelong2;              /* +0x3A5                               */
     SHORT spareattr4;             /* +0x3A9                               */
     long cash[NCURRENCY];         /* +0x3AB  containers: coins on OPEN    */
     char spareblk2[24];           /* +0x3BF  never referenced             */
     SHORT spareattr5;             /* +0x3D7  copied by the update only    */
     SHORT speed;                    /* +0x3D9  weapon speed                 */
     char dirty;                   /* +0x3DB  cache slot modified          */
     SHORT abilvals[NITEMABILS];     /* +0x3DC  ability values               */
     long hitmsg;                  /* +0x404  WCCMSG: hit verbs            */
     long missmsg;                 /* +0x408  WCCMSG: miss verbs           */
     long textnum;                 /* +0x40C  WCCTEXT after the description */
     long destroymsg;              /* +0x410  WCCMSG when charges run out  */
     long sparemsg1;               /* +0x414  copied by the update only    */
     long sparemsg2;               /* +0x418                               */
     long sparemsg3;               /* +0x41C                               */
     char nodrop;                  /* +0x420  may not be dropped/given     */
     unsigned char currency;       /* +0x421  cost currency (CUR_ code)    */
     char retain;                  /* +0x422  kept when charges run out    */
     char robable;                 /* +0x423  may be stolen                */
     char destroy;                 /* +0x424  destroyed on death           */
};

struct shop {                      /* WCCSHOPS record, 500                 */
     long number;                  /* +0x000  shop number (key 0)          */
     char name[40];                /* +0x004  shop name                    */
     char desc[3][53];             /* +0x02C  description                  */
     USHORT type;                   /* +0x0CB  shop type (seg39 shoptypes)  */
     USHORT minlevel;            /* +0x0CD  training: lowest level       */
     USHORT maxlevel;            /* +0x0CF  training: highest level      */
     USHORT markup;              /* +0x0D1  percent over item cost       */
     char ownable;                 /* +0x0D3  sysop dump only              */
     char expandable;              /* +0x0D4  sysop dump only              */
     USHORT trainclass;          /* +0x0D5  training: class, 0 = any     */
     long items[NSHOPITEMS];       /* +0x0D7  item numbers sold            */
     USHORT maxqty[NSHOPITEMS];  /* +0x127  restock ceiling; gang shop   */
                                   /*         (type 11): owner's user-id as */
                                   /*         a string, (char *)maxqty     */
     USHORT qty[NSHOPITEMS];     /* +0x14F  quantity in stock            */
     USHORT regentime[NSHOPITEMS]; /* +0x177  minutes between restocks;  */
                                   /*         gang shop: asking price      */
     SHORT regennum[NSHOPITEMS];     /* +0x19F  copies per restock;          */
                                   /*         gang shop: currency of price */
     unsigned char regenpct[NSHOPITEMS]; /* +0x1C7  restock success %      */
     char dirty;                   /* +0x1DB  cache slot modified          */
     char spareblk[24];            /* +0x1DC  never referenced             */
};

struct bankbook {                  /* WCCBANKS record, 72                  */
     char userid[30];              /* +0x000  owner (key 0 part 1)         */
     long bank;                    /* +0x01E  bank's shop number (part 2)  */
     unsigned long balance;        /* +0x022  money on deposit             */
     unsigned long loan;           /* +0x026  money owed                   */
     char dirty;                   /* +0x02A  cache slot modified          */
     char spareblk[29];            /* +0x02B  never referenced             */
};

struct itemown {                   /* WCCITOWN record: one limited item, 65 */
     long id;                      /* +0x00  record id (key 0)             */
     long itemnum;                 /* +0x04  item number (key 1)           */
     char owntype;                 /* +0x08  OWN_xxx (key 1)               */
     long mapnum;                  /* +0x09  OWN_ROOM: map                 */
     long roomnum;                 /* +0x0D  OWN_ROOM: room                */
     char userid[30];              /* +0x11  OWN_USER: user-id             */
     long monnum;                  /* +0x2F  OWN_MONSTER: active monster   */
     char spareblk[14];            /* +0x33  never referenced              */
};

struct monster {                   /* WCCKNMSR record: known monster, 732  */
     long number;                  /* +0x000  known-monster number (key 0) */
     char spareblk[50];            /* +0x004  never referenced             */
     char name[30];                /* +0x036  name                         */
     SHORT montype;                  /* +0x054  generation type              */
     unsigned long level;          /* +0x056  level; exp awarded = exp*level */
     USHORT genindex;              /* +0x05A  generation index             */
     long wornitem;                /* +0x05C  item worn (abilities only)   */
     long weapon;                  /* +0x060  weapon item                  */
     SHORT dr;                       /* +0x064  damage resistance            */
     SHORT ac;                       /* +0x066  armour class                 */
     USHORT group;                   /* +0x068  group number                 */
     SHORT followpct;                /* +0x06A  % chance to follow a user    */
     SHORT magicres;                 /* +0x06C  magic resistance             */
     char bsdefense;               /* +0x06E  defence against backstab     */
     long exp;                     /* +0x06F  experience                   */
     SHORT maxhp;                    /* +0x073  hit points                   */
     USHORT energy;              /* +0x075  energy per round             */
     USHORT hpregen;                 /* +0x077  hit points per slow tick     */
     USHORT abilities[NRECABILS];  /* +0x079  ability numbers              */
     SHORT abilvals[NRECABILS];      /* +0x08D  ability values               */
     USHORT maxalive;            /* +0x0A1  max alive, 0 = no limit      */
     USHORT curalive;            /* +0x0A3  alive now                    */
     USHORT grouprole;               /* +0x0A5  0..3 none/leader/member/stays */
     char maxfollow;               /* +0x0A7  members a leader takes along */
     char undead;                  /* +0x0A8  affected by 'Kill Dead'      */
     USHORT alignment;             /* +0x0A9  alignment 0..6               */
     SHORT sparekind;              /* +0x0AB  -> actmon.sparekind          */
     char regenhrs;                /* +0x0AD  regeneration time, hours     */
     USHORT killdate;            /* +0x0AE  date last killed             */
     USHORT killtime;            /* +0x0B0  time last killed             */
     long arrivemsg;               /* +0x0B2  WCCMSG: arrival              */
     long deathmsg;                /* +0x0B6  WCCMSG: death                */
     long items[NMONITEMS];        /* +0x0BA  items carried                */
     SHORT itemuses[NMONITEMS];      /* +0x0E2  uses of each item            */
     char itempcts[NMONITEMS];     /* +0x0F6  % chance each is carried     */
     unsigned long cash[NCURRENCY]; /* +0x100  max runic .. copper         */
     long talktext;                /* +0x114  text block for ASK           */
     SHORT charmlvl;             /* +0x118  user level needed to charm   */
     long namelist;                /* +0x11A  random-name list             */
     char atktypes[NMONATTACKS];   /* +0x11E  attack types, MATK_ codes    */
     USHORT atkaccs[NMONATTACKS];  /* +0x123  accuracy; spell for type 2   */
     char atkpcts[NMONATTACKS];    /* +0x12D  cumulative % chance          */
     SHORT atkmins[NMONATTACKS];     /* +0x132  min damage; cast % (type 2)  */
     SHORT atkmaxs[NMONATTACKS];     /* +0x13C  max damage; cast level       */
     long hitmsgs[NMONATTACKS];    /* +0x146  WCCMSG: hit                  */
     long defmsgs[NMONATTACKS];    /* +0x15A  WCCMSG: deflect / dodge      */
     long missmsgs[NMONATTACKS];   /* +0x16E  WCCMSG: miss                 */
     SHORT atkenergies[NMONATTACKS]; /* +0x182  energy of each attack        */
     long randtext;                /* +0x18C  text block: random event     */
     SHORT charmres;                 /* +0x190  resistance to enslaving      */
     char spareattr;               /* +0x192  copied by the update only    */
     USHORT hitspells[NMONATTACKS];/* +0x193  spell cast on a hit          */
     SHORT deathspell;               /* +0x19D  spell cast when killed       */
     SHORT spareeff1;              /* +0x19F  -> actmon.spareeff1          */
     SHORT spareeff2;              /* +0x1A1  -> actmon.spareeff2          */
     char spareeff3;               /* +0x1A3  -> actmon.spareeff3          */
     long spareeff4;               /* +0x1A4  -> actmon.spareeff4          */
     char dirty;                   /* +0x1A8  cache slot modified          */
     SHORT createspell;              /* +0x1A9  spell cast when generated    */
     SHORT spells[NMONSPELLS];       /* +0x1AB  spells after combat rounds   */
     char spellpcts[NMONSPELLS];   /* +0x1B5  cumulative % chance          */
     char spelllvls[NMONSPELLS];   /* +0x1BA  cast level                   */
     char desc[4][71];             /* +0x1BF  description                  */
     char gender;                  /* +0x2DB  0 It, 1 He, 2 She            */
};

struct actmon {                    /* WCCACMSR record and cache slot:      */
                                   /* an active monster, 386               */
     long number;                  /* +0x000  active number (key 0)        */
     long knownnum;                /* +0x004  known-monster number         */
     unsigned long level;          /* +0x008  copy of monster.level        */
     long map;                     /* +0x00C  map of the current room      */
     long room;                    /* +0x010  current room                 */
     SHORT poison;                   /* +0x014  poison per slow tick         */
     USHORT energy;              /* +0x016  energy left this round       */
     SHORT hp;                       /* +0x018  hit points                   */
     char following[30];           /* +0x01A  name of the user followed    */
     long trail[NAMTRAIL];         /* +0x038  rooms passed, [0] latest     */
     long hunters[10];             /* +0x060  active monsters tracking it  */
     long hunting;                 /* +0x088  active monster it tracks     */
     SHORT sparekind;              /* +0x08C  copy of monster.sparekind    */
     char name[30];                /* +0x08E  name                         */
     long wornitem;                /* +0x0AC  item worn                    */
     long weapon;                  /* +0x0B0  weapon item                  */
     long items[NMONITEMS];        /* +0x0B4  items carried                */
     SHORT itemuses[NMONITEMS];      /* +0x0DC  uses of each item            */
     unsigned long cash[NCURRENCY]; /* +0x0F0  coins carried               */
     SHORT maxhp;                    /* +0x104  maximum hit points           */
     USHORT alignment;             /* +0x106  alignment                    */
     SHORT followpct;                /* +0x108  % chance to follow           */
     SHORT dr;                       /* +0x10A  damage resistance            */
     SHORT ac;                       /* +0x10C  armour class                 */
     long exp;                     /* +0x10E  experience                   */
     USHORT maxenergy;             /* +0x112  energy per round             */
     char friendly;                /* +0x114  'Friend' of the followed user */
     char spareblk1[6];            /* +0x115  never referenced             */
     long genroom;                 /* +0x11B  room where generated         */
     char inactive;                /* +0x11F  rounds inactive              */
     ULONG flags;                  /* +0x120  AMF_xxx                      */
     SHORT montype;                  /* +0x124  generation type              */
     SHORT target;                   /* +0x126  user being fought, -1 none   */
     USHORT hpregen;                 /* +0x128  hit points per slow tick     */
     SHORT lastdir;                  /* +0x12A  direction of last move, -1   */
     SHORT spareeff1;              /* +0x12C  copy of monster.spareeff1    */
     SHORT spareeff2;              /* +0x12E  copy of monster.spareeff2    */
     char spareeff3;               /* +0x130  copy of monster.spareeff3    */
     long spareeff4;               /* +0x131  copy of monster.spareeff4    */
     char dirty;                   /* +0x135  cache slot modified          */
     long lastupd;                 /* +0x136  slow-update cycle last applied */
     USHORT grouprole;               /* +0x13A  0..3 none/leader/member/stays */
     USHORT spells[NMONSPELLS];    /* +0x13C  spells in effect             */
     SHORT spellvals[NMONSPELLS];    /* +0x146  value of each                */
     SHORT spelldurs[NMONSPELLS];    /* +0x150  rounds left of each          */
     SHORT downrounds;               /* +0x15A  rounds left knocked down     */
     SHORT created;                  /* +0x15C  now() when generated         */
     char spareblk2[36];           /* +0x15E  never referenced             */
};

struct spell {                     /* WCCSPELS record, 253                 */
     USHORT number;                /* +0x000  spell number (key 0)         */
     char name[30];                /* +0x002  spell name                   */
     char descs[2][51];            /* +0x020  description lines            */
     long resist;                  /* +0x086  "Resist Message" (width inf) */
     char spareblk1[21];           /* +0x08A  never referenced             */
     SHORT levelcap;                 /* +0x09F  caster level cap, 0 = none   */
     char flags;                   /* +0x0A1  0x01 alternate messages      */
     char spareblk2[3];            /* +0x0A2  never referenced             */
     SHORT abilvals[NRECABILS];      /* +0x0A5  ability values               */
     USHORT energy;              /* +0x0B9  combat energy used           */
     USHORT level;               /* +0x0BB  minimum level to cast        */
     SHORT minval;                   /* +0x0BD  minimum value                */
     SHORT maxval;                   /* +0x0BF  maximum value                */
     SHORT type;                     /* +0x0C1  seg39 spelltypes             */
     char resmode;                 /* +0x0C3  resist mode, SRES_ codes     */
     SHORT diff;                     /* +0x0C4  difficulty, >=200 never fails */
     SHORT durlvl;                   /* +0x0C6  duration bonus per level     */
     SHORT target;                   /* +0x0C8  seg39 spelltargets           */
     SHORT duration;                 /* +0x0CA  base duration, rounds        */
     SHORT element;                  /* +0x0CC  attack element (6 poison)    */
     char spareblk3[2];            /* +0x0CE  never referenced             */
     char resstat;                 /* +0x0D0  stat that resists            */
     USHORT magery;                /* +0x0D1  seg39 magerytypes            */
     USHORT abilities[NRECABILS];  /* +0x0D3  ability numbers              */
     long msgnum;                  /* +0x0E7  WCCMSG cast texts            */
     SHORT mana;                     /* +0x0EB  mana / kai cost              */
     char maxinc;                  /* +0x0ED  maxval += maxinc*level/maxlvls */
     char maxlvls;                 /* +0x0EE                               */
     SHORT magelvl;                  /* +0x0EF  magery level required        */
     char mininc;                  /* +0x0F1  minval += mininc*level/minlvls */
     char minlvls;                 /* +0x0F2                               */
     char durinc;                  /* +0x0F3  dur. += level/durlvls*durinc */
     char durlvls;                 /* +0x0F4                               */
     char shortnm[6];              /* +0x0F5  command name, e.g. "mmis"    */
     char modified;                /* +0x0FB  cache slot modified          */
     char sparechar;               /* +0x0FC  never referenced             */
};

struct class {                     /* WCCCLASS record, 153                 */
     USHORT number;              /* +0x000  class number (key 0)         */
     char name[30];                /* +0x002  class name                   */
     SHORT basehp;                   /* +0x020  max HP += level * basehp     */
     SHORT hplevel;                  /* +0x022  random HP per level          */
     SHORT exp;                      /* +0x024  experience percentage        */
     USHORT attmult;                 /* +0x026  "Attack Mult" (report only)  */
     USHORT maxenergy;               /* +0x028  report only                  */
     USHORT restored;                /* +0x02A  report only                  */
     USHORT abilities[NRECABILS];  /* +0x02C  ability numbers              */
     USHORT magery;                /* +0x040  magery type                  */
     SHORT magelvl;                  /* +0x042  magery level                 */
     SHORT weapon;                   /* +0x044  max weapon type              */
     SHORT armour;                   /* +0x046  max armour type              */
     USHORT combat;                /* +0x048  combat value                 */
     SHORT abilvals[NRECABILS];      /* +0x04A  ability values               */
     char sparename[6];            /* +0x05E  string, compared by the update */
     long titles;                  /* +0x064  WCCTEXT block: level titles  */
     char modified;                /* +0x068  cache slot modified          */
     char spareblk[48];            /* +0x069  never referenced             */
};

struct race {                      /* WCCRACE record, 126                  */
     USHORT number;              /* +0x000  race number (key 0)          */
     char name[30];                /* +0x002  race name                    */
     SHORT minint;                   /* +0x020  minimum stats                */
     SHORT minwil;                   /* +0x022                               */
     SHORT minstr;                   /* +0x024                               */
     SHORT minhea;                   /* +0x026                               */
     SHORT minagi;                   /* +0x028                               */
     SHORT mincha;                   /* +0x02A                               */
     SHORT hpbonus;                  /* +0x02C  max HP += level * hpbonus    */
     USHORT maxenergy;               /* +0x02E  report only                  */
     USHORT restored;                /* +0x030  report only                  */
     USHORT abilities[NRECABILS];  /* +0x032  ability numbers              */
     SHORT basecp;                   /* +0x046  starting character points    */
     SHORT abilvals[NRECABILS];      /* +0x048  ability values               */
     char sparename[6];            /* +0x05C  string, compared by the update */
     SHORT exp;                      /* +0x062  experience percentage        */
     char modified;                /* +0x064  cache slot modified          */
     char sparechar;               /* +0x065  never referenced             */
     SHORT maxint;                   /* +0x066  maximum stats                */
     SHORT maxwil;                   /* +0x068                               */
     SHORT maxstr;                   /* +0x06A                               */
     SHORT maxhea;                   /* +0x06C                               */
     SHORT maxagi;                   /* +0x06E                               */
     SHORT maxcha;                   /* +0x070                               */
     char spareblk[12];            /* +0x072  never referenced             */
};

struct mudmsg {                    /* WCCMSG record, 253                   */
     long number;                  /* +0x000  message number (key 0)       */
     char msgs[3][82];             /* +0x004  to actor, target, room       */
     char modified;                /* +0x0FA  cache slot modified          */
     char spareblk[2];             /* +0x0FB  never referenced             */
};

struct gang {                      /* WCCGANGS record, 253                 */
     char key[20];                 /* +0x000  name in upper case (key 0)   */
     char name[20];                /* +0x014  name as entered              */
     unsigned long exp;            /* +0x028  gang experience (key 1)      */
     char leader[30];              /* +0x02C  leader's character name      */
     SHORT created;                  /* +0x04A  date founded                 */
     SHORT sparenum;               /* +0x04C  0 at creation, never read    */
     SHORT members;                  /* +0x04E  number of members            */
     long flags;                   /* +0x050  GF_xxx                       */
     char modified;                /* +0x054  cache slot modified          */
     unsigned long overexp;        /* +0x055  experience past the cap      */
     USHORT overflows;             /* +0x059  extra wraps of overexp       */
     char spareblk[162];           /* +0x05B  never referenced             */
};

struct action {                    /* WCCACTS record: social action, 1010  */
     char name[30];                /* +0x000  verb (key 0)                 */
     char texts[NACTTEXTS][80];    /* +0x01E  0/1 single, 2-4 user, 5/6    */
                                   /*         monster, 7/8 inventory,      */
                                   /*         9/10 floor                   */
     SHORT targets;                  /* +0x38E  AT_xxx                       */
     char spareblk[98];            /* +0x390  never referenced             */
};

struct textblk {                   /* WCCTEXT record buffer, 2022          */
     SHORT part;                     /* +0x000  continuation number, 0 first */
     char keyrest[12];             /* +0x002  inside key 0, same in all    */
     long number;                  /* +0x00E  text block number            */
     long link;                    /* +0x012  linked text block            */
     char text[TEXTSIZE];          /* +0x016  text, each byte + 0x20       */
};

struct updrec {                    /* WCCUPDAT record buffer, 2027         */
     long seqnum;                  /* +0x000  sequence number (key 0)      */
     char type;                    /* +0x004  UPD_xxx                      */
     union {                       /* +0x008  image of that record         */
          struct race race;
          struct class class;
          struct room room;
          struct shop shop;
          struct item item;
          struct spell spell;
          struct monster monster;
          struct mudmsg mudmsg;
          struct textblk textblk;
          struct action action;
     } data;
};

/***************************************************************************
 *   Run-time structures                                                   *
 ***************************************************************************/

struct bufcache {                  /* one record cache (LJNBUFF), 14       */
     void *tile;                   /* +0x00  alcblok() region, NULL = none */
     char spareblk[4];             /* +0x04  never referenced              */
     unsigned used;                /* +0x08  slots holding a record        */
     unsigned hits;                /* +0x0A  lookups found in the cache    */
     unsigned misses;              /* +0x0C  lookups loaded from Btrieve   */
};

struct txtnode {                   /* free text-block buffer (LJNBUFF), 8  */
     char *buf;                    /* +0x00  spare 2022-byte buffer        */
     struct txtnode *next;         /* +0x04  next node                     */
};

struct pendcmd {                   /* queued command line (LJNPEND), 259   */
     char text[255];               /* +0x000  command text                 */
     struct pendcmd *next;         /* +0x0FF  next queued / next free      */
};

struct forgetent {                 /* forget-list entry (LJNFORGT), 15     */
     char name[11];                /* +0x00  forgotten first name          */
     struct forgetent *next;       /* +0x0B  next entry / next free        */
};

struct usrstate {                  /* per-channel state, ustate[usrnum], 173 */
     unsigned long flags;          /* +0x00  USF_xxx                       */
     int listmax;                  /* +0x04  paged list: limit/step (inf)  */
     int listidx;                  /* +0x06  paged list: position (inf)    */
     int topclass;                 /* +0x08  TOPTEN class filter, 0 = all  */
     int toprank;                  /* +0x0A  rank of the next filtered line */
     long listkey;                 /* +0x0C  saved record position; sysop  */
                                   /*        menu: add-on number           */
     char rptname[20];             /* +0x10  user report: name filter      */
     char inviter[11];             /* +0x24  first name of the inviting user */
     char spareblk1[19];           /* +0x2F  never referenced              */
     int inplen;                   /* +0x42  characters in inpbuf          */
     char *inpbuf;                 /* +0x44  character-mode input line     */
     int echocol;                  /* +0x48  input echo column (tell_user) */
     char statline[61];            /* +0x4A  custom status line            */
     char escstate;                /* +0x87  0, 1 = ESC, 2 = ESC [         */
     char spareblk2[4];            /* +0x88  never referenced              */
     struct pendcmd *pending;      /* +0x8C  queued command lines          */
     struct forgetent *forgets;    /* +0x90  forget list                   */
     char *lastinput;              /* +0x94  copy of the last input (inf)  */
     char daybyte;                 /* +0x98  kept in permrec, same day only */
     char spareblk3[20];           /* +0x99  never referenced              */
};

struct usrflags {                  /* per-channel flags, uflags[usrnum], 20 */
     char debug;                   /* +0x00  sysop debug level             */
     char sysop;                   /* +0x01  has SYSOPKEY                  */
     char gameop;                  /* +0x02  has GAMOPKEY                  */
     char hasgoss;                 /* +0x03  has GOSSKEY, not sysop/gameop */
     char hasauct;                 /* +0x04  has AUCTKEY, not sysop/gameop */
     int listslot;                 /* +0x05  user list: -2 in game, -1 not */
     char ingame;                  /* +0x07  0 not entered, 2 in the game  */
     long vtsrcid;                 /* +0x10  C/S terminal window (vtmsend) */
};

struct monqref {                   /* known-monster quick reference, 8     */
     long number;                  /* +0x00  known-monster number          */
     int montype;                  /* +0x04  monster.montype               */
     int genindex;                 /* +0x06  monster.genindex              */
};

struct amonfree {                  /* freed active-monster number, 12      */
     long number;                  /* +0x00  number free for reuse         */
     struct amonfree *prev;        /* +0x04  towards the head              */
     struct amonfree *next;        /* +0x08  towards the tail              */
};

struct itownnode {                 /* limited-item owner list node, 111    */
     char itemname[30];            /* +0x00  item name (sort key)          */
     long ownid;                   /* +0x1E  itemown.id                    */
     char owntype;                 /* +0x22  itemown.owntype               */
     long mapnum;                  /* +0x23  itemown.mapnum                */
     long roomnum;                 /* +0x27  itemown.roomnum               */
     long monnum;                  /* +0x2B  itemown.monnum                */
     char userid[30];              /* +0x2F  itemown.userid                */
     char monname[30];             /* +0x4D  OWN_MONSTER: monster name     */
     struct itownnode *next;       /* +0x6B  next, ascending name order    */
};

struct rstknode {                  /* pending shop restock (LJNRSTK), 13   */
     long shopnum;                 /* +0x00  shop number                   */
     unsigned char slot;           /* +0x04  index into shop.items[]       */
     unsigned duedate;             /* +0x05  due date (DOS format)         */
     unsigned duetime;             /* +0x07  due time (DOS format)         */
     struct rstknode *next;        /* +0x09  next pending / next free      */
};

struct eviltimer {                 /* evil-point timer (LJNEVIL), 13       */
     int attacker;                 /* +0x00  usrnum who earned the points  */
     int victim;                   /* +0x02  usrnum attacked or robbed     */
     signed char rounds;           /* +0x04  rounds left                   */
     int points;                   /* +0x05  evil points granted           */
     unsigned flags;               /* +0x07  1 robbed, 2 type 2 (no star)  */
     struct eviltimer *next;       /* +0x09  next timer                    */
};

struct exitupd {                   /* delayed exit change (LJNEXITS), 15   */
     long room;                    /* +0x00  room (room.roomnum)           */
     long map;                     /* +0x04  map (room.mapnum)             */
     int exit;                     /* +0x08  exit index                    */
     unsigned char delay;          /* +0x0A  countdown, update ticks       */
     struct exitupd *next;         /* +0x0B  next queued / next free       */
};

struct autocmb {                   /* autocombat state per channel, 9      */
     int user;                     /* +0x00  target usrnum, -1 none        */
     unsigned monster;             /* +0x02  target active monster, 0xFFFF */
     int atktype;                  /* +0x04  5 normal, 4 backstab          */
     char casting;                 /* +0x06  nonzero: cast spellnum        */
     int spellnum;                 /* +0x07  spell to cast                 */
};

struct topentry {                  /* top-list entry, topten[100], 99      */
     char userid[30];              /* +0x00  user-id                       */
     char name[11];                /* +0x1E  first name                    */
     char lastname[19];            /* +0x29  last name                     */
     USHORT classnum;               /* +0x3C  class number, 0 = empty       */
     char gang[20];                /* +0x3E  gang name                     */
     unsigned long exphi;          /* +0x52  experience, billions          */
     unsigned long explo;          /* +0x56  experience, remainder         */
     char edited[7];               /* +0x5A  "EDITED" or ""                */
     int nrecs;                    /* +0x61  WCCUSERS records (entry 0)    */
};

struct mudaddon {                  /* register_mud_addon() block, 48       */
     int version;                  /* +0x00  interface version, must be 3  */
     char name[30];                /* +0x02  add-on title                  */
     void (*menudisplay)(void);    /* +0x20  adds menu lines (prf_menu)    */
     int (*menucommand)(void);     /* +0x24  menu input, !=0 = handled     */
     int (*userdesc)(int usrnum);  /* +0x28  display_user_desc hook/NULL   */
     void (*reloadini)(void);      /* +0x2C  INI settings reloaded         */
};

struct pubuser {                   /* retrieve_public_userinfo() result, 195 */
     char userid[30];              /* +0x00  user-id                       */
     char name[11];                /* +0x1E  first name                    */
     char lastname[19];            /* +0x29  last name                     */
     char title[20];               /* +0x3C  title                         */
     char gang[20];                /* +0x50  gang name                     */
     char race[30];                /* +0x64  race name                     */
     char classname[30];           /* +0x82  class name                    */
     int level;                    /* +0xA0  level                         */
     char *hairlen;                /* +0xA2  hair length text              */
     char *haircolor;              /* +0xA6  hair colour text              */
     char sparelook1;              /* +0xAA  player.sparelook1             */
     char *eyecolor;               /* +0xAB  eye colour text               */
     char sparelook2;              /* +0xAF  player.sparelook2             */
     char sex;                     /* +0xB0  'M' = male                    */
     char *reputation;             /* +0xB1  legal-level name              */
     int sesstime;                 /* +0xB5  copy of player.sesstime (inf) */
     long playtime;                /* +0xB7  minutes played                */
     int lastdate;                 /* +0xBB  copy of player.lastdate (inf) */
     int lives;                    /* +0xBD  lives                         */
     long wealth;                  /* +0xBF  carried wealth in copper      */
};

struct actcode {                   /* add-on code from WCCADDON.SYS, 12    */
     long addon;                   /* +0x00  add-on number                 */
     char *code;                   /* +0x04  code text (allocated)         */
     struct actcode *next;         /* +0x08  next code                     */
};

struct kick {                      /* module timer queue node (LJNBKGND), 12 */
     unsigned long when;           /* +0x00  due time                      */
     void (*rou)();                /* +0x04  routine to call               */
     struct kick *next;            /* +0x08  next node                     */
};

struct ganginv {                   /* pending gang invitation (LJNGANG), 26 */
     int unum;                     /* +0x00  invited channel               */
     char gang[20];                /* +0x02  gang name                     */
     struct ganginv *next;         /* +0x16  next invitation               */
};

struct bigexp {                    /* new_calc_exp_needed() result, 8      */
     unsigned long expbil;         /* +0x00  billions (14:1CD1 %lu%09lu)   */
     unsigned long exprem;         /* +0x04  remainder                     */
};

/* The next three are used only inside one object.  Their sizes are        */
/* CONFIRMED.  fighter and atkres are mapped from LJNCOMBT's code (its     */
/* prelude explains them); mapcell's map comes from LJNMAP's               */
/* process_room() and printmap().                                          */

struct fighter {                   /* one side of a melee round: the       */
                                   /* combat numbers of a player or a      */
                                   /* monster (LJNCOMBT), 562              */
     int av;                       /* +0x000  attack value, "AV"           */
     int dv;                       /* +0x002  defence value, "DV"          */
     int defalign;                 /* +0x004  defence vs foe's alignment   */
     int dr;                       /* +0x006  damage resistance x10, "DR"  */
     unsigned long expval;         /* +0x008  experience for beating it    */
     unsigned long energy;         /* +0x00C  energy per attack, "EU"      */
     int mindmg;                   /* +0x010  least damage of a hit, "D"   */
     int maxdmg;                   /* +0x012  most damage of a hit         */
     int dodge;                    /* +0x014  dodge chance, "DG"           */
     char spareblk[4];             /* +0x016  never referenced             */
     char hitverbs[3][82];         /* +0x01A  hit verb: actor/target/room  */
     char hitunused;               /* +0x11E  never referenced             */
     long hitunusedl;              /* +0x120  never referenced             */
     int hitunusedi;               /* +0x124  never referenced             */
     char missverbs[3][82];        /* +0x117  miss verb, the same three    */
     char missunused;              /* +0x21E  never referenced             */
     int missunusedi;              /* +0x220  never referenced             */
     char weapon[30];              /* +0x210  weapon name                  */
     int crit;                     /* +0x22E  critical hit chance %, "CR"  */
     int defmod;                   /* +0x230  "Defence Modifier"           */
};

struct atkres {                    /* calculate_attack() result: one       */
                                   /* blow of a melee round, 14            */
     int kind;                     /* +0x00  outcome, ATK_xxx (LJNCOMBT)   */
     int damage;                   /* +0x02  hit points to take            */
     int rolled;                   /* +0x04  damage rolled (shown)         */
     int poison;                   /* +0x06  poison given; always 0        */
     unsigned long exp;            /* +0x08  experience (defender expval)  */
     unsigned energy;              /* +0x0C  energy the blow costs         */
};

struct mapcell {                   /* one square of the sysop map, 65      */
     unsigned long roomnum;        /* +0x00  room drawn here, 0 = empty    */
     unsigned long exits[NDIRS];   /* +0x04  room.exits[], hidden ones 0   */
     int exittypes[NDIRS];         /* +0x2C  room.exittypes[] (EXIT_)      */
     char symbol;                  /* +0x40  room type letter, or '*'      */
};

struct actindex {                  /* in-memory action list entry, 32      */
     char name[30];                /* +0x00  action.name, no white space   */
     int targets;                  /* +0x1E  action.targets                */
};

/* struct saunam is completed by gcsp.h, which only the client/server      */
/* agent object (LJNMISC4) includes.  This keeps BC from warning about it  */
/* in every other object; it has no effect on the generated code.          */
#pragma warn -stu

/*--- variables shared between the files -----------------------------------*/

/* LJNUTIL (seg2, data seg35) */
extern char toopowerful;                    /* seg35:0002 */

/* LJNGAME (seg3, data seg36) */
extern char *mudver;                        /* seg36:0000 */
extern int maxnamelen;                      /* seg36:0008 */
extern char devmode;                        /* seg36:000A */
extern char recovflag;                      /* seg36:000B */
extern char subbbs;                         /* seg36:000C */
extern char *recbuf;                        /* seg36:000E */
extern struct player *userbuf;              /* seg36:0012 */
extern char arenasafe;                      /* seg36:001A */
extern USHORT dbcorrupt;                    /* seg36:001C */
extern int nmonqref;                        /* seg36:001E */
extern struct monqref *monqref;             /* seg36:0020 */
extern struct usrflags *uflags;             /* seg36:002E */
extern struct usrstate *ustate;             /* seg36:0032 */
extern FILE *mudmb;                         /* seg36:0036 */
extern FILE *textmb;                        /* seg36:003A */
extern FILE *helpmb;                        /* seg36:003E */
extern DFAFILE *racebb;                     /* seg36:0042 */
extern DFAFILE *classbb;                    /* seg36:0046 */
extern DFAFILE *userbb;                     /* seg36:004A */
extern DFAFILE *roombb;                     /* seg36:004E */
extern DFAFILE *shopbb;                     /* seg36:0052 */
extern DFAFILE *itembb;                     /* seg36:0056 */
extern DFAFILE *itownbb;                    /* seg36:005A */
extern DFAFILE *spellbb;                    /* seg36:005E */
extern DFAFILE *knmonbb;                    /* seg36:0062 */
extern DFAFILE *acmonbb;                    /* seg36:0066 */
extern DFAFILE *bankbb;                     /* seg36:006A */
extern DFAFILE *msgbb;                      /* seg36:006E */
extern DFAFILE *gangbb;                     /* seg36:0072 */
extern DFAFILE *textbb;                     /* seg36:0076 */
extern DFAFILE *actbb;                      /* seg36:007A */
extern DFAFILE *vacnbb;                     /* seg36:007E */
extern int devlevel;                        /* seg36:0082 */
extern char demomode;                       /* seg36:0560 */
extern char demodated;                      /* seg36:0561 */
extern USHORT bootmin;                      /* seg36:0562 */
extern unsigned long cycflags;              /* seg36:056C */
extern int mudstt;                          /* seg36:0E0A */
extern int bbsvernum;                       /* seg36:0E0C */
extern unsigned char mappings[256];         /* seg36:0E0E */
extern char datapath[62];                   /* seg36:0F0E */
/*
LJNGAME.C defines topten and must not see this declaration first: BC
4.52 addresses a variable that was declared extern before its
uninitialised definition with "push SEG", but the original pushes DS
for topten in reload__wccmmud (3:0EF0), so in the original file topten
had no earlier extern declaration (datapath, pushed with SEG at 3:13EF,
did).  The LJNGAME prelude defines LJNGAME_C to leave this line out.
*/
#ifndef LJNGAME_C
extern struct topentry topten[100];         /* seg36:0F4E */
#endif

/* LJNTABLE (seg7, data seg39) */
extern int revdir[10];                      /* seg39:0000 */
extern char *dirnames[10];                  /* seg39:0014 */
extern char *dirnames2[10];                 /* seg39:003C */
extern char *dirnames3[10];                 /* seg39:0064 */
extern char *dirabbrs[10];                  /* seg39:008C */
extern char *exittypes[26];                 /* seg39:00B4 */
extern char *roomtypes[9];                  /* seg39:011C */
extern char *shoptypes[14];                 /* seg39:0140 */
extern char *montypes[40];                  /* seg39:0178 */
extern char *pronouns[3];                   /* seg39:0218 */
extern char *followtypes[5];                /* seg39:0224 */
extern char *alignments[8];                 /* seg39:0238 */
extern char *itemtypes[13];                 /* seg39:0258 */
extern char *materials[8];                  /* seg39:028C */
extern char *magerytypes[7];                /* seg39:02AC */
extern char *weapontypes[5];                /* seg39:02C8 */
extern char *armourtypes[11];               /* seg39:02DC */
extern char *weaponclasses[11];             /* seg39:0308 */
extern char *wornlocs[21];                  /* seg39:0334 */
extern char *coindescs[6];                  /* seg39:0388 */
extern char *currnames[6];                  /* seg39:03A0 */
extern char *currname1[7];                  /* seg39:03B8 */
extern char *objtypes[5];                   /* seg39:03D4 */
extern char *spelltypes[5];                 /* seg39:03E8 */
extern char *resisttypes[8];                /* seg39:03FC */
extern char *spelltargets[15];              /* seg39:041C */
extern char *haircolors[11];                /* seg39:0458 */
extern char *hairlengths[7];                /* seg39:0484 */
extern char *eyecolors[18];                 /* seg39:04A0 */
extern char *statnames[8];                  /* seg39:04E8 */
extern char *ganghouses[12];                /* seg39:0508 */

/* LJNBUFF (seg10, data seg42) */
extern int btvsaves;                        /* seg42:0002 */
extern struct bufcache knowncache;          /* seg42:0036 */
extern struct bufcache bankcache;           /* seg42:007C */
extern char recovering;                     /* seg42:00D6 */
extern char needrecov;                      /* seg42:00D7 */
extern int savereqs;                        /* seg42:00DE */

/* LJNGLOBL (no code, data seg43) */
extern int roombuf;                         /* seg43:0000 */
extern int itembuf;                         /* seg43:0002 */
extern int monsbuf;                         /* seg43:0004 */
extern int kmonsbuf;                        /* seg43:0006 */
extern int spelbuf;                         /* seg43:0008 */
extern int racebuf;                         /* seg43:000A */
extern int shopbuf;                         /* seg43:000C */
extern int classbuf;                        /* seg43:000E */
extern int bankbuf;                         /* seg43:0010 */
extern int messbuf;                         /* seg43:0012 */
extern int gangbuf;                         /* seg43:0014 */
extern int gamcrd;                          /* seg43:0016 */
extern int realcrd;                         /* seg43:0018 */
extern int freemin;                         /* seg43:001A */
extern int buftosav;                        /* seg43:001C */
extern int seccreate;                       /* seg43:0028 */
extern int secoth;                          /* seg43:002A */
extern int secbuff;                         /* seg43:002C */
extern int initflag;                        /* seg43:002E */
extern int minoth;                          /* seg43:0030 */
extern int secslow;                         /* seg43:0032 */
extern int secmed;                          /* seg43:0034 */
extern int secfast;                         /* seg43:0036 */
extern int newplrhp;                        /* seg43:0038 */
extern int newplrunk;                       /* seg43:003A */
extern int newplrenergy;                    /* seg43:003C */
extern int newplrval2;                      /* seg43:003E */
extern int trainlives;                      /* seg43:0040 */
extern char *usrcurnm;                      /* seg43:0042 */
extern int platperrunic;                    /* seg43:0046 */
extern int goldperplat;                     /* seg43:0048 */
extern int silvpergold;                     /* seg43:004A */
extern int copperpersilv;                   /* seg43:004C */
extern int deathhp;                         /* seg43:004E */
extern long startroom;                      /* seg43:0052 */
extern long reincroom;                      /* seg43:0056 */
extern long evilreincroom;                  /* seg43:005A */
extern long jailroom;                       /* seg43:005E */
extern int xtralvl;                         /* seg43:0062 */
extern int regenmins;                       /* seg43:0064 */
extern int gangexp;                         /* seg43:0066 */
extern char talkchar;                       /* seg43:0068 */
extern char yellchar;                       /* seg43:0069 */
extern long exemptitem1;                    /* seg43:006A */
extern long exemptitem2;                    /* seg43:006E */
extern long exemptitem3;                    /* seg43:0072 */
extern int smashrounds;                     /* seg43:0076 */
extern int smashpenalty;                    /* seg43:0078 */
extern int defchatrate;                     /* seg43:007A */
extern int secenergy;                       /* seg43:007C */
extern int licusers;                        /* seg43:007E */
extern int maxingame;                       /* seg43:0080 */
extern int maxtop;                          /* seg43:0082 */
extern char *invglo1;                       /* seg43:0084 */
extern char *invglo2;                       /* seg43:0088 */
extern char *invglo3;                       /* seg43:008C */
extern char *invglo4;                       /* seg43:0090 */
extern char *invglo5;                       /* seg43:0094 */
extern char *invglo6;                       /* seg43:0098 */
extern char *invglo7;                       /* seg43:009C */
extern char *invglo8;                       /* seg43:00A0 */
extern char *invglo9;                       /* seg43:00A4 */
extern char *invglo10;                      /* seg43:00A8 */
extern char punhup;                         /* seg43:00AC */
extern int evilkeep;                        /* seg43:00B0 */
extern char *mailuser;                      /* seg43:00B2 */
extern int profchek;                        /* seg43:00B6 */
extern int initrate;                        /* seg43:00B8 */
extern int pollrate;                        /* seg43:00BA */
extern int curpollrate;                     /* seg43:00BC */
extern char expinten;                       /* seg43:00BE */
extern int lvldiff;                         /* seg43:00C2 */
extern char demolvl;                        /* seg43:00C4 */
extern char minhuphp;                       /* seg43:00C5 */
extern char maxhuphp;                       /* seg43:00C6 */
extern char maxhupit;                       /* seg43:00C7 */
extern int inactive;                        /* seg43:00C8 */
extern char keepexp;                        /* seg43:00CA */
extern char lightevy;                       /* seg43:00CB */
extern char *sysopkey;                      /* seg43:00CC */
extern char *loankey;                       /* seg43:00D0 */
extern char *playkey;                       /* seg43:00D4 */
extern char *noplayky;                      /* seg43:00D8 */
extern char *savekey;                       /* seg43:00DC */
extern char *nodmokey;                      /* seg43:00E0 */
extern char *nokickey;                      /* seg43:00E4 */
extern char *gamopkey;                      /* seg43:00E8 */
extern char *auctkey;                       /* seg43:00EC */
extern char *gosskey;                       /* seg43:00F0 */
extern char *nopaykey;                      /* seg43:00F4 */
extern int gendergo;                        /* seg43:00F8 */
extern char enablawf;                       /* seg43:00FA */
extern int epcycle;                         /* seg43:00FC */
extern int epamount;                        /* seg43:00FE */
extern int maxepday;                        /* seg43:0100 */
extern int deluser;                         /* seg43:0106 */

/* LJNABIL (seg12, data seg45) */
extern char *abilnames[189];                /* seg45:0000 */

/* LJNACMB (seg15, data seg49) */
extern int atktype;                         /* seg49:0000 */
extern int atkmove;                         /* seg49:0002 */
extern char inautocmb;                      /* seg49:000C */
extern char autocasting;                    /* seg49:000D */

/* LJNEVIL (seg17, data seg52) */
extern char *legalcolors[8];                /* seg52:0004 */
extern char *legalnames[8];                 /* seg52:0024 */

/* LJNUPDT (seg21, data seg58) */
extern char upddbopen;                      /* seg58:0008 */
extern int purgemins;                       /* seg58:000A */
extern int purgedays;                       /* seg58:000C */
extern int purgeexp;                        /* seg58:000E */
extern char xrefdelete;                     /* seg58:004C */
extern char xrefitems;                      /* seg58:004D */

/* LJNMISC3 (seg24, data seg64) */
extern char vacavail;                       /* seg64:0000 */

/* LJNGLOB2 (no code, data seg65) */
extern char *clrtbl[40][4];                 /* seg65:0000 */
extern int maxclr;                          /* seg65:0280 */

/* LJNLOG (seg32, data seg76) */
extern int tracklim;                        /* seg76:0000 */
extern char exptopgang;                     /* seg76:0002 */
extern char updspeed;                       /* seg76:0003 */
extern char logsyscmds;                     /* seg76:0004 */
extern int racechgdur;                      /* seg76:0006 */
extern char classchg;                       /* seg76:0008 */
extern char tournament;                     /* seg76:0009 */
extern long maxbankbal;                     /* seg76:000A */
extern char blanklast;                      /* seg76:000E */
extern int logdeaths;                       /* seg76:0010 */
extern int codectwinks;                     /* seg76:0012 */
extern int kidgloves;                       /* seg76:0014 */
extern char mmlogfile[100];                 /* seg76:0080 */
extern char sysrstrooms[16];                /* seg76:00E4 */
extern char sysmapkey[16];                  /* seg76:00F4 */
extern char sysrptkey[16];                  /* seg76:0104 */
extern char sysgotokey[16];                 /* seg76:0114 */
extern char syslightkey[16];                /* seg76:0124 */
extern char sysstatkey[16];                 /* seg76:0134 */
extern char sysaddlifekey[16];              /* seg76:0144 */
extern char sysretrainkey[16];              /* seg76:0154 */
extern char sysalignkey[16];                /* seg76:0164 */
extern char syseditevilkey[16];             /* seg76:0174 */
extern char sysjailkey[16];                 /* seg76:0184 */
extern char sysspeakkey[16];                /* seg76:0194 */
extern char syslistuserkey[16];             /* seg76:01A4 */
extern char syslistlimkey[16];              /* seg76:01B4 */
extern char sysuserinfokey[16];             /* seg76:01C4 */
extern char syschangekey[16];               /* seg76:01D4 */
extern char sysbufferskey[16];              /* seg76:01E4 */
extern char systoptenkey[16];               /* seg76:01F4 */
extern char sysdisbandkey[16];              /* seg76:0204 */
extern char sysclrsuicidekey[16];           /* seg76:0214 */
extern char sysdisgangs[16];                /* seg76:0224 */
/*--- end of the shared variables -----------------------------------------*/

/*--- functions shared between the files -----------------------------------*/

/* LJNUTIL (seg2, data seg35) */
void EXPORT update_allowed_worn_items(struct player *p,int usrnum);
void convert_old_abilities(struct player *p);
int EXPORT load_player(int usrnum);
void EXPORT create_player(int usrnum);
void EXPORT add_experience(int usrnum,long exp,char verbose);
char EXPORT drag_user(int usrnum,int draggee,int exit);
long get_user_room(int usrnum);
void set_user_location(int usrnum,long room,long map,char no_history);
char get_user_talk_fast(int usrnum);
void set_user_talk_fast(int usrnum,char fast);
long get_user_map(int usrnum);
char *get_user_name(int usrnum);
int set_user_race(int usrnum,int race);
int set_user_class(int usrnum,int class);
void set_user_channel(int usrnum,char channel);
char get_user_channel(int usrnum);
void set_user_statline(int usrnum,char mode);
void set_user_display_mode(char verbose,int usrnum);
char is_addon_activated(long addon);
char EXPORT sneak(int usrnum,int exit);
void EXPORT clear_search_flags(struct player *p,struct room *rm);

char EXPORT move_user(int usrnum,int exit,int how);

int EXPORT
add_monster_to_room(struct room *rm,long room,long map,long monster);
char *get_addon_name(long addon);
int EXPORT
take_monster_from_room(struct room *rm,long room,long map,long monster);
int EXPORT confirm_monster_in_room(long room,long map,long monster);
int EXPORT check_kill_user(struct player *p,int usrnum);

void EXPORT roll_stats(int usrnum);

void EXPORT calculate_secondary_stats(int usrnum,int mode);

char EXPORT shop_sells_item(struct shop *shop,struct item *item);
void EXPORT buy_item(long shop,char *name);
void EXPORT sell_item(long shop,char *name,char appraise);
struct item * EXPORT
get_item_from_name(char *name,struct shop *shop,int *count);
struct item * EXPORT
get_shop_item_from_name(char *name,struct shop *shop,int *count);
struct spell * EXPORT get_spell_from_name(char *name);

char EXPORT add_spell_to_spellbook(int usrnum,int spell);

void EXPORT purge_spell_from_spellbook(struct player *p,int spell);

char EXPORT
add_item_to_inventory(int usrnum,long itemno,int charges,struct item *item);
char EXPORT
remove_item_from_inventory(
int usrnum,
long itemno,
int *charges,
struct player *p);
int EXPORT
add_item_to_room(long room,long map,long item,char hidden,int charges);

int EXPORT dispose_of_item_in_room(long room,long map,long item,int charges);

int EXPORT dispose_of_item_in_trail(long item,int charges,struct player *p);

struct item * EXPORT
remove_item_from_room(long room,long map,char *name,char *hidden,int *charges);
char EXPORT wear_armour(int unum,char *name,struct item *item);
void EXPORT remove_armour(int unum,char *name,char force);
long EXPORT deposit_gold(long bank,int unum,long amount);
long EXPORT withdraw_gold(long bankbook,int usrnum,long amount);
long EXPORT borrow_gold(long bankbook,int usrnum,long amount);
long EXPORT repay_gold(long bankbook,int usrnum,long amount);

int EXPORT match_string(char *str,char **table,char exact);

void EXPORT track_player(int target,int usrnum);

void EXPORT track_monster(unsigned monster,int usrnum);
int EXPORT direction_player_travelling(int traveller,int viewer);
int EXPORT dir_monster_travelling_coord(long monster,long room,long map);
int EXPORT dir_player_travelling_coord(int usrnum,long room,long map);
void EXPORT stop_following(int leader,int follower);
char *get_subject_pronoun_cap(int usrnum);
char *get_subject_pronoun(int usrnum);
char *get_object_pronoun(int usrnum);
char *get_possessive_pronoun(int usrnum);
char EXPORT add_to_group(int usrnum,int member,char link_all);
int EXPORT get_user_number(char *name,char exact);
int EXPORT get_user_number_from_id(char *userid);
void EXPORT change_user_rank(int usrnum,int rank);
void EXPORT add_delay(int usrnum,char delay);
char EXPORT delay_done(int usrnum);
int EXPORT ljnsame(char *typed,char *name);
int EXPORT h_ljnsame(char *typed,char *name);
long EXPORT get_user_currency(int usrnum);
void EXPORT cleanup_currency(int usrnum);
long EXPORT
convert_currency(
unsigned long runic,
unsigned long platinum,
unsigned long gold,
unsigned long silver,
unsigned long copper);
char EXPORT
check_currency(
int usrnum,
long runic,
long platinum,
long gold,
long silver,
long copper);
char EXPORT
deduct_currency(
int usrnum,
long runic,
long platinum,
long gold,
long silver,
long copper,
char show);
long EXPORT calc_exp_needed(int level,int exp_mod);
char EXPORT train_level(int usrnum);
int EXPORT get_light_level(int usrnum,struct player *p,char **description);
void EXPORT rob_user(int target,char *what);
void EXPORT rob_monster(unsigned monster,char *what);

int EXPORT get_armour_rating(struct player *p,int *absorb);

long EXPORT get_coin_weight(int usrnum,struct player *p);

int EXPORT get_encumbrance_percent(int usrnum,struct player *p);

char EXPORT user_can_use(struct player *p,struct item *item);
char EXPORT user_can_use_spell(struct player *p,struct spell *spell);
char EXPORT dismiss_users_angels(int usrnum);
char EXPORT deduct_item_charge(int usrnum,struct item *item,int *charges);
char EXPORT user_being_dragged(int usrnum);
void EXPORT stop_dragging_user(int usrnum);
void EXPORT stop_users_exit(int usrnum);
void EXPORT search_for_hidden_exits(int usrnum,int attempt);
void EXPORT ask_monster_a_question(long monster,char *question);
char EXPORT monster_could_attack(int usrnum,struct player *p);
char EXPORT user_is_wearing(int unum,long itemno);
char EXPORT check_confusion(int usrnum,struct player *p);
void EXPORT cleanup_when_user_leaves(int usrnum);
long EXPORT get_max_weight(int usrnum,struct player *p);
void EXPORT remove_from_group(int usrnum);
char EXPORT
user_allowed_in_room(
int usrnum,
long room,
long map,
int from_type,
char look_only);
void EXPORT build_kai_power_cache(void);
void EXPORT update_kai_powers(int usrnum);
char exit_is_available(struct player *p,int exit);

/* LJNGAME (seg3, data seg36) */
void EXPORT init__wccmmud(void);
void EXPORT majormud_send_mail(char *to,char *subject,char *text);
void EXPORT internal_error(char *msg,int unum);
void EXPORT send_feedback_mail(int unum);
void pace_automatic_update(long total);
void EXPORT edit_character_stats(char newchar);
char EXPORT find_user_name(char *name);
void EXPORT delete_offline_mmud_user(char *userid);
char EXPORT invalid_global(void);
void EXPORT reload__wccmmud(void);
GBOOL EXPORT ljngame_lonrou(void);
GBOOL EXPORT ljngame_sttrou(void);
GBOOL EXPORT ljngame_injrou(void);
GBOOL EXPORT ljngame_lofrou(void);
void EXPORT ljngame_stsrou(void);
void EXPORT ljngame_huprou(void);
void EXPORT ljngame_mcurou(void);
void EXPORT ljngame_dlarou(char *uid);
void EXPORT ljngame_finrou(void);
void EXPORT handle_CHAR_input(int unum);
void EXPORT majormud_syscyc(void);
void EXPORT ljngame_user_polling_routine(void);
void EXPORT ljngame_validate_name_polling(void);
unsigned EXPORT stat_amount_used(unsigned base,unsigned target);
int EXPORT ljnvfy(int fldno,char *answer);
void EXPORT ljndun(SHORT save);
void EXPORT end_release_note_listing(SHORT ok);
void update_sysop_status(int code);
char check_demo_days_left(void);
char check_demo_variant(void);
char is_bturno_listed(void);

/* LJNCMDS (seg4, data seg37) */
int EXPORT handle_commands(void);
void EXPORT end_listing(SHORT ok);

/* LJNPARSE (seg5, data seg38) */
void EXPORT parse_p_command(int *cmd,char *word);
void EXPORT parse_r_command(int *cmd,char *word);
void EXPORT parse_s_command(int *cmd,char *word);
void EXPORT parse_t_command(int *cmd,char *word);
void EXPORT parse_u_command(int *cmd,char *word);
void EXPORT parse_w_command(int *cmd,char *word);
int EXPORT parse_command(int *cmd,char *word);

/* LJNBKGND (seg6, data seg38) */
void EXPORT init_emulation(void);
void EXPORT start_emulation(int unum);
void EXPORT stop_emulation(int unum);
void EXPORT show_current_emulations(void);
void EXPORT energy_update_character(int unum);
void EXPORT energy_update_monster(struct actmon *mon);
void EXPORT background_energy(void);
void EXPORT background_monster_create(void);
void EXPORT background_other(void);
void EXPORT background_save_buffers(void);
void EXPORT background_slow(void);
void EXPORT background_medium(void);
void EXPORT background_fast(void);
void EXPORT slow_update_characters(void);
void EXPORT medium_update_characters(void);
void EXPORT fast_update_characters(void);
void EXPORT slow_update_character(int unum);
void EXPORT medium_update_character(int unum);
void EXPORT fast_update_character(int unum);
void EXPORT slow_update_monsters(void);
void EXPORT slow_update_next_monster(void);
void EXPORT medium_update_monsters(void);
void EXPORT medium_update_next_monster(void);
void EXPORT fast_update_monsters(void);
void EXPORT fast_update_next_monster(void);
void EXPORT slow_update_monster(struct actmon *mon);
void EXPORT medium_update_monster(struct actmon *mon);
void EXPORT fast_update_monster(struct actmon *mon);
void EXPORT save_characters(void);
void EXPORT shuffle_mappings(void);
void EXPORT my_rtkick(int time,void (*rouptr)());
void EXPORT perform_kicks(void);
void EXPORT background_inactivity(void);
void EXPORT deduct_exempt_credits(int unum);
void EXPORT perform_random_event(int roll);

/* LJNTABLE (seg7, data seg39) */
char * EXPORT get_race_name(int racenum);
char * EXPORT get_class_name(int classnum);

/* LJNMONST (seg8, data seg40) */
long EXPORT
generate_monster(
long roomno,
long mapno,
int areatype,
long monnum,
unsigned minlevel,
unsigned maxlevel,
int owner,
char ally,
char force);

int EXPORT check_kill_monster(struct actmon *mon,int usrnum);

char EXPORT move_monster(long monnum,int dir,int usrnum,char follow);

int EXPORT
monster_cast_area(
struct actmon *mon,
struct monster *km,
int slot,
int spellnum,
int level);

int EXPORT
monster_cast(
struct actmon *mon,
struct monster *km,
int slot,
int usrnum,
struct player *plr,
int spellnum);
char EXPORT
monster_rob_user(
struct actmon *mon,
struct monster *km,
int slot,
int usrnum,
struct player *plr);

void EXPORT
monster_display_spell_success(
int usrnum,
struct spell *spell,
struct actmon *mon,
char *tgtname,
int damage);

int EXPORT
monster_add_cast_spell_to_user(
int usrnum,
int spellnum,
int duration,
int effect,
struct spell *spell,
struct actmon *mon,
char extend);

void EXPORT
handle_following_monsters(int usrnum,long mapno,long roomno,int dir);

char EXPORT give_monsters_a_free_attack(int usrnum);

char EXPORT check_monster_confusion(struct actmon *mon);

long EXPORT get_unique_active_monster_number(void);

long EXPORT
calc_minutes_difference(
unsigned nowdate,
unsigned nowtime,
unsigned olddate,
unsigned oldtime);

char * EXPORT get_random_name(long textblk,char *defname);

int EXPORT
monster_count_valid_targets(
struct spell *spell,
struct actmon *mon,
int *nhit,
int *nmiss);

char EXPORT
monster_add_duration_spell_to_room(
struct spell *spell,
int value,
struct actmon *mon);
void EXPORT monster_update_room_users_stats(void);
void remove_active_monster(struct actmon *mon,int settime);

void
monster_cast_random_spell(
struct monster *km,
struct actmon *mon,
int usrnum,
struct player *plr);

char
user_can_hit_monster(struct player *plr,struct actmon *mon,struct monster *km);

char
spell_can_hit_monster(
struct actmon *mon,
struct monster *km,
struct spell *spell);

int build_free_monster_list(unsigned lastnum);
void dump_active_monster_stats(void);

/* LJNCOMBT (seg9, data seg41) */

int EXPORT attack_user_user(int usrnum,long target,char announce);

int EXPORT attack_user_monster(int usrnum,long monnum);

int EXPORT attack_monster_user(long monnum,int usrnum);
int EXPORT attack_monster_monster(long attacker,long target);

char * EXPORT get_damage_descriptor(int damage);

void EXPORT display_attack_values(int unum);

char EXPORT is_weapon_too_fast_for_user(struct player *plr);
long EXPORT
compute_energy_used(
int maxenergy,
int combat,
int level,
int speed,
int agility,
int extra);
char EXPORT
move_player_to_fighter(struct player *plr,struct fighter *ftr,char style);
char EXPORT
move_monster_to_fighter(
struct actmon *mon,
struct fighter *ftr,
int attack,
char style);
struct atkres * EXPORT
calculate_attack(struct fighter *atk,struct fighter *def);

/* LJNBUFF (seg10, data seg42) */
unsigned long EXPORT get_last_item_number(void);
unsigned long EXPORT get_last_room_number(void);
unsigned EXPORT get_last_spell_number(void);
unsigned long EXPORT get_last_active_monster_number(void);
unsigned long EXPORT get_last_known_monster_number(void);
void EXPORT display_recovery_mode_status(void);
void EXPORT preload_and_generate_buffers(void);
void EXPORT allocate_buffers(void);
void EXPORT save_next_buffer(void);
void EXPORT save_buffers(int maxsave);
struct room * EXPORT mem_get_room(int slot);
char EXPORT save_room_from_buffer(int slot);
struct room * EXPORT
load_room_into_buffer(unsigned long mapnum,unsigned long roomnum,int slot);
struct room * EXPORT get_room_data(unsigned long roomnum,unsigned long mapnum);
struct player * EXPORT get_player(int unum);
struct item * EXPORT mem_get_item(int slot);
char EXPORT save_item_from_buffer(int slot);
struct item * EXPORT load_item_into_buffer(unsigned long itemnum,int slot);
struct item * EXPORT get_item_data(unsigned long itemnum);
struct actmon * EXPORT mem_get_monster(int slot);
char EXPORT save_monster_from_buffer(int slot);
struct actmon * EXPORT load_monster_into_buffer(unsigned long monnum,int slot);
struct actmon * EXPORT get_monster_data(unsigned long monnum);
int EXPORT delete_monster(unsigned long monnum);
unsigned long EXPORT find_monster_in_memory(char *name);
struct monster * EXPORT mem_get_known_monster(int slot);
char EXPORT save_known_monster_from_buffer(int slot);
struct monster * EXPORT
load_known_monster_into_buffer(unsigned long monnum,int slot);
struct monster * EXPORT get_known_monster_data(unsigned long monnum);
struct spell * EXPORT mem_get_spell(int slot);
char EXPORT save_spell_from_buffer(int slot);
struct spell * EXPORT load_spell_into_buffer(unsigned spellnum,int slot);
struct spell * EXPORT get_spell_data(unsigned spellnum);
struct class * EXPORT mem_get_class(int slot);
char EXPORT save_class_from_buffer(int slot);
struct class * EXPORT load_class_into_buffer(unsigned classnum,int slot);
struct class * EXPORT get_class_data(unsigned classnum);
struct race * EXPORT mem_get_race(int slot);
char EXPORT save_race_from_buffer(int slot);

struct race * EXPORT load_race_into_buffer(unsigned racenum,int slot);

struct race * EXPORT get_race_data(unsigned racenum);
struct shop * EXPORT mem_get_shop(int slot);
char EXPORT save_shop_from_buffer(int slot);
struct shop * EXPORT load_shop_into_buffer(unsigned long shopnum,int slot);
struct shop * EXPORT get_shop_data(unsigned long shopnum);
struct bankbook * EXPORT mem_get_bankbook(int slot);
char EXPORT save_bankbook_from_buffer(int slot);
struct bankbook * EXPORT
load_bankbook_into_buffer(char *name,unsigned long shopnum,int slot);
struct bankbook * EXPORT get_bankbook_data(char *name,unsigned long shopnum);
struct mudmsg * EXPORT mem_get_message(int slot);
char EXPORT save_message_from_buffer(int slot);
struct mudmsg * EXPORT load_message_into_buffer(unsigned long msgnum,int slot);
void dump_active_monsters(void);
struct mudmsg * EXPORT get_message_data(unsigned long msgnum);
struct gang * EXPORT mem_get_gang(int slot);

char EXPORT save_gang_from_buffer(int slot);

struct gang * EXPORT load_gang_into_buffer(char *name,int slot);
struct gang * EXPORT get_gang_data(char *name);
void EXPORT display_top_gangs(int count);
void EXPORT remove_users_bankbooks(int unum);
void EXPORT delete_users_bankbooks(char *name);
void EXPORT display_users_bankbooks(int unum);
unsigned long EXPORT get_users_bankbook_balance(int unum);
void EXPORT display_buffer_statistics(void);
void EXPORT clear_statistics(void);
char EXPORT get_text_block(unsigned long textid,int seq,struct textblk *blk);
void EXPORT reinitialize_buffers(int rate,char recover);
void EXPORT clear_player(int unum);
void EXPORT clear_room(int slot);
void EXPORT clear_item(int slot);
void EXPORT clear_monster(int slot);
void EXPORT clear_known_monster(int slot);
void EXPORT clear_spell(int slot);
void EXPORT clear_class(int slot);
void EXPORT clear_race(int slot);

void EXPORT clear_shop(int slot);

void EXPORT clear_bankbook(int slot);
void EXPORT clear_message(int slot);
void EXPORT clear_gang(int slot);
void EXPORT clear_players_to_null(void);
void EXPORT clear_rooms_to_null(void);
void EXPORT clear_items_to_null(void);
void EXPORT clear_monsters_to_null(void);
void EXPORT clear_known_monsters_to_null(void);
void EXPORT clear_spells_to_null(void);
struct textblk *allocate_text_block(void);
void free_text_block(struct textblk *blk);
void EXPORT clear_classes_to_null(void);
void EXPORT clear_races_to_null(void);
void EXPORT clear_shops_to_null(void);
void EXPORT clear_bankbooks_to_null(void);
void EXPORT clear_messages_to_null(void);
void EXPORT clear_gangs_to_null(void);

/* LJNDISP (seg11, data seg44) */
void EXPORT prf_wait_cycle(void);
void EXPORT display_only_topten(void);
void EXPORT display_next_topten(struct topentry *top);
void EXPORT display_topten(int count,struct topentry *top);
void EXPORT display_top_gang_header(void);
void EXPORT display_a_top_gang(struct gang *gang,int rank);
void EXPORT display_next_topten_gang(void);
void EXPORT show_status(int usernum);
void EXPORT show_health(int usernum);
void EXPORT
display_room_desc(
int usernum,
char longdesc,
char skipmove,
int fromexit,
int unused);
void EXPORT display_conversion_rates(int usernum);
void EXPORT display_LONG_room_desc(struct room *room);
int EXPORT display_users_hidden_in_room(int usernum,struct player *plr);
void EXPORT display_item_desc(unsigned long itemnum);
void EXPORT display_race_list(char brief);
void EXPORT display_class_list(char brief);
void EXPORT display_user_desc(long usernum);
void EXPORT display_monster_desc(unsigned long monnum);
void EXPORT display_shop_items(unsigned long shopnum,int usernum);
void EXPORT display_inventory_items(int usernum);

void EXPORT display_scan_of_users(char mode);

void EXPORT display_users_keys(int usernum);

void EXPORT display_users_spells(int usernum,int cmd);
void EXPORT display_visible_exits(int usernum,struct room *room,char send);

void EXPORT display_profile(int usernum);

void EXPORT
display_items_in_room(int usernum,struct room *room,char send,char search);
void EXPORT display_bank_balance(unsigned long shopnum,int usernum);
void EXPORT display_spell_desc(unsigned long spellnum);
void EXPORT display_party(int usernum);
void EXPORT display_list_of_limited_items(void);
void EXPORT display_new_list_of_limited_items(void);
void EXPORT display_list_of_all_items(void);
void EXPORT display_list_of_all_active_monsters(unsigned first,unsigned max);
void EXPORT display_list_of_all_known_monsters(void);
void EXPORT display_list_of_all_spells(void);
void EXPORT
display_entry_movement(
long exitnum,
unsigned long roomnum,
unsigned long mapnum);
char EXPORT display_item_in_shop(int usernum,char *itemname);
void EXPORT display_hidden_exit_status(unsigned long flags);
long EXPORT display_LONG_text(long textnum,char *arg);
long EXPORT
display_LONG_text_to_room(
unsigned long roomnum,
unsigned long mapnum,
long textnum,
char *arg);
void EXPORT display_gang_members(char *gangname,int usernum);
void EXPORT
display_debug_room_stats(
unsigned long roomnum,
unsigned long mapnum,
int usernum);
void EXPORT display_sysop_user_report(int usernum,int mode,char *filter);
void EXPORT display_next_reported_user(void);
char EXPORT display_protected_reason(struct player *plr);

char EXPORT display_coin_description(int usernum,char *word);

void EXPORT display_online_gang_members(char *gangname,int usernum);
void EXPORT display_desc_from_file(char *filename,char *prefix,char once);
void display_next_gang_member(void);

char EXPORT secret_visible_exit(struct room *room,int exitnum);

void knock_out_user(int usernum,struct player *plr);
int display_user_money(int usernum,struct player *plr);
char EXPORT visible_exit(struct room *room,int exitnum);
void EXPORT display_movement(struct player *plr,struct room *room,int exitnum);
int EXPORT sort_spell_list(struct player *plr);
void display_user_abilities(int usernum);

/* LJNABIL (seg12, data seg45) */

int EXPORT
get_user_ability_value(
int ability,
int usernum,
struct player *plr,
int ability2,
int *value2);

char EXPORT user_has_ability(int ability,int usernum,struct player *plr);

int EXPORT
get_monster_ability_value(
int ability,
unsigned long monnum,
struct actmon *mon,
struct monster *known);

char EXPORT
monster_has_ability(
int ability,
unsigned monnum,
struct actmon *mon,
struct monster *known);

int EXPORT
get_item_ability_value(int ability,unsigned long itemnum,struct item *item);

char EXPORT
item_has_ability(int ability,unsigned long itemnum,struct item *item);

int EXPORT
get_spell_ability_value(int ability,unsigned spellnum,struct spell *spell);

int EXPORT
spell_has_ability(int ability,unsigned spellnum,struct spell *spell);

void EXPORT update_dynamic_stats(struct player *plr);

void EXPORT
update_dynamic_with_ability(struct player *plr,int ability,int value);
void EXPORT negate_dynamic_with_ability(struct player *plr,int ability);

/* LJNSPELL (seg13, data seg46) */
void EXPORT clear_spell_told_flags(void);
char user_item_resists_spell(struct player *plr,USHORT spellnum);

char EXPORT cast_no_target(struct spell *spell,int casternum,char mode);

char EXPORT
cast_user_target(
struct spell *spell,
int casternum,
long targetnum,
char manual,
char flag);

char EXPORT
cast_monster_target(
struct spell *spell,
int casternum,
unsigned long monnum,
char manual);

char EXPORT
cast_item_target(
struct spell *spell,
int casternum,
unsigned long itemnum,
char manual);

void EXPORT
perform_routine_spell_player_upkeep(
int usernum,
struct player *plr,
struct spell *spell,
int power);

void EXPORT
perform_spell_termination_player_upkeep(
int usernum,
struct player *plr,
struct spell *spell,
int power,
char chain);

void EXPORT
perform_routine_spell_monster_upkeep(
struct actmon *mon,
struct spell *spell,
int power);

void EXPORT
perform_spell_termination_monster_upkeep(
struct actmon *mon,
struct spell *spell,
int power);

int EXPORT
add_cast_spell_to_user(
int usernum,
unsigned spellnum,
int duration,
int power,
struct spell *spell,
int casternum,
struct player *caster,
char renew);

int EXPORT
add_cast_spell_to_monster(
unsigned long monnum,
unsigned spellnum,
int duration,
int power,
struct spell *spell,
int casternum,
struct player *caster);
unsigned EXPORT get_spell_match_type(struct spell *spell);
void terminate_user_poison_spell(int usernum,struct player *plr);
int EXPORT get_spell_random_modifier(struct spell *spell,struct player *plr);

void EXPORT
display_spell_success(
int casternum,
int targetnum,
struct spell *spell,
struct player *caster,
char *targetname,
int amount);

char EXPORT
is_valid_target(
struct spell *spell,
struct player *caster,
struct player *target,
int casternum,
int targetnum,
char *evil);

char EXPORT
is_valid_monster_target(
struct spell *spell,
struct player *caster,
unsigned long monnum,
char *evil,
char istarget);

int EXPORT
count_valid_targets(
struct spell *spell,
struct player *caster,
int *nplayers,
int *nmonsters,
int casternum,
char *flags);

void EXPORT
add_duration_spell_to_room(struct spell *spell,int power,int casternum);

char EXPORT
add_evil_warnings_to_room(struct spell *spell,int casternum,char evil);

void EXPORT update_room_users_stats(struct spell *spell,int casternum);

void EXPORT silly_spell(int usernum,struct spell *spell,char targtype);

/* LJNUSE (seg14, data seg47) */
char EXPORT use_no_target(struct item *item,int usrnum,int dir);

char EXPORT
use_player_target(struct item *item,int usrnum,long target,int dir);

char EXPORT
use_monster_target(struct item *item,int usrnum,long target,int dir);

char EXPORT use_item_target(struct item *item,int usrnum,long target,int dir);
char EXPORT use_spell_target(struct item *item,int usrnum,long target,int dir);

void EXPORT
equip_apply_item_abilities(int usrnum,struct player *plr,struct item *item);

void EXPORT
unequip_apply_item_abilities(int usrnum,struct player *plr,struct item *item);

char EXPORT remove_logical_from_user(struct item *item,char *userid);
char EXPORT remove_logical_from_room(struct item *item,long map,long room);
char EXPORT remove_logical_from_monster(struct item *item,long actnum);
char EXPORT add_logical_to_user(struct item *item,char *userid);
char EXPORT add_logical_to_room(struct item *item,long map,long room);
char EXPORT add_logical_to_monster(struct item *item,long actnum);

/* LJNHELP (seg14, data seg48) */
void EXPORT help_text(char *topic);

/* LJNACMB (seg15, data seg49) */
void EXPORT clear_autocombat_info(int unum);
void EXPORT clear_backstab_attack_type(int unum);
void EXPORT display_autocombat_broken(int unum,char toroom);
void EXPORT init_autocombat(void);
void EXPORT kill_autocombat(int unum,char reset);
void EXPORT kill_autocombat_against(int target_usr);
void EXPORT kill_autocombat_against_monster(long monnum);
void EXPORT
engage_autocombat(
int unum,
int target_usr,
unsigned target_mon,
char spell,
int spellnum);
void EXPORT
distribute_experience(
int unum,
unsigned long exp,
int target_usr,
long target_mon,
long room,
long map);
void EXPORT validate_auto_combat(int unum);
char EXPORT restart_autocombat(int unum,char spell);
char EXPORT is_inside_autocombat(int unum);
char EXPORT is_in_pvp_combat(int unum);
char EXPORT is_combatting_user(int unum,int target);
char EXPORT is_combatting_monster(int unum,long monnum);
char EXPORT is_being_attacked(int unum);
char EXPORT attacker_is_in_same_room(int unum);

int EXPORT attacker_type(int unum);

int EXPORT get_my_attack_type(int unum);
char EXPORT do_autocombat_for_user(int unum);
void EXPORT do_autocombat(void);

long EXPORT match_combat_target(int unum,char *name,int *type);

void do_charmed_monster_combat(int unum,struct actmon *mon);
void do_backstab_autocombat(void);

/* LJNMAP (seg16, data seg50) */
void EXPORT
printmap(
long room,
long map,
char *mapfile,
char numbers,
signed char width,
signed char height);

void EXPORT process_room(long room,signed char x,signed char y);

/* LJNMISC1 (seg16, data seg51) */
void decode_text_block(struct textblk *tb);
char check_activation_code(char *code,int product);
void free_addon_sys(void);
char match_addon_sys_text(char *str,long key);

/* LJNEVIL (seg17, data seg52) */
char EXPORT get_legal_level(int evilpts);
char EXPORT
add_evil_points(
int attacker,
int victim,
int points,
signed char ticks,
char kind);
char EXPORT already_evil(int attacker,int victim);

char EXPORT evil_for_robbing(int attacker,int victim);

char EXPORT display_evil_star(int attacker,int victim);
void EXPORT
add_evil_timer(int attacker,int victim,signed char ticks,int points,char kind);
void EXPORT decrement_evil_timers(int attacker);

void EXPORT display_evil_timers(struct player *plr,int attacker);

void EXPORT save_evil_points(int unum);
void EXPORT delete_evil_points(char *userid);
int EXPORT get_saved_evil_points(char *userid);
char EXPORT attempt_to_forgive(int attacker,int victim);
char EXPORT begin_clearing_evil_points(void);
char EXPORT should_give_evil(int attacker,int victim);
char EXPORT is_in_retaliation(int unum);
void EXPORT remove_single_timer(int attacker,int victim);
void EXPORT clear_evil_points_routine(void);

/* LJNEXITS (seg17, data seg53) */
void EXPORT add_exit_to_list(long room,long map,int dir,int ticks);
void EXPORT background_update_exits(void);

/* LJNPEND (seg18, data seg54) */
int EXPORT execute_input(char queued);
char EXPORT commands_pending(int unum);
void EXPORT add_delayed_command(void);
void EXPORT execute_pending_command(int unum);
void EXPORT cleanup_pending_commands(int unum);

/* LJNCMDA (seg19, data seg55) */
int EXPORT cmd_any_attack(struct player *p,int cmd);
int EXPORT cmd_attack(struct player *p,int cmd);
int EXPORT cmd_backstab(struct player *p,int cmd);
int EXPORT cmd_killblow(struct player *p,int cmd);
int EXPORT cmd_smash(struct player *p,int cmd);
int EXPORT cmd_bash(struct player *p,int cmd);
int EXPORT cmd_kick(struct player *p,int cmd);
int EXPORT cmd_punch(struct player *p,int cmd);
int EXPORT cmd_jumpkick(struct player *p,int cmd);
int EXPORT cmd_look(struct player *p,int cmd);
int EXPORT cmd_track(struct player *p,int cmd);
int EXPORT cmd_tame(struct player *p,int cmd);
int EXPORT cmd_mesmerize(struct player *p,int cmd);
int EXPORT cmd_rob(struct player *p,int cmd);
int EXPORT cmd_stock(struct player *p,int cmd);
int EXPORT cmd_unstock(struct player *p,int cmd);
int EXPORT cmd_list(struct player *p,int cmd);
int EXPORT cmd_buy(struct player *p,int cmd);
int EXPORT cmd_sell(struct player *p,int cmd);
int EXPORT cmd_leave(struct player *p,int cmd);
int EXPORT cmd_follow(struct player *p,int cmd);
int EXPORT cmd_identity(struct player *p,int cmd);
int EXPORT cmd_join(struct player *p,int cmd);
int EXPORT cmd_broadcast(struct player *p,int cmd);
int EXPORT cmd_guard(struct player *p,int cmd);
int EXPORT cmd_sneak(struct player *p,int cmd);
int EXPORT cmd_picklock(struct player *p,int cmd);
int EXPORT cmd_search(struct player *p,int cmd);
int EXPORT cmd_open(struct player *p,int cmd);
int EXPORT cmd_close(struct player *p,int cmd);
int EXPORT cmd_drag(struct player *p,int cmd);
int EXPORT cmd_invite(struct player *p,int cmd);
int EXPORT cmd_uninvite(struct player *p,int cmd);
int EXPORT cmd_train(struct player *p,int cmd);
int EXPORT cmd_whisper(struct player *p,int cmd);
int EXPORT cmd_lock(struct player *p,int cmd);
int EXPORT cmd_map(struct player *p,int cmd);
int EXPORT cmd_create(struct player *p,int cmd);
int EXPORT cmd_aid(struct player *p,int cmd);
int EXPORT cmd_ask(struct player *p,int cmd);
int EXPORT cmd_greet(struct player *p,int cmd);
int EXPORT cmd_forgive(struct player *p,int cmd);
int EXPORT cmd_broadgang(struct player *p,int cmd);
int EXPORT cmd_disband(struct player *p,int cmd);
int EXPORT cmd_topten(struct player *p,int cmd);
int EXPORT cmd_set(struct player *p,int cmd);
int EXPORT cmd_experience(struct player *p,int cmd);
int EXPORT cmd_share(struct player *p,int cmd);
int EXPORT cmd_direct_message(struct player *p,int cmd);
int EXPORT cmd_demote(struct player *p,int cmd);
int EXPORT cmd_promote(struct player *p,int cmd);
int EXPORT cmd_markup(struct player *p,int cmd);

/* LJNRSTK (seg20, data seg56) */
void EXPORT check_initiate_restocking(long shop);
void EXPORT display_all_restocking_required(long shop);
void EXPORT restock_items(void);

/* LJNMISC2 (seg20, data seg57) */
char *make_activation_code(char *s,int n);
char *make_counted_code(char *s,int n);
char *make_tcpip_code(char *bturno,char *text,char *part);
char *make_addon_code(char *bturno,long addon,char *key);

/* LJNUPDT (seg21, data seg58) */
char EXPORT begin_updating(char *filename);
void EXPORT begin_refreshing_limited_items(char mode);
void EXPORT close_update_db(void);
void EXPORT begin_user_xref(void);
void EXPORT begin_user_item_xref(void);
void EXPORT load_monster_quickreferences(void);
void EXPORT automatic_update_polling_routine(void);
char EXPORT check_begin_updating(char *filename);
void EXPORT update_polling_routine(void);
char EXPORT refresh_search_active(struct item *item);
char EXPORT refresh_search_rooms(struct item *item);
char EXPORT refresh_search_users(struct item *item);
void reset_user_check_key(void);
char EXPORT refresh_search_none(struct item *item);
void EXPORT refresh_items_polling_routine(void);
void EXPORT xref_users_polling_routine(void);
void EXPORT xref_users_items_polling_routine(void);

/* LJNGANG (seg22, data seg59) */
char EXPORT invite_to_gang(int unum,char *gangname);
char EXPORT remove_offline_user_from_gang(char *name,char *gangname);
char EXPORT remove_from_gang(int unum,char *gangname);
void EXPORT join_gang(int unum,char *gangname);
void EXPORT clear_gang_invitations(int unum,char *gangname);

/* LJNACTS (seg22, data seg60) */
void EXPORT initialize_ljngame_actions(void);
int EXPORT handle_ljn_actions(void);
void EXPORT display_list_of_actions(void);
int EXPORT find_mud_action(char *word,struct action *act);

/* LJNCMDB (seg23, data seg61) */
int EXPORT cmd_use(struct player *plr,int cmd);
int EXPORT cmd_cast(struct player *plr,int cmd,int argbase);
int EXPORT cmd_quit(struct player *plr);
int EXPORT cmd_get(struct player *plr,int cmd);
int EXPORT cmd_sysop(struct player *plr,int cmd);
int EXPORT cmd_drop(struct player *plr,int cmd);
int EXPORT cmd_hide(struct player *plr,int cmd);
int EXPORT cmd_light(struct player *plr,int cmd);
int EXPORT cmd_eat(struct player *plr,int cmd);
int EXPORT cmd_drink(struct player *plr,int cmd);
int EXPORT cmd_give(struct player *plr,int cmd);
int EXPORT cmd_equip(struct player *plr,int cmd);
int EXPORT cmd_deposit(struct player *plr,int cmd);
int EXPORT cmd_withdraw(struct player *plr,int cmd);
int EXPORT cmd_borrow(struct player *plr,int cmd);
int EXPORT cmd_repay(struct player *plr,int cmd);
int EXPORT cmd_bankbook(struct player *plr,int cmd);
int EXPORT cmd_move(struct player *plr,int cmd);
int EXPORT cmd_disarm(struct player *plr);
int EXPORT cmd_suicide(struct player *plr,int cmd);
int EXPORT cmd_gossip(struct player *plr,int cmd);
int EXPORT cmd_appraise(struct player *plr,int cmd);
int EXPORT cmd_auction(struct player *plr,int cmd);
int EXPORT cmd_purge(struct player *plr,int cmd);
int EXPORT cmd_global(struct player *plr,int cmd);

/* LJNMULT (seg24, data seg62) */
void EXPORT reset_multiple_options(void);
int EXPORT add_multiple_option(char *name);
int EXPORT terminate_multiple_matches(char discard);

/* LJNTELL (seg24, data seg63) */
int EXPORT tell_group(char group,int except_unum);
int EXPORT tell_gang(char *gangname,int unum);

int EXPORT
tell_game(int except_unum,unsigned mask,char prompt,unsigned char sound);

int EXPORT
tell_room(
long map,
long room,
int except_unum1,
int except_unum2,
char noise,
char tell_blind,
char prompt,
unsigned char sound);

int EXPORT tell_user(int unum);
void EXPORT cleanup_data_for_cs(char *text);

/* LJNMISC3 (seg24, data seg64) */
void init_vacation_module(void);
void display_vacation_menu(void);
void handle_vacation_input(void);

/* LJNSUPP (seg25, data seg66) */
char user_is_in_game(int unum);
char user_is_in_module(int unum);
void rebuild_user_list(void);
void reset_room_monster_gen(long room,long map,char area);
void EXPORT save_player(int unum);
void EXPORT delete_player(int unum);
int EXPORT find_player(char *charname);
char EXPORT item_is_in_stock(long itemnum,struct shop *shop);
char user_ip_is_authorized(int unum);
void send_screen_start_code(int unum);
void send_screen_end_code(int unum);
char move_room_contents(long from_room,long map,long to_room);
char erase_item_from_room(long room,long map,long itemnum);
SHORT dos_time_to_minutes(USHORT dostime);
SHORT minutes_to_dos_time(USHORT minutes);

char
pvp_level_range_ok(
struct player *attacker,
struct player *victim,
int attacker_unum,
int victim_unum);

void call_fu_pause_vars(void);
void call_fu_unpause_vars(void);
char add_user_ability(struct player *plr,SHORT ability,int amount);
void run_room_exit_action(struct room *rm,long msgnum,int actnum,int exitnum);
SHORT is_valid_class(int classnum);
SHORT is_valid_race(int racenum);
SHORT check_database_problem(void);
int calc_hide_sneak_chance(struct player *plr,int maxchance,int except_unum);
void perform_sysop_text_block(int unum);
char * EXPORT proper_currency_name(long amount,int type);
char EXPORT can_see(int unum,struct player *plr,int *light,char **lightdesc);
char EXPORT can_sneak(int unum);

char EXPORT can_user_change_race(char *userid,int *cost);

void open_door_by_force(struct room *rm,int exit,int unum);
char EXPORT one_time_race_change(char *userid,int race);
char *get_class_title(int classnum,int level,char sex);
char EXPORT one_time_class_change(char *userid,int classnum);
char * EXPORT
get_component_string(char *text,unsigned char which,unsigned char *chosen);
int EXPORT share_currency(int unum,int amount,int type,char in_room);
char EXPORT ready_weapon(int unum,char *name,struct item *item);
void start_screen_mode(int unum);
void end_screen_mode(int unum);

/* LJNMISC4 (seg26, data seg67) */
void register_mud_agent(void);
void mud_agent_read(int direction,struct saunam *dpknam);
void mud_agent_write(struct saunam *dpknam,USHORT length,void *value);
void mud_agent_xferdone(void);
void mud_agent_abort(void);

/* LJNSPEC (seg27, data seg68) */
char EXPORT perform_matched_action(int usrnum,char *line);
char EXPORT perform_special_command(int usrnum,long textid);
char EXPORT perform_text_block_as_special_command(int usrnum,long textid);

/* LJNPERM (seg28, data seg69) */
void EXPORT save_permanent_info(int unum,char keepsome);
void EXPORT delete_permanent_info(struct player *plr);
char EXPORT update_user_with_permanent_info(struct player *plr);
void load_permanent_statline(struct player *plr);
char EXPORT begin_clearing_permanent_info(void);
void EXPORT clear_permanent_routine(void);

/* LJNBULL (seg28, data seg70) */
void EXPORT display_sysop_bulletin(void);
void EXPORT edit_sysop_bulletin(void);
SHORT EXPORT sysop_bulletin_done(SHORT quitex);

/* LJNPRMPT (seg29, data seg71) */
void EXPORT prf_menu(int usrnum);
char * EXPORT
substitute_string(char *tmpl,struct player *plr,int usrnum,char *title);

void EXPORT deposit_gangleaders_account(struct shop *shop,long amount);

struct bigexp * EXPORT new_calc_exp_needed(int level,int modifier);
void EXPORT restructure_experience(struct player *plr);
void EXPORT prf_prompt(int usrnum);
char * EXPORT get_hp_colour(int hp,int maxhp,int scheme);
void EXPORT prf_custom_statline(char *tmpl,struct player *plr,int usrnum);

/* LJNMISC5 (seg30, data seg72) */
int EXPORT pick_valid_random_direction(long map,long room);
int EXPORT commit_suicide(int usrnum);
void EXPORT update_weight_carried(struct player *plr,int usrnum);
void EXPORT add_quest_exp(int usrnum,int exp,char show);
char EXPORT wildcard_match(char *patterns,char *text);

/* LJNADDON (seg30, data seg73) */
int EXPORT register_mud_addon(struct mudaddon *addon);
int EXPORT retrieve_public_userinfo(char *name,struct pubuser *info);
int EXPORT retrieve_public_usrnum_userinfo(int usrnum,struct pubuser *info);
int EXPORT addon_adding_life_to_user(int usrnum);
char * EXPORT get_mud_ini_value(char *key);
int EXPORT addon_adjust_user_wealth(int usrnum,long amount);
void call_addon_menu_hooks(void);
int call_addon_command_hooks(void);
void call_addon_ini_hooks(void);
int call_addon_desc_hooks(int target,int usrnum);

/* LJNFIND (seg31, data seg74) */

long EXPORT
find_action_target(
long room,
long map,
char *name,
int *type,
int *extra,
int *count,
unsigned flags);

long EXPORT find_any_action_target(long room,long map,char *name,int *type);

struct item * EXPORT
find_item_in_inventory(
int usrnum,
char *name,
int *charges,
int *words,
char *slot,
int *count,
unsigned flags);

struct item * EXPORT
find_item_in_room(
long room,
long map,
char *name,
char *hidden,
int *charges,
char *revealed,
int *count);

struct spell * EXPORT
find_spell_in_spellbook(
int usrnum,
char *name,
int *words,
char partial,
int *count);

/* LJNFORGT (seg31, data seg75) */
int EXPORT cmd_forget(int usrnum);
void EXPORT clear_forget_list(int usrnum);
char EXPORT is_user_forgotten(int usrnum,int other);

/* LJNLOG (seg32, data seg76) */
void load_mud_ini(void);
char *get_ini_value(char *key);
void edit_mud_ini(void);

/* LJNLOG2 (seg32, data seg77) */
void open_mmlog(void);
void close_mmlog(void);
void EXPORT MMLog(char *fmt,...);
void EXPORT ErrorLog(char *fmt,...);

/* LJNSPDAT (seg32, data seg78) */
void EXPORT free_spell_data(struct spell **spellp);
struct spell * EXPORT alloc_get_spell_data(int spellnum);

/* LJNROOMC (seg33, data seg79) */
void EXPORT room_cast_on_user(int usrnum,USHORT spellnum);
void EXPORT room_cast_on_monster(long monid,USHORT spellnum);

/* LJNTOP (seg34, data seg80) */
void EXPORT update_edit(struct topentry *list);
void EXPORT generate_top_list(struct topentry *list);
int EXPORT remove_reroll(int usrnum);
int EXPORT update_top_list(int usrnum);
/*--- end of the shared functions -----------------------------------------*/

#endif /* MAJORMUD_H */
#else
#ifndef MAJORMUD_H
#define MAJORMUD_H

struct saunam;                     /* GCSP.H (client/server name block)    */

/*--- array sizes ---------------------------------------------------------*/

#define NSPELLCAST   10            /* spells cast on a character           */
#define NINVITEMS   100            /* inventory slots                      */
#define NKEYS        50            /* key slots                            */
#define NSPELLBOOK  100            /* spellbook slots                      */
#define NTRAIL       20            /* rooms a character remembers (track)  */
#define NWORN        20            /* worn-item slots                      */
#define NGROUP        5            /* other members of a group             */
#define NABILITY     30            /* character abilities                  */
#define NDIRS        10            /* directions: n s e w ne nw se sw u d  */
#define NROOMITEMS   17            /* visible items in a room              */
#define NHIDITEMS    15            /* hidden items in a room               */
#define NROOMMONS    15            /* active monsters in a room            */
#define NPLACED      10            /* placed items of a room               */
#define NCURRENCY     5            /* runic, platinum, gold, silver, copper */
#define NITEMABILS   20            /* abilities of an item                 */
#define NSHOPITEMS   20            /* item slots of a shop                 */
#define NRECABILS    10            /* ability slots of a spell/class/race  */
#define NMONITEMS    10            /* items a monster carries              */
#define NMONATTACKS   5            /* attack slots of a monster            */
#define NMONSPELLS    5            /* spell slots of a monster             */
#define NAMTRAIL     10            /* rooms an active monster remembers    */
#define NTOPLIST    100            /* entries of the top list              */
#define NACTTEXTS    11            /* message texts of a social action     */
#define TEXTSIZE   2000            /* text bytes of one WCCTEXT record     */

/*--- flag bits -----------------------------------------------------------*/

#define RF_PROTECTED  0x01         /* room.flags: protected room           */
#define RF_PATROL     0x02         /*   patrollable                        */
#define RF_OWNED      0x04         /*   owned room: owner can CREATE (inf) */
#define RF_SPECALIVE  0x08         /*   specific monster is alive          */
#define RF_CLEANUP    0x10         /*   delete items at cleanup            */
#define RF_ENTRYSPELL 0x20         /*   also cast roomspell on entering    */
#define RF_GANGHOUSE  0x40         /*   gang house                         */

#define GF_DISBANDED  0x01         /* gang.flags: disbanded                */
#define GF_DELETE     0x02         /*   delete at cleanup                  */
#define GF_HIDDEN     0x04         /*   hidden from the top gangs list     */
#define GF_OVERFLOW   0x08         /*   experience has overflowed          */

#define AT_SINGLE     0x01         /* action.targets: no target            */
#define AT_USER       0x02         /*   another user                       */
#define AT_MONSTER    0x04         /*   a monster                          */
#define AT_INVENTORY  0x08         /*   an inventory item                  */
#define AT_FLOOR      0x10         /*   an item on the floor               */
#define AT_KEEP       0x40         /*   not replaced by the database update */

#define AMF_CHARMED   0x01         /* actmon.flags: charmed                */
#define AMF_FOUGHT    0x02         /*   fought this round                  */
#define AMF_TARGETED  0x04         /*   counted as a target                */
#define AMF_DOWN      0x08         /*   knocked down                       */
#define AMF_ATKPEN    0x200        /*   attack penalty                     */

#define USF_TOPTEN    0x01         /* usrstate.flags: TOPTEN list paging   */
#define USF_GANGTOP   0x02         /*   gang TOPTEN list (unused in 1.11p) */
#define USF_GANGLIST  0x04         /*   gang member list paging            */
#define USF_REPORT    0x08         /*   reported-user list paging          */
#define USF_CHARMODE  0x10         /*   character-mode input (inf)         */
#define USF_INACTWARN 0x20         /*   inactivity warning given (inf)     */
#define USF_SYSOPLIST 0x40         /*   sysop user display in progress (inf) */

#define OWN_ROOM      0            /* itemown.owntype: lying in a room     */
#define OWN_USER      1            /*   carried by a player                */
#define OWN_MONSTER   2            /*   carried by an active monster       */
#define OWN_UNKNOWN   3            /*   "Unknown" (objtypes[]); never set  */

#define UPD_RACE      1            /* updrec.type: record that follows     */
#define UPD_CLASS     2
#define UPD_ROOM      3
#define UPD_SHOP      4
#define UPD_ITEM      5
#define UPD_SPELL     6
#define UPD_KNMON     7
#define UPD_MESSAGE   8
#define UPD_TEXT      9
#define UPD_ACTION   10

/***************************************************************************
 *   Named constants                                                       *
 ***************************************************************************/

/*
Names for the numbers the game stores in its records and passes around at
run time: the flag bits of the player record, the type codes of rooms,
exits, shops, items, monsters and spells (each one the index into the
name table in LJNTABLE.C that prints it), the ability numbers, the
user substates of the input handler, and the screen-control strings that
many files repeat.  A name stands for exactly the number or string it
replaces, so a file that switches from a bare number to the name should
compile to the same bytes (a long or
unsigned use may still need its suffix or cast).  Each value was checked
against the code that uses it and against the name table or data file it
comes from.
*/

/*--- player state and option bits ----------------------------------------*/

/*
The four flag words of the player record (struct player): status and
status2 hold the state of the moment (resting, blinded, held, ...),
settings and flags the options a player chooses with SET and notices
that wait for the next logon.  The *_FROMABILS masks are the bits that
come from abilities; update_dynamic_stats() clears them before it applies
the abilities again.  Bits not listed here are never touched by the DLL.
*/

/* player.status: state flags (ST_) */
#define ST_SUICIDE         0x0001  /* player.status: SUICIDE confirmed;    */
                                   /*   the character is deleted           */
#define ST_DRAGGING        0x0002  /*   dragging the player in dragging    */
#define ST_SNEAKING        0x0004  /*   sneaking                           */
#define ST_EXITING         0x0008  /*   leaving the game (X) after a wait  */
#define ST_SEARCHED        0x0010  /*   found hidden items in this room    */
                                   /*   (counted in room.searchers)        */
#define ST_HUNGUP          0x0020  /*   hung up while playing; punished    */
                                   /*   at the next logon                  */
#define ST_JUSTARRIVED     0x0040  /*   entered the room this round; a     */
                                   /*   sneaker is not seen or attacked    */
#define ST_CONFUSED        0x0080  /*   ability Confusion                  */
#define ST_MUTE            0x0100  /*   ability Mute: cannot speak         */
#define ST_TARGETGONE      0x0200  /*   player fought in autocombat has    */
                                   /*   left the room                      */
#define ST_RESTING         0x0400  /*   resting (REST)                     */
#define ST_PARALYSED       0x0800  /*   ability Paralyze                   */
#define ST_BLIND           0x1000  /*   ability Blind User                 */
#define ST_SEEHIDDEN       0x2000  /*   ability See Hidden                 */
#define ST_SPOTTED         0x8000  /*   seen or fought this round: hiding  */
                                   /*   and sneaking are harder            */
#define ST_FROMABILS       0x3980  /*   the bits set from abilities,       */
                                   /*   cleared before re-applying them    */

/* player.status2: more state flags (ST2_) */
#define ST2_NAMECHECK      0x0001  /* player.status2: name check of a new  */
                                   /*   character in progress              */
#define ST2_SLOWED         0x0002  /*   ability Slowness                   */
#define ST2_QUICKENED      0x0004  /*   ability Quickness                  */
#define ST2_ATTACKED       0x0008  /*   attacked this round (becomes       */
                                   /*   ST_SPOTTED at the next round)      */
#define ST2_AREATARGET     0x0010  /*   counted as a target of the area    */
                                   /*   spell being cast                   */
#define ST2_HELD           0x0020  /*   ability Hold person                */
#define ST2_STATRESET      0x0040  /*   stats reset on loading an old      */
                                   /*   record; not yet in the realm       */
#define ST2_AFRAID         0x0080  /*   ability Flee: too afraid to fight  */
#define ST2_MEDITATING     0x0100  /*   meditating (MEDITATE)              */
#define ST2_KNOCKEDDOWN    0x0200  /*   smashed to the ground (stunned)    */
#define ST2_EXPMARKED      0x2000  /*   set by SYSOP EXPERIENCE after a    */
                                   /*   restructure; never tested          */
#define ST2_FROMABILS      0x00A6  /*   the bits set from abilities,       */
                                   /*   cleared before re-applying them    */

/* player.settings: options and account state (PS_) */
#define PS_BLINDFOLLOW     0x0001  /* player.settings: follow mode Blind   */
#define PS_ATKINTERRUPT    0x0002  /*   attack interrupts on               */
#define PS_CANCAST         0x0004  /*   may still cast this round (set     */
                                   /*   each round, cleared by a cast)     */
#define PS_NORECEIVE       0x0008  /*   receiving items disabled           */
#define PS_EVILWARN        0x0010  /*   warn before an evil act            */
#define PS_NOTELEPATH      0x0020  /*   telepaths (whispers) not allowed   */
#define PS_EVILADDED       0x0040  /*   evil points were charged; never    */
                                   /*   tested (meaning inferred)          */
#define PS_OLDBLOCKENT     0x0080  /*   old place of the block-entrance    */
                                   /*   option, moved to PF_NOENTRYMSG     */
#define PS_BRIEFTALK       0x0100  /*   talking responses Brief            */
#define PS_NOACTIONS       0x0200  /*   social actions turned off          */
#define PS_KEEPEXP         0x0400  /*   keep some exp on death             */
#define PS_TECHNICAL       0x0800  /*   message style Technical            */
#define PS_VALIDATED       0x2000  /*   name checked; record may be saved  */
#define PS_NOTOPTEN        0x4000  /*   left out of TOPTEN (sysop)         */
#define PS_PAYING          0x8000  /*   account had the save key when      */
                                   /*   entering (paying account)          */

/* player.flags: options and pending notices (PF_) */
#define PF_NOENTRYMSG      0x0001  /* player.flags: block entrance message */
#define PF_NOGOSSIP        0x0002  /*   gossip off                         */
#define PF_NOAUCTION       0x0004  /*   auction off                        */
#define PF_GANGONLINE      0x0008  /*   view gang members: online only     */
#define PF_SPLITSCREEN     0x0010  /*   ANSI split-screen mode; never set  */
                                   /*   by the DLL (inferred)              */
#define PF_CLASSSTEALTH    0x0020  /*   stealth from Class Stealth         */
#define PF_RACESTEALTH     0x0040  /*   stealth from Race Stealth          */
#define PF_RACECHANGED     0x0080  /*   one-time race/class change used    */
#define PF_LIEUTENANT      0x0100  /*   gang lieutenant                    */
#define PF_PROMOTED        0x0200  /*   promoted while offline (notice)    */
#define PF_DEMOTED         0x0400  /*   demoted while offline (notice)     */
#define PF_HOUSECLOSED     0x0800  /*   gang house closed (notice)         */
#define PF_HOUSEITEMS      0x1000  /*   gang house items taken (notice)    */
#define PF_NEWEXP          0x2000  /*   experience is on the 1.11 system   */
#define PF_SOLDDEED        0x4000  /*   sold to a deed shop; may not buy   */
                                   /*   a deed again                       */

/*--- exit and spell flags ------------------------------------------------*/

/* room.exitpar1s of a Hidden exit: flags (EXF_) */
#define EXF_PASSABLE       0x0001  /* Hidden exit, exitpar1s: passable     */
#define EXF_NEEDSEARCH     0x0002  /*   must be found by searching         */
#define EXF_VISSEARCHED    0x0004  /*   found by a search, now visible;    */
                                   /*   hidden again by the background     */
#define EXF_VISBLOCKED     0x0008  /*   visible but blocked                */
#define EXF_BLOCKED1       0x0010  /*   "FLAG_BLOCKED_1"; BLOCKED_1..n are */
                                   /*   set together when the exit is      */
                                   /*   blocked again, n = |exitpar2s|     */
#define EXF_BLOCKED2       0x0020  /*   "FLAG_BLOCKED_2"                   */
#define EXF_BLOCKED3       0x0040  /*   "FLAG_BLOCKED_3"                   */
#define EXF_BLOCKED4       0x0080  /*   "FLAG_BLOCKED_4"                   */
#define EXF_BLOCKED5       0x0100  /*   "FLAG_BLOCKED_5"                   */
#define EXF_BLOCKED6       0x0200  /*   "FLAG_BLOCKED_6"                   */
#define EXF_BLOCKED7       0x0400  /*   "FLAG_BLOCKED_7"                   */
#define EXF_BLOCKED8       0x0800  /*   "FLAG_BLOCKED_8"                   */
#define EXF_BLOCKED9       0x1000  /*   "FLAG_BLOCKED_9"                   */
#define EXF_BLOCKED10      0x2000  /*   "FLAG_BLOCKED_10"                  */

/* spell.flags (SPF_) */
#define SPF_ALTMSG           0x01  /* spell.flags: alternate messaging     */

/*--- record type codes ---------------------------------------------------*/

/*
Type codes of the records.  Most groups number the entries of a name
table in LJNTABLE.C (named in each heading), and the comment quotes the
table's text, so the name matches what the sysop sees.  The exceptions
are said in the heading: ITEM_ follows the code, not itemtypes[], whose
stray "Shield" entry shifts every name from type 2 up (an original
defect the table bytes keep); MATK_, SRES_, MLV_ and SL_ have no table.
*/

/* directions: index of room.exits[] and dirnames[] (DIR_) */
#define DIR_NORTH               0  /* direction: north                     */
#define DIR_SOUTH               1  /*   south                              */
#define DIR_EAST                2  /*   east                               */
#define DIR_WEST                3  /*   west                               */
#define DIR_NE                  4  /*   northeast                          */
#define DIR_NW                  5  /*   northwest                          */
#define DIR_SE                  6  /*   southeast                          */
#define DIR_SW                  7  /*   southwest                          */
#define DIR_UP                  8  /*   up                                 */
#define DIR_DOWN                9  /*   down                               */
#define DIR_AUTOUSE            11  /* use_..._target() dir: Auto Use in    */
                                   /*   combat, not a direction            */

/* room.exittypes[]: exit types, exittypes[] (EXIT_) */
#define EXIT_NORMAL             0  /* exit type: "Normal"                  */
#define EXIT_SPELL              1  /*   "Spell"                            */
#define EXIT_KEY                2  /*   "Key" (PICKLOCK, BASH, OPEN)       */
#define EXIT_ITEM               3  /*   "Item"                             */
#define EXIT_TOLL               4  /*   "Toll"                             */
#define EXIT_ACTION             5  /*   "Action"                           */
#define EXIT_HIDDEN             6  /*   "Hidden" (EXF_ flags in par1)      */
#define EXIT_DOOR               7  /*   "Door" (BASH, OPEN)                */
#define EXIT_MAPCHANGE          8  /*   "Map Change"                       */
#define EXIT_TRAP               9  /*   "Trap"                             */
#define EXIT_TEXT              10  /*   "Text"                             */
#define EXIT_GATE              11  /*   "Gate"                             */
#define EXIT_REMOTE            12  /*   "Remote Action"                    */
#define EXIT_CLASS             13  /*   "Class"                            */
#define EXIT_RACE              14  /*   "Race"                             */
#define EXIT_LEVEL             15  /*   "Level"                            */
#define EXIT_TIMED             16  /*   "Timed"                            */
#define EXIT_TICKET            17  /*   "Ticket"                           */
#define EXIT_USERCOUNT         18  /*   "User Count"                       */
#define EXIT_BLOCKGUARD        19  /*   "Block Guard"                      */
#define EXIT_ALIGNMENT         20  /*   "Alignment"                        */
#define EXIT_DELAY             21  /*   "Delay"                            */
#define EXIT_CAST              22  /*   "Cast"                             */
#define EXIT_ABILITY           23  /*   "Ability"                          */
#define EXIT_SPELLTRAP         24  /*   "Spell Trap"                       */

/* room.type: room types, roomtypes[] (ROOM_) */
#define ROOM_NORMAL             0  /* room type: "Normal"                  */
#define ROOM_SHOP               1  /*   "Shop" (shopnum is the shop)       */
#define ROOM_ARENA              2  /*   "Arena"                            */
#define ROOM_LAIR               3  /*   "Lair" (monsters are generated)    */
#define ROOM_HOTEL              4  /*   "Hotel"                            */
#define ROOM_COLLISEUM          5  /*   "Colliseum" (sic)                  */
#define ROOM_JAIL               6  /*   "Jail"                             */
#define ROOM_LIBRARY            7  /*   "Library"                          */

/* room.ganghouse: gang houses, ganghouses[] (GH_) */
#define GH_NONE                 0  /* gang house: "None"                   */
#define GH_RED                  1  /*   "Red Gang House"                   */
#define GH_ORANGE               2  /*   "Orange Gang House"                */
#define GH_YELLOW               3  /*   "Yellow Gang House"                */
#define GH_GREEN                4  /*   "Green Gang House"                 */
#define GH_VIOLET               5  /*   "Violet Gang House"                */
#define GH_BLUE                 6  /*   "Blue Gang House"                  */
#define GH_BLACK                7  /*   "Black Gang House"                 */
#define GH_SILVER               8  /*   "Silver Gang House"                */
#define GH_GOLD                 9  /*   "Gold Gang House"                  */
#define GH_WHITE               10  /*   "White Gang House" (the last)      */

/* shop.type: shop types, shoptypes[] (SHOP_) */
#define SHOP_GENERAL            0  /* shop type: "General"                 */
#define SHOP_WEAPONS            1  /*   "Weapons"                          */
#define SHOP_ARMOUR             2  /*   "Armour"                           */
#define SHOP_ITEMS              3  /*   "Items"                            */
#define SHOP_SPELLS             4  /*   "Spells"                           */
#define SHOP_HOSPITAL           5  /*   "Hospital"                         */
#define SHOP_TAVERN             6  /*   "Tavern"                           */
#define SHOP_BANK               7  /*   "Bank" (DEPOSIT, WITHDRAW)         */
#define SHOP_TRAINING           8  /*   "Training" (TRAIN)                 */
#define SHOP_INN                9  /*   "Inn"                              */
#define SHOP_SPECIFIC          10  /*   "Specific"                         */
#define SHOP_GANG              11  /*   "Gang Shop" (STOCK, UNSTOCK)       */
#define SHOP_DEED              12  /*   "Deed Shop" (gang house deeds)     */

/* item.type: item types (ITEM_); itemtypes[] has a stray "Shield" */
#define ITEM_ARMOUR             0  /* item type: armour                    */
#define ITEM_WEAPON             1  /*   weapon                             */
#define ITEM_PROJECTILE         2  /*   projectile (thrown)                */
#define ITEM_SPECIAL            3  /*   special (statues etc., inferred)   */
#define ITEM_FOOD               4  /*   food (EAT)                         */
#define ITEM_DRINK              5  /*   drink (DRINK)                      */
#define ITEM_LIGHT              6  /*   light source (LIGHT)               */
#define ITEM_KEY                7  /*   key (kept in the key slots)        */
#define ITEM_CONTAINER          8  /*   container (OPEN)                   */
#define ITEM_SCROLL             9  /*   scroll (Link to Spell)             */
#define ITEM_GENERAL           10  /*   general (inferred)                 */

/* item.worn: wear locations, wornlocs[] (WORN_) */
#define WORN_NOWHERE            0  /* worn location: "Nowhere"             */
#define WORN_WORN               1  /*   "Worn"                             */
#define WORN_HEAD               2  /*   "Head"                             */
#define WORN_HANDS              3  /*   "Hands"                            */
#define WORN_FINGER             4  /*   "Finger" (first ring)              */
#define WORN_FEET               5  /*   "Feet"                             */
#define WORN_ARMS               6  /*   "Arms"                             */
#define WORN_BACK               7  /*   "Back"                             */
#define WORN_NECK               8  /*   "Neck"                             */
#define WORN_LEGS               9  /*   "Legs"                             */
#define WORN_WAIST             10  /*   "Waist"                            */
#define WORN_TORSO             11  /*   "Torso"                            */
#define WORN_OFFHAND           12  /*   "Off-Hand" (shield)                */
#define WORN_FINGER2           13  /*   "Finger" (second ring)             */
#define WORN_WRIST             14  /*   "Wrist" (first bracelet)           */
#define WORN_EARS              15  /*   "Ears"                             */
#define WORN_WORN2             16  /*   "Worn" (second)                    */
#define WORN_WRIST2            17  /*   "Wrist" (second bracelet)          */
#define WORN_EYES              18  /*   "Eyes"                             */
#define WORN_FACE              19  /*   "Face"                             */

/* item.wpntype: weapon types, weapontypes[] (WPN_) */
#define WPN_1HBLUNT             0  /* weapon type: "1-Handed Blunt"        */
#define WPN_2HBLUNT             1  /*   "2-Handed Blunt"                   */
#define WPN_1HSHARP             2  /*   "1-Handed Sharp"                   */
#define WPN_2HSHARP             3  /*   "2-Handed Sharp"                   */

/* item.armtype, class.armour: armour types, armourtypes[] (ARM_) */
#define ARM_NATURAL             0  /* armour type: "Natural"               */
#define ARM_ROBES               1  /*   "Robes"                            */
#define ARM_PADDED              2  /*   "Padded"                           */
#define ARM_SOFTLEATHER         3  /*   "Soft Leather"                     */
#define ARM_SOFTSTUDDED         4  /*   "Soft Studded Leather"             */
#define ARM_RIGIDLEATHER        5  /*   "Rigid Leather"                    */
#define ARM_RIGIDSTUDDED        6  /*   "Studded Rigid Leather"            */
#define ARM_CHAINMAIL           7  /*   "Chainmail"                        */
#define ARM_SCALEMAIL           8  /*   "Scalemail"                        */
#define ARM_PLATEMAIL           9  /*   "Platemail"                        */

/* class.weapon: weapons a class may use, weaponclasses[] (WCLS_) */
#define WCLS_1HBLUNT            0  /* class weapons: "1-handed Blunt"      */
#define WCLS_2HBLUNT            1  /*   "2-handed Blunt"                   */
#define WCLS_1HSHARP            2  /*   "1-handed Sharp"                   */
#define WCLS_2HSHARP            3  /*   "2-handed Sharp"                   */
#define WCLS_ANY1H              4  /*   "Any 1-handed"                     */
#define WCLS_ANY2H              5  /*   "Any 2-handed"                     */
#define WCLS_ANYSHARP           6  /*   "Any Sharp"                        */
#define WCLS_ANYBLUNT           7  /*   "Any Blunt"                        */
#define WCLS_ALL                8  /*   "All Weapons"                      */
#define WCLS_LIMITED            9  /*   "Limited"                          */

/* item.currency: currencies, currnames[] (CUR_) */
#define CUR_COPPER              0  /* currency: copper farthings           */
#define CUR_SILVER              1  /*   silver nobles                      */
#define CUR_GOLD                2  /*   gold crowns                        */
#define CUR_PLATINUM            3  /*   platinum pieces                    */
#define CUR_RUNIC               4  /*   the sysop-named fifth currency     */
#define CUR_UNDEFINED           5  /*   "Undefined" (currname1[] only)     */

/* monster.montype, actmon.montype: monster types, montypes[] (MTYPE_) */
#define MTYPE_LAIR              0  /* monster type: "Lair"                 */
#define MTYPE_WANDERER          1  /*   "Wanderer"                         */
#define MTYPE_NPC               2  /*   "NPC"                              */
#define MTYPE_LIVING            3  /*   "Living"                           */
#define MTYPE_RANDOM            4  /*   "Random"                           */
#define MTYPE_GUARD             5  /*   "Guard"                            */
#define MTYPE_GROUP1            6  /*   "Group 1"                          */
#define MTYPE_GROUP2            7  /*   "Group 2"                          */
#define MTYPE_GROUP3            8  /*   "Group 3"                          */
#define MTYPE_GROUP4            9  /*   "Group 4"                          */
#define MTYPE_GROUP5           10  /*   "Group 5"                          */
#define MTYPE_GROUP6           11  /*   "Group 6"                          */
#define MTYPE_GROUP7           12  /*   "Group 7"                          */
#define MTYPE_GROUP8           13  /*   "Group 8"                          */
#define MTYPE_GROUP9           14  /*   "Group 9"                          */
#define MTYPE_GROUP10          15  /*   "Group 10"                         */
#define MTYPE_GROUP11          16  /*   "Group 11"                         */
#define MTYPE_GROUP12          17  /*   "Group 12"                         */
#define MTYPE_GROUP13          18  /*   "Group 13"                         */
#define MTYPE_GROUP14          19  /*   "Group 14"                         */
#define MTYPE_GROUP15          20  /*   "Group 15"                         */
#define MTYPE_GROUP16          21  /*   "Group 16"                         */
#define MTYPE_GROUP17          22  /*   "Group 17"                         */
#define MTYPE_GROUP18          23  /*   "Group 18"                         */
#define MTYPE_GROUP19          24  /*   "Group 19"                         */
#define MTYPE_GROUP20          25  /*   "Group 20"                         */
#define MTYPE_GROUP21          26  /*   "Group 21"                         */
#define MTYPE_GROUP22          27  /*   "Group 22"                         */
#define MTYPE_GROUP23          28  /*   "Group 23"                         */
#define MTYPE_GROUP24          29  /*   "Group 24"                         */
#define MTYPE_GROUP25          30  /*   "Group 25"                         */
#define MTYPE_GROUP26          31  /*   "Group 26"                         */
#define MTYPE_GROUP27          32  /*   "Group 27"                         */
#define MTYPE_GROUP28          33  /*   "Group 28"                         */
#define MTYPE_GROUP29          34  /*   "Group 29"                         */
#define MTYPE_GROUP30          35  /*   "Group 30"                         */
#define MTYPE_ARENA            36  /*   "Arena"                            */
#define MTYPE_ANGEL            37  /*   "Angel"                            */
#define MTYPE_QUEST            38  /*   "Quest"                            */

/* monster.alignment, actmon.alignment: alignments[] (ALIGN_) */
#define ALIGN_GOOD              0  /* alignment: "Good"                    */
#define ALIGN_EVIL              1  /*   "Evil"                             */
#define ALIGN_CHAOTICEVIL       2  /*   "Chaotic Evil"                     */
#define ALIGN_NEUTRAL           3  /*   "Neutral"                          */
#define ALIGN_LAWFULGOOD        4  /*   "Lawful Good"                      */
#define ALIGN_NEUTRALEVIL       5  /*   "Neutral Evil"                     */
#define ALIGN_LAWFULEVIL        6  /*   "Lawful Evil"                      */

/* monster.grouprole, actmon.grouprole: followtypes[] (FOLLOW_) */
#define FOLLOW_SOLO             0  /* group role: "Solo"                   */
#define FOLLOW_LEADER           1  /*   "Leader" (others follow it)        */
#define FOLLOW_FOLLOWER         2  /*   "Follower" (follows a leader)      */
#define FOLLOW_STATIONARY       3  /*   "Stationary" (never moves)         */

/* monster.gender: pronouns[] (GENDER_) */
#define GENDER_IT               0  /* monster gender: "It"                 */
#define GENDER_HE               1  /*   "He"                               */
#define GENDER_SHE              2  /*   "She"                              */

/* monster.atktypes[]: attack types (MATK_) */
#define MATK_NONE               0  /* monster attack: unused slot          */
#define MATK_NORMAL             1  /*   normal (weapon) attack             */
#define MATK_SPELL              2  /*   casts a spell                      */
#define MATK_ROB                3  /*   robs the player                    */

/* spell.type: spell types, spelltypes[] (SPT_) */
#define SPT_AUTOCOMBAT          0  /* spell type: "Auto-Combat"            */
#define SPT_POISON              1  /*   "Poison"                           */
#define SPT_CHANGEME            2  /*   "Change me" (sic, placeholder)     */
#define SPT_GENERAL             3  /*   "General"                          */

/* spell.target: spell targets, spelltargets[] (TGT_) */
#define TGT_SINGLE              0  /* spell target: "Single"               */
#define TGT_SELF                1  /*   "Self"                             */
#define TGT_SELFORSINGLE        2  /*   "Self or Single"                   */
#define TGT_DIVAREA             3  /*   "Divided Area Not You"             */
#define TGT_MONSTER             4  /*   "Monster"                          */
#define TGT_DIVAREAINCL         5  /*   "Divided Area Incl. You"           */
#define TGT_ANY                 6  /*   "Any"                              */
#define TGT_ITEM                7  /*   "Item"                             */
#define TGT_MONORSINGLE         8  /*   "Monster or Single"                */
#define TGT_DIVATTACK           9  /*   "Divided Attack Area"              */
#define TGT_DIVPARTY           10  /*   "Divided Party Area"               */
#define TGT_FULLAREA           11  /*   "Full Area"                        */
#define TGT_FULLATTACK         12  /*   "Full Attack Area"                 */
#define TGT_FULLPARTY          13  /*   "Full Party Area"                  */

/* spell.magery, class.magery: magerytypes[] (MAGERY_) */
#define MAGERY_NONE             0  /* magery: "None"                       */
#define MAGERY_MAGE             1  /*   "Mage"                             */
#define MAGERY_PRIEST           2  /*   "Priest"                           */
#define MAGERY_DRUID            3  /*   "Druid"                            */
#define MAGERY_BARD             4  /*   "Bard"                             */
#define MAGERY_KAI              5  /*   "Kai" (powers, kai not mana)       */

/* spell.element: attack elements, resisttypes[] (ELEM_) */
#define ELEM_COLD               0  /* spell element: "Cold"                */
#define ELEM_HOT                1  /*   "Hot"                              */
#define ELEM_STONE              2  /*   "Stone"                            */
#define ELEM_LIGHTNING          3  /*   "Lightening" (sic)                 */
#define ELEM_NORMAL             4  /*   "Normal"                           */
#define ELEM_WATER              5  /*   "Water"                            */
#define ELEM_POISON             6  /*   "Poison"                           */

/* spell.resstat: stat that resists, statnames[] (RSTAT_) */
#define RSTAT_MR                0  /* resist stat: "Magic Resistance"      */
#define RSTAT_STR               1  /*   "Strength"                         */
#define RSTAT_AGI               2  /*   "Agility"                          */
#define RSTAT_HEA               3  /*   "Health"                           */
#define RSTAT_INT               4  /*   "Intellect"                        */
#define RSTAT_WIS               5  /*   "Wisdom"                           */
#define RSTAT_CHA               6  /*   "Charm"                            */

/* spell.resmode: when magic resistance is rolled (SRES_) */
#define SRES_NEVER              0  /* resist mode: never                   */
#define SRES_ANTIMAG            1  /*   only if the target has Anti Magic  */
#define SRES_ALWAYS             2  /*   always                             */

/* player.msglevel: message levels (MLV_) */
#define MLV_HIGH                0  /* message level: "High"                */
#define MLV_MEDIUM             10  /*   "Medium"                           */
#define MLV_LOW                20  /*   "Low"                              */

/* player.statline: status line modes (SL_) */
#define SL_OFF                  0  /* status line: "Off"                   */
#define SL_ON                   1  /*   "On"                               */
#define SL_FULL                 2  /*   "Full"                             */

/* materials[]: item materials (MAT_); unused table */
#define MAT_IRON                0  /* material: "Iron" (no field known)    */
#define MAT_STEEL               1  /*   "Steel"                            */
#define MAT_BRONZE              2  /*   "Bronze"                           */
#define MAT_SILVER              3  /*   "Silver"                           */
#define MAT_GOLD                4  /*   "Gold"                             */
#define MAT_PLATINUM            5  /*   "Platinum"                         */
#define MAT_COTTON              6  /*   "Cotton"                           */

/*--- ability numbers -----------------------------------------------------*/

/*
Ability numbers.  Characters (player.abils[]), items (item.abilities[]),
spells, classes, races and known monsters (abilities[]) carry ability
slots: an ability number with a value beside it (abilvals[]).  The number
picks what the slot does, the value says how much (or which spell, room,
item or text block it refers to).  The names are the module's own: the
number is the index into abilnames[] (LJNABIL, seg45:0000), and each
comment below quotes that table's text exactly.  get_user_ability_value()
and its relatives (LJNABIL) total a number over everything a character or
monster carries; the spell, combat and item code test the numbers directly.
*/
/* ability numbers: index into abilnames[], text quoted */
#define ABL_NONE                0  /* "No ability"                         */
#define ABL_DAMAGENOARMOUR      1  /* "Inflict Damage Ignoring Armour"     */
#define ABL_DEFENCE             2  /* "Alter Defence Value"                */
#define ABL_COLDDEFENCE         3  /* "Alter Cold Attack Damage (Defence)" */
#define ABL_DAMAGE              4  /* "Alter Damage (Attacking)"           */
#define ABL_HOTDEFENCE          5  /* "Alter Hot Attack Damage (Defence)"  */
#define ABL_ENSLAVE             6  /* "Enslave Creature"                   */
#define ABL_DAMAGERESIST        7  /* "Alter Damage Resistance Value"      */
#define ABL_STEALHP             8  /* "Steal Hit Points"                   */
#define ABL_SHADOWSTEALTH       9  /* "Shadow Stealth"                     */
#define ABL_SHIELD             10  /* "Protective Shield"                  */
#define ABL_ENERGY             11  /* "Alter Energy Level"                 */
#define ABL_SUMMON             12  /* "Summon Creature"                    */
#define ABL_USERLIGHT          13  /* "Alter User Light"                   */
#define ABL_ROOMLIGHT          14  /* "Alter Room Light"                   */
#define ABL_HUNGER             15  /* "Alter Hunger"                       */
#define ABL_THIRST             16  /* "Alter Thirst"                       */
#define ABL_DAMAGEARMOUR       17  /* "Inflict Damage on Armour"           */
#define ABL_HEAL               18  /* "Heal"                               */
#define ABL_POISON             19  /* "Poison"                             */
#define ABL_CUREPOISON         20  /* "Cure Poison"                        */
#define ABL_POISONIMMUNE       21  /* "Poison Immunity"                    */
#define ABL_AVBLESS            22  /* "Alter AV (Bless)"                   */
#define ABL_KILLDEAD           23  /* "Kill Dead"                          */
#define ABL_DEFVSEVIL          24  /* "Alter defence against Evil"         */
#define ABL_DEFVSGOOD          25  /* "Alter defence against Good"         */
#define ABL_DETECTMAGIC        26  /* "Detect Magic"                       */
#define ABL_STEALTH            27  /* "Stealth"                            */
#define ABL_MAGICAL            28  /* "Magical"                            */
#define ABL_PUNCH              29  /* "Punch"                              */
#define ABL_KICK               30  /* "Kick"                               */
#define ABL_BASH               31  /* "Bash"                               */
#define ABL_SMASH              32  /* "Smash"                              */
#define ABL_KILLBLOW           33  /* "Killblow"                           */
#define ABL_DODGE              34  /* "Dodge"                              */
#define ABL_JUMPKICK           35  /* "Jumpkick"                           */
#define ABL_MAGICRESIST        36  /* "Magic Resistance"                   */
#define ABL_PICKLOCKS          37  /* "Picklocks"                          */
#define ABL_TRACKING           38  /* "Tracking"                           */
#define ABL_THIEVERY           39  /* "Thievery"                           */
#define ABL_FINDTRAPS          40  /* "Find Traps"                         */
#define ABL_DISARMTRAPS        41  /* "Disarm Traps"                       */
#define ABL_LINKSPELL          42  /* "Link to Spell"                      */
#define ABL_ONETIMECAST        43  /* "One Time Cast"                      */
#define ABL_INTELLECT          44  /* "Alter Intellect"                    */
#define ABL_WISDOM             45  /* "Alter Wisdom"                       */
#define ABL_STRENGTH           46  /* "Alter Strength"                     */
#define ABL_HEALTH             47  /* "Alter Health"                       */
#define ABL_AGILITY            48  /* "Alter Agility"                      */
#define ABL_CHARM              49  /* "Alter Charm"                        */
#define ABL_QUEST              50  /* "Quest"                              */
#define ABL_ANTIMAGIC          51  /* "Anti Magic"                         */
#define ABL_EVILINCOMBAT       52  /* "Evil in Combat"                     */
#define ABL_BLINDINGLIGHT      53  /* "Blinding Light"                     */
#define ABL_GENLIGHT           54  /* "Alter General Light"                */
#define ABL_GENLIGHTTIME       55  /* "Alter General Light Duration"       */
#define ABL_RECHARGE           56  /* "Recharge Item"                      */
#define ABL_SEEHIDDEN          57  /* "See Hidden"                         */
#define ABL_CRITICAL           58  /* "Alter Critical Hit Chance"          */
#define ABL_CLASSITEM          59  /* "Class Item Inclusion"               */
#define ABL_FLEE               60  /* "Flee"                               */
#define ABL_AFFECTEXIT         61  /* "Affect Exit"                        */
#define ABL_EVILCHANCE         62  /* "Alter Evil Chance"                  */
#define ABL_EXPERIENCE         63  /* "Alter Experience"                   */
#define ABL_ADDCP              64  /* "Add CP"                             */
#define ABL_RESISTSTONE        65  /* "Resist Stone"                       */
#define ABL_RESISTLIGHTNING    66  /* "Resist Lightning"                   */
#define ABL_QUICKNESS          67  /* "Quickness"                          */
#define ABL_SLOWNESS           68  /* "Slowness"                           */
#define ABL_MANA               69  /* "Mana"                               */
#define ABL_SPELLCASTING       70  /* "Spellcasting"                       */
#define ABL_CONFUSION          71  /* "Confusion"                          */
#define ABL_DAMAGESHIELD       72  /* "Damaging shield"                    */
#define ABL_DISPELMAGIC        73  /* "Dispell magic"                      */
#define ABL_HOLDPERSON         74  /* "Hold person"                        */
#define ABL_PARALYZE           75  /* "Paralyze"                           */
#define ABL_MUTE               76  /* "Mute"                               */
#define ABL_PERCEPTION         77  /* "Perception"                         */
#define ABL_ANIMAL             78  /* "Animal"                             */
#define ABL_MAGEBIND           79  /* "Magebind"                           */
#define ABL_AFFECTSANIMAL      80  /* "Affects Animal"                     */
#define ABL_FREEDOM            81  /* "Freedom"                            */
#define ABL_CURSED             82  /* "Cursed"                             */
#define ABL_MAJORCURSE         83  /* "Major Curse"                        */
#define ABL_REMOVECURSE        84  /* "Remove Curse"                       */
#define ABL_SHATTER            85  /* "Shatter"                            */
#define ABL_QUALITY            86  /* "Quality"                            */
#define ABL_ENERGYUSE          87  /* "Alter Energy Usage"                 */
#define ABL_ALTERHP            88  /* "Alter HP"                           */
#define ABL_PUNCHAV            89  /* "Alter Punch AV"                     */
#define ABL_KICKAV             90  /* "Alter Kick AV"                      */
#define ABL_JUMPKICKAV         91  /* "Alter Jumpkick AV"                  */
#define ABL_PUNCHDMG           92  /* "Alter Punch DMG"                    */
#define ABL_KICKDMG            93  /* "Alter Kick DMG"                     */
#define ABL_JUMPKICKDMG        94  /* "Alter Jumpkick DMG"                 */
#define ABL_SLAY               95  /* "Slay"                               */
#define ABL_ENCUMBRANCE        96  /* "Alter Encumbrance"                  */
#define ABL_GOOD               97  /* "Good Aligned"                       */
#define ABL_EVIL               98  /* "Evil Aligned"                       */
#define ABL_DRPERCENT          99  /* "Alter DR by percent"                */
#define ABL_LOYALITEM         100  /* "Loyal Item"                         */
#define ABL_CONFUSEMSG        101  /* "Confuse Message"                    */
#define ABL_RACESTEALTH       102  /* "Race Stealth"                       */
#define ABL_CLASSSTEALTH      103  /* "Class Stealth"                      */
#define ABL_DEFENCEMOD        104  /* "Defence Modifier"                   */
#define ABL_AVCURSE           105  /* "Alter AV (Curse)"                   */
#define ABL_AVTHIRD           106  /* "3rd Alter Attack Value"             */
#define ABL_BLINDUSER         107  /* "Blind User"                         */
#define ABL_AFFECTSLIVING     108  /* "Affects Living"                     */
#define ABL_NONLIVING         109  /* "Non Living"                         */
#define ABL_NOTGOOD           110  /* "Not Good Aligned"                   */
#define ABL_NOTEVIL           111  /* "Not Evil Aligned"                   */
#define ABL_NEUTRAL           112  /* "Neutral Aligned"                    */
#define ABL_NOTNEUTRAL        113  /* "Not Neutral Aligned"                */
#define ABL_AUTOUSE           114  /* "Auto Use Abilities"                 */
#define ABL_DESCMSG           115  /* "Descriptive Message"                */
#define ABL_BACKSTABAV        116  /* "Alter Backstab Attack Value"        */
#define ABL_BACKSTABMIN       117  /* "Alter Backstab Min. Damage"         */
#define ABL_BACKSTABMAX       118  /* "Alter Backstab Max. Damage"         */
#define ABL_DELCLEANUP        119  /* "Delete at cleanup"                  */
#define ABL_STARTMSG          120  /* "Starting Message"                   */
#define ABL_RECHARGECLEANUP   121  /* "Recharge at cleanup"                */
#define ABL_REMOVESPELL       122  /* "Remove spell"                       */
#define ABL_HEALRATE          123  /* "Alter healing rate"                 */
#define ABL_NEGATE            124  /* "Negate ability"                     */
#define ABL_QUEST1            125  /* "Quest type one"                     */
#define ABL_QUEST2            126  /* "Quest type two"                     */
#define ABL_QUEST3            127  /* "Quest type three"                   */
#define ABL_QUEST4            128  /* "Quest type four"                    */
#define ABL_QUEST5            129  /* "Quest type five"                    */
#define ABL_QUEST6            130  /* "Quest type six"                     */
#define ABL_QUEST7            131  /* "Quest type seven"                   */
#define ABL_QUEST8            132  /* "Quest type eight"                   */
#define ABL_QUEST9            133  /* "Quest type nine"                    */
#define ABL_QUEST10           134  /* "Quest type ten"                     */
#define ABL_MINLEVEL          135  /* "Minimum level allowed"              */
#define ABL_MAXLEVEL          136  /* "Maximum level allowed"              */
#define ABL_SHOCKMSG          137  /* "Shockshield Message"                */
#define ABL_VISIBLEPLACED     138  /* "Visible Placed Item"                */
#define ABL_SPELLIMMUNE       139  /* "Spell Immunity"                     */
#define ABL_TELEPORTROOM      140  /* "Teleport Room"                      */
#define ABL_TELEPORTMAP       141  /* "Teleport Map"                       */
#define ABL_HITMAGICAL        142  /* "Hit Magical"                        */
#define ABL_CLEARITEM         143  /* "Clear Item"                         */
#define ABL_NONMAGICAL        144  /* "Non Magical Spell"                  */
#define ABL_MANARATE          145  /* "Alter Mana Regeneration"            */
#define ABL_GUARDED           146  /* "Guarded by Monster"                 */
#define ABL_RESISTWATER       147  /* "Resist Water"                       */
#define ABL_TEXTBLOCK         148  /* "Trigger Text Block"                 */
#define ABL_DELINVCLEANUP     149  /* "Delete from inventory at cleanup"   */
#define ABL_HEALMANA          150  /* "Heal Mana"                          */
#define ABL_ENDCAST           151  /* "Cast on ending"                     */
#define ABL_RUNE              152  /* "Rune"                               */
#define ABL_TERMSPELL         153  /* "Terminate Spell"                    */
#define ABL_KEEPVISIBLE       154  /* "Remain Visible at cleanup"          */
#define ABL_DEATHTEXT         155  /* "Death text block"                   */
#define ABL_QUESTITEM         156  /* "Quest item"                         */
#define ABL_SCATTER           157  /* "Scatter items"                      */
#define ABL_REQTOHIT          158  /* "Required to hit"                    */
#define ABL_KAIBIND           159  /* "Kai Bind"                           */
#define ABL_GIVESPELL         160  /* "Give Spell (temporarily)"           */
#define ABL_OPENDOOR          161  /* "Open Door"                          */
#define ABL_LORE              162  /* "Lore"                               */
#define ABL_COMPONENT         163  /* "Spell Component"                    */
#define ABL_ENDCASTCHANCE     164  /* "Cast on ending chance"              */
#define ABL_SPELLDAMAGE       165  /* "Alter spell damage"                 */
#define ABL_SPELLDURATION     166  /* "Alter spell duration"               */
#define ABL_UNEQUIP           167  /* "Unequip item"                       */
#define ABL_EQUIP             168  /* "Equip item"                         */
#define ABL_CANNOTWEAR        169  /* "Cannot wear location"               */
#define ABL_SLEEP             170  /* "Put to sleep"                       */
#define ABL_INVISIBLE         171  /* "Invisibility"                       */
#define ABL_SEEINVISIBLE      172  /* "See Invisible"                      */
#define ABL_SCRY              173  /* "Scry"                               */
#define ABL_STEALMANA         174  /* "Steal Mana"                         */
#define ABL_STEALHPTOMANA     175  /* "Steal HP to Mana"                   */
#define ABL_STEALMANATOHP     176  /* "Steal Mana to HP"                   */
#define ABL_SPELLCOLOURS      177  /* "Spell Colours"                      */
#define ABL_SHADOWFORM        178  /* "Shadowform"                         */
#define ABL_FINDTRAPSVAL      179  /* "Find traps value"                   */
#define ABL_PICKLOCKSVAL      180  /* "Picklocks value"                    */
#define ABL_GANGDEED          181  /* "Gang House Deed"                    */
#define ABL_GANGTAX           182  /* "Gang House Tax"                     */
#define ABL_GANGITEM          183  /* "Gang House Item"                    */
#define ABL_GANGSHOPITEM      184  /* "Gang Shop Item (controller)"        */
#define ABL_NOATTACKITEM      185  /* "Do not Attack if Item Nmbr"         */
#define ABL_PERFECTSTEALTH    186  /* "Perfect Stealth"                    */
#define ABL_MEDITATE          187  /* "Meditate"                           */

/*--- run-time codes ------------------------------------------------------*/

/*
Run-time codes.  These are the numbers the module keeps per channel while a
user is on line: the substate that tells ljngame_sttrou() which question the
user is answering (usrptr->substt), the activity codes of the developer
status line (update_sysop_status()), the codes held in uflags[] and
ustate[], and the selector arguments of tell_game() and tell_room().  The
last groups name the screen-control strings that many files repeat.
*/

/* user substates: usrptr->substt (struct user, MAJORBBS.H) */
#define SUBST_START         0      /* first call after selecting MajorMUD  */
#define SUBST_PLAY_ALT      1      /* handled as SUBST_PLAYING; nothing in */
                                   /*   1.11p sets it (purpose unknown)    */
#define SUBST_SYSOP_MENU    11     /* sysop menu ([MAJORMUD Sysop] prompt) */
#define SUBST_UPDATE_FILE   12     /* sysop: name of the update file?      */
#define SUBST_UPDATING      13     /* database update running (polling)    */
#define SUBST_CLEARING      14     /* clearing evil points or profiles, X  */
#define SUBST_REINDEXING    15     /* reindexing limited items, X stops    */
#define SUBST_XREF_USERS    16     /* checking for deleted users, X stops  */
#define SUBST_XREF_DELETE   17     /* "Delete this user?" (Y = delete)     */
#define SUBST_XREF_STRIP    18     /* "Remove ALL limited items from this  */
                                   /*   user?" (Y = remove)                */
#define SUBST_XREF_ITEMS    19     /* checking users with limited items    */
#define SUBST_VALIDATING    20     /* new name being checked (polling)     */
#define SUBST_NEW_NAME      21     /* name refused: new name, or X to exit */
#define SUBST_PURGE_MINUTES 22     /* sysop: new defunct minutes limit     */
#define SUBST_PURGE_DAYS    23     /* sysop: new days-not-played limit     */
#define SUBST_PURGE_EXP     24     /* sysop: new experience limit          */
#define SUBST_ADDON_NUMBER  25     /* sysop: add code for which add-on?    */
#define SUBST_ADDON_CODE    26     /* sysop: enter the add-on code given   */
#define SUBST_NEW_RACE      51     /* new character: choose a race         */
#define SUBST_NEW_CLASS     52     /* new character: choose a class        */
#define SUBST_NEW_CHAR      54     /* new character: show the race list;   */
                                   /*   nothing in 1.11p sets it           */
#define SUBST_MAIN_MENU     56     /* main menu ([MAJORMUD] prompt)        */
#define SUBST_HELP          57     /* main menu: "Enter Help Topic"        */
#define SUBST_NEW_LAWFUL    58     /* new character: "Do you want to be    */
                                   /*   Lawful?" (Y/N)                     */
#define SUBST_VACATION      59     /* vacation menu                        */
#define SUBST_CLIENT_INFO   60     /* developer mode: awaits the reply to  */
                                   /*   MUDCHARINFO, then SUBST_ENTER      */
#define SUBST_ENTER         61     /* entering: set the channel up, show   */
                                   /*   the main menu (passed through)     */
#define SUBST_CHG_READHELP  70     /* race change: read the help files?    */
#define SUBST_CHG_TIMELIMIT 71     /* race change: short time to undo?     */
#define SUBST_CHG_NOSYSOP   72     /* race change: sysop cannot undo it?   */
#define SUBST_CHG_RACE      73     /* race change: choose the new race     */
#define SUBST_CHG_CLASS     74     /* race change: choose the new class    */
#define SUBST_PLAYING       130    /* in the realm: input is a command;    */
                                   /*   every value from here up is in it  */
#define SUBST_LISTING       131    /* TOPTEN or gang list paging, key ends */
#define SUBST_SUICIDE_OLDPW 132    /* SET SUICIDE: current password        */
#define SUBST_SUICIDE_NEWPW 133    /* SET SUICIDE: new suicide password    */
#define SUBST_SUICIDE       134    /* SUICIDE: enter the suicide password  */
#define SUBST_USER_REPORT   135    /* sysop user report paging, key stops  */
#define SUBST_DISBAND       136    /* "Are you sure you want to disband?"  */

/* update_sysop_status() codes: what the channel is running */
#define UST_STARTUP    0           /* loading and generating buffers       */
#define UST_MIDNIGHT   1           /* midnight cleanup (ljngame_mcurou)    */
#define UST_COMMAND    2           /* executing a game command             */
#define UST_AUTOPLAY   3           /* generating autoplay input            */
#define UST_ENERGY     4           /* background: energy cycle             */
#define UST_SLOW       5           /* background: slow cycle               */
#define UST_MEDIUM     6           /* background: medium cycle             */
#define UST_FAST       7           /* background: fast cycle               */
#define UST_OTHER      8           /* background: other cycle              */
#define UST_MONCREATE  9           /* background: monster creation         */
#define UST_SAVEBUFS   10          /* background: saving buffers           */
#define UST_IDLE       11          /* done: back to the kernel             */
#define UST_RESTOCK    12          /* restocking shops                     */
#define UST_POLLING    13          /* in-game polling routine              */
                                   /*   (ljngame_user_polling_routine)     */
#define UST_VALIDATE   14          /* new name being checked (polling)     */
#define UST_LOGON      15          /* user logon (ljngame_lonrou)          */
#define UST_LOGOFF     16          /* user logoff (ljngame_lofrou)         */
#define UST_AUTOUPDATE 17          /* automatic database update polling    */
#define UST_UPDATE     18          /* database update polling              */
#define UST_INPUT      19          /* input handler (ljngame_sttrou)       */

/* uflags[].debug: sysop debug level (SYSOP DEBUG) */
#define DBG_OFF     0              /* "off"                                */
#define DBG_ON      1              /* "on"                                 */
#define DBG_PARTIAL 2              /* "partial"                            */
#define DBG_BUFFERS 3              /* "buffers": buffer statistics (inf)   */

/* uflags[].ingame: progress of a C/S client (ISGCSU) channel */
#define UIG_OUTSIDE 0              /* not entered, or has left             */
#define UIG_MODULE  1              /* in the module, not the realm (inf)   */
#define UIG_REALM   2              /* in the realm (agent_enter_realm)     */

/* uflags[].listslot: user list rank (0 up), or one of these */
#define ULS_NOTPLAYING (-1)        /* not in the game                      */
#define ULS_UNRANKED   (-2)        /* in the game, not yet ranked          */

/* ustate[].escstate: escape sequence parser (handle_char_input) */
#define ESS_NONE 0                 /* no escape sequence in progress       */
#define ESS_ESC  1                 /* ESC received                         */
#define ESS_CSI  2                 /* ESC [ received, final letter next    */

/*
Command codes (CMD_).  parse_command() (LJNPARSE) turns the first word of
a game command into one of these numbers; handle_commands() (LJNCMDS,
the switch at 4:0158) runs the command for it, and most cmd_...()
functions get the number as their cmd argument.  Letters are compared
without regard to case.  A part in brackets may be typed in full, in
part or not at all: "AT", "ATTA" and "ATTACK" all give CMD_ATTACK.  "..."
means the parser stops reading there and accepts any text after it
("'hello" is a broadcast).  Codes 0-9 are also the DIR_ numbers.  "No
case in handle_commands" means the word is recognised, but
handle_commands() has no case for it and returns 0.  The table was
recovered by running the original parse_command() (seg5:0000) on every
possible word (re/experiments/ljnparse_cmds/).
*/
/* command codes: parse_command() result (CMD_) */
#define CMD_NORTH           0      /* N, NORTH: cmd_move()                 */
#define CMD_SOUTH           1      /* S, SOUTH: cmd_move()                 */
#define CMD_EAST            2      /* E, EAS[T]: cmd_move()                */
#define CMD_WEST            3      /* W, WEST: cmd_move()                  */
#define CMD_NE              4      /* NE, NORTHE[AST]: cmd_move()          */
#define CMD_NW              5      /* NW, NORTHW[EST]: cmd_move()          */
#define CMD_SE              6      /* SE, SOUTHE[AST]: cmd_move()          */
#define CMD_SW              7      /* SW, SOUTHW[EST]: cmd_move()          */
#define CMD_UP              8      /* U[P]: cmd_move()                     */
#define CMD_DOWN            9      /* D, DOW[N]: cmd_move()                */
#define CMD_NONE            10     /* no command matched                   */
#define CMD_ATTACK          11     /* A, AT[TACK], AU: cmd_attack()        */
#define CMD_HELP            12     /* ?, HEL[P]: help_text()               */
#define CMD_SAVE            13     /* SA[VE]: refused, with a message      */
#define CMD_LOOK            14     /* L[OOK]: cmd_look()                   */
#define CMD_SOUND           15     /* SOUN[D]: no case in handle_commands  */
#define CMD_MAP             16     /* MA[P]: cmd_map()                     */
#define CMD_STATUS          17     /* ST[ATUS]: show_status()              */
#define CMD_HEALTH          18     /* HE[ALTH]: show_health()              */
#define CMD_INVENTORY       19     /* I, INVE[NTORY]:                      */
                                   /*   display_inventory_items()          */
#define CMD_SPELLS          20     /* SP[ELLS]: display_users_spells()     */
#define CMD_LIGHT           21     /* LIG[HT]: cmd_light()                 */
#define CMD_USE             22     /* US[E]: cmd_use()                     */
#define CMD_KEYS            23     /* KE[YS]: display_users_keys()         */
#define CMD_EAT             24     /* EAT: cmd_eat()                       */
#define CMD_DRINK           25     /* DRI[NK]: cmd_drink()                 */
#define CMD_GET             26     /* G[ET]: cmd_get()                     */
#define CMD_DROP            27     /* DRO[P]: cmd_drop()                   */
#define CMD_TRACK           28     /* TRAC[K]: cmd_track()                 */
#define CMD_TAME            29     /* TAM[E]: cmd_tame()                   */
#define CMD_MESMERIZE       30     /* ME[SMERIZE]: cmd_mesmerize()         */
#define CMD_CAST            31     /* C[AST]: cmd_cast()                   */
#define CMD_GIVE            32     /* GI[VE]: cmd_give()                   */
#define CMD_THROW           33     /* TH[ROW]: no case in handle_commands  */
#define CMD_FIRE            34     /* FI[RE]: no case in handle_commands   */
#define CMD_ROB             35     /* RO[B]: cmd_rob()                     */
#define CMD_LIST            36     /* LIS[T]: cmd_list()                   */
#define CMD_BUY             37     /* BU[Y], ORD[ER]: cmd_buy()            */
#define CMD_SELL            38     /* SEL[L]: cmd_sell()                   */
#define CMD_DONATE          39     /* DON[ATE]: no case in handle_commands */
#define CMD_PLAY            40     /* PL[AY]: no case in handle_commands   */
#define CMD_WHISPER         41     /* /..., WHI[SPER]: cmd_whisper()       */
#define CMD_JOIN            42     /* JO[IN]: cmd_join()                   */
#define CMD_BROADCAST       43     /* '..., -..., BR[OADCAST]:             */
                                   /*   cmd_broadcast()                    */
#define CMD_SUICIDE         44     /* SUICIDE: cmd_suicide()               */
#define CMD_READY           45     /* REA, READY: cmd_equip()              */
#define CMD_WEAR            46     /* WEA[R]: cmd_equip()                  */
#define CMD_UNREADY         47     /* UNR[EADY]: ready_weapon()            */
#define CMD_FOLLOW          48     /* FO[LLOW]: cmd_follow()               */
#define CMD_REROLL          49     /* REROLL: cmd_suicide()                */
#define CMD_IDENTITY        50     /* ID[ENTITY]: cmd_identity()           */
#define CMD_TOPTEN          51     /* TO[PTEN]: cmd_topten()               */
#define CMD_QUIET           52     /* QU[IET]: set_user_display_mode()     */
#define CMD_VERBOSE         53     /* VERB...: set_user_display_mode()     */
#define CMD_SHOOT           54     /* SHO[OT]: no case in handle_commands  */
#define CMD_TAKE            55     /* TAK[E]: no case in handle_commands   */
#define CMD_LEAVE           56     /* LE[AVE]: cmd_leave()                 */
#define CMD_TALK            57     /* TAL[K]: set_user_talk_fast()         */
#define CMD_SCAN            58     /* SC[AN], WHO: display_scan_of_users() */
#define CMD_STOCK           59     /* STO[CK]: cmd_stock()                 */
#define CMD_SMASH           60     /* SMA[SH]: cmd_smash()                 */
#define CMD_KILLBLOW        61     /* KIL[LLBLO] (sic): cmd_killblow()     */
#define CMD_BACKSTAB        62     /* BS, BACKS[TAB]: cmd_backstab()       */
#define CMD_GUARD           63     /* GU[ARD]: cmd_guard()                 */
#define CMD_SNEAK           64     /* SN[EAK]: cmd_sneak()                 */
#define CMD_HIDE            65     /* HID[E]: cmd_hide()                   */
#define CMD_PICKLOCK        66     /* PI[CKLOCK]: cmd_picklock()           */
#define CMD_SEARCH          67     /* SEA[RCH]: cmd_search()               */
#define CMD_DISARM          68     /* DI[SARM]: cmd_disarm()               */
#define CMD_REMOVE          69     /* REM[OVE]: remove_armour()            */
#define CMD_REST            70     /* REST: rest (inline)                  */
#define CMD_BRIEF           71     /* BRI[EF]: set_user_display_mode()     */
#define CMD_TEXT            72     /* TE[XT]: no case in handle_commands   */
#define CMD_EXITS           73     /* EXI[TS]: exit list (inline)          */
#define CMD_STATLINE        74     /* STATL[INE]: status line (inline)     */
#define CMD_PROFILE         75     /* PR[OFILE]: display_profile()         */
#define CMD_DEPOSIT         76     /* DEP[OSIT]: cmd_deposit()             */
#define CMD_WITHDRAW        77     /* WIT[HDRAW]: cmd_withdraw()           */
#define CMD_BORROW          78     /* BO[RROW]: cmd_borrow()               */
#define CMD_REPAY           79     /* REP[AY]: cmd_repay()                 */
#define CMD_BANKBOOK        80     /* BAL[ANCE], BAN[KBOOK]:               */
                                   /*   cmd_bankbook()                     */
#define CMD_OPEN            81     /* OP[EN]: cmd_open()                   */
#define CMD_CLOSE           82     /* CL[OSE]: cmd_close()                 */
#define CMD_BREAK           83     /* BRE[AK]: stop dragging (inline)      */
#define CMD_AID             84     /* AI[D]: cmd_aid()                     */
#define CMD_DRAG            85     /* DRA[G]: cmd_drag()                   */
#define CMD_AUTOCOMBAT      86     /* AUT[OCOMBAT]: no case in             */
                                   /*   handle_commands                    */
#define CMD_SYSOP           87     /* SY[SOP]: cmd_sysop()                 */
#define CMD_BASH            88     /* AA, AL[LOUT], BAS[H], FORC[E]:       */
                                   /*   cmd_bash()                         */
#define CMD_DEFEND          89     /* DEF[END]: no case in handle_commands */
#define CMD_KICK            90     /* KIC[K]: cmd_kick()                   */
#define CMD_EQUIP           91     /* EQ[UIP]: cmd_equip()                 */
#define CMD_INVITE          92     /* INVI[TE]: cmd_invite()               */
#define CMD_UNINVITE        93     /* UNI[NVITE]: cmd_uninvite()           */
#define CMD_BACKRANK        94     /* BACKR[ANK]: change_user_rank()       */
#define CMD_FRONTRANK       95     /* FR[ONTRANK]: change_user_rank()      */
#define CMD_STASH           96     /* STAS[H]: cmd_hide()                  */
#define CMD_PUNCH           97     /* PU, PUN[CH], PUR[G]: cmd_punch()     */
#define CMD_ARM             98     /* AR[M]: cmd_equip()                   */
#define CMD_WIELD           99     /* WIE[LD]: cmd_equip()                 */
#define CMD_TRAIN           100    /* TRAI[N]: cmd_train()                 */
#define CMD_PARTY           101    /* PAR[TY]: display_party()             */
#define CMD_PAGE            102    /* PAG[E]: page (inline)                */
#define CMD_LOCK            103    /* LOC[K]: cmd_lock()                   */
#define CMD_SET             104    /* SET: cmd_set()                       */
#define CMD_JUMPKICK        105    /* JU[MPKICK]: cmd_jumpkick()           */
#define CMD_EXPERIENCE      106    /* EXP[ERIENCE]: cmd_experience()       */
#define CMD_POWERS          107    /* PO[WERS]: display_users_spells()     */
#define CMD_INVOKE          108    /* INVO[KE]: cmd_cast()                 */
#define CMD_HUNT            109    /* HU[NT]: no case in handle_commands   */
#define CMD_READ            110    /* READ: cmd_use()                      */
#define CMD_DISMISS         111    /* DISM[ISS]: no case in                */
                                   /*   handle_commands                    */
#define CMD_CREATE          112    /* CR[EATE]: cmd_create()               */
#define CMD_FEEDBACK        113    /* FE[EDBACK]: send_feedback_mail()     */
#define CMD_BROADGANG       114    /* BG, GB, BROADG[ANG]: cmd_broadgang() */
#define CMD_ASK             115    /* AS[K]: cmd_ask()                     */
#define CMD_GREET           116    /* GR[EET]: cmd_greet()                 */
#define CMD_DISBAND         117    /* DISB[AND]: cmd_disband()             */
#define CMD_RESEARCH        118    /* RESE[ARCH]: no case in               */
                                   /*   handle_commands                    */
#define CMD_FORGIVE         119    /* FORG[IVE]: cmd_forgive()             */
#define CMD_MIDRANK         120    /* MI[DRANK]: change_user_rank()        */
#define CMD_QUIT            121    /* Q, QUIT: cmd_quit()                  */
#define CMD_SHARE           122    /* SHA[RE]: cmd_share()                 */
#define CMD_WEALTH          123    /* WEAL[TH]: display_user_money()       */
#define CMD_ACTION          124    /* AC[TION]: display_list_of_actions()  */
#define CMD_DIRECTMSG       125    /* >...: cmd_direct_message()           */
#define CMD_GOSSIP          126    /* GOS[SIP]: cmd_gossip()               */
#define CMD_APPRAISE        127    /* AP[PRAISE]: cmd_appraise()           */
#define CMD_AUCTION         128    /* AUC[TION]: cmd_auction()             */
#define CMD_PURGE           129    /* PURGE: cmd_purge()                   */
#define CMD_GLOBAL          130    /* GLO[BAL]: cmd_global()               */
#define CMD_FORGET          131    /* FORGE[T]: cmd_forget()               */
#define CMD_PROMOTE         132    /* PROM[OTE]: cmd_promote()             */
#define CMD_DEMOTE          133    /* DEM[OTE]: cmd_demote()               */
#define CMD_UNSTOCK         134    /* UNS[TOCK]: cmd_unstock()             */
#define CMD_MARKUP          135    /* MAR[KUP]: cmd_markup()               */
#define CMD_MEDITATE        136    /* MED[ITATE]: meditate (inline)        */
#define CMD_VERSION         137    /* VERS...: version (inline)            */

/* tell_game() mask: 0, or the player.flags bit that blocks it */
#define TGM_ALL 0x0000             /* everyone in the game hears it; the   */
                                   /*   other masks are PF_NOENTRYMSG,     */
                                   /*   PF_NOGOSSIP and PF_NOAUCTION (the  */
                                   /*   last two are also capped per       */
                                   /*   listener by gossmax and auctmax)   */

/* tell_room() noise: how minor a room message is (see MLV_) */
#define TRN_ALWAYS 0               /* every listener gets it               */
#define TRN_MEDIUM 10              /* not for players at MLV_LOW           */
#define TRN_HIGH   20              /* only for players at MLV_HIGH         */

/* tell_room() tell_blind: may blinded listeners get it? */
#define TRB_SIGHT 0                /* no: only seen (skips ST_BLIND)       */
#define TRB_ALL   1                /* yes: blinded players get it too      */

/* tell_game()/tell_room() prompt and colour arguments */
#define TELL_NOPROMPT 0            /* message only                         */
#define TELL_PROMPT   1            /* follow with the listener's prompt    */
#define TELL_NOCOLOR  0xFF         /* no colour prefix (above maxclr)      */

/* clrtbl[] rows the prompt code indexes directly (LJNPRMPT) */
#define COL_PROMPT    2            /* prompt text; ends a coloured value   */
#define COL_PROMPTVAL 3            /* prompt values; hit points above 1/2  */
#define COL_HPHURT    4            /* hit points at 1/2 or less, above 1/4 */
#define COL_HPLOW     5            /* hit points at 1/4 or less            */

/* clrtbl[] rows passed to tell_game()/tell_room() as colour */
#define COL_MOVENAME  9            /* name of a player coming or going     */
#define COL_LINEEND   10           /* end of a movement line (CR)          */
#define COL_MOVETEXT  11           /* "just left to", "walks into the"     */
#define COL_ACTION    12           /* social action seen in the room       */
#define COL_BROADCAST 14           /* gossip and auction lines             */

/* clrtbl[] rows the room, spell and telepathy display code indexes */
#define COL_EXITS     0            /* "Obvious exits:" label (LJNDISP)     */
#define COL_ALSOHERE  1            /* "Also here:" label and closing "."   */
#define COL_SPELLGEN  6            /* messages of SPT_GENERAL spells       */
#define COL_SPELLOTH  7            /* messages of all other spell types    */
#define COL_HERENAMES 8            /* names listed after "Also here:"      */
#define COL_TELEPATH  13           /* telepathed words (cmd_whisper)       */

/* punhup: hang-up punishment level, PUNHUP option (PUN_) */
#define PUN_HIGH   1               /* punish every hang-up (also what an   */
                                   /*   unknown option value becomes)      */
#define PUN_MEDIUM 2               /* only in auto-combat or under attack  */
#define PUN_LOW    3               /* only in player-vs-player combat      */
#define PUN_NONE   4               /* never punish a hang-up               */

/*--- screen-control strings ----------------------------------------------*/

/*
Galacticomm's "if-ANSI" strings: ESC [ [ <ANSI text> | <plain text> ]
sends the ANSI text to users with ANSI and the plain text to the others
(stpans(), GCOMM.H; MBBSEmu ProcessIfANSI()).  MajorMUD's plain text is
always pairs of space and backspace, which print nothing visible and keep
the line about as long as the ANSI version (purpose inferred).
Adjacent macros concatenate into one literal (ANSI_CLRLINE ANSI_LTRED),
which the compiler then merges with identical literals as usual.
*/

/* if-ANSI screen strings repeated across objects */

/* column 1, erase the line: wipes a half-shown prompt before a message */
#define ANSI_CLRLINE   "\x1B[[\x1B[79D\x1B[K| \b \b \b \b]"
/* reset: grey on black, not bright */
#define ANSI_NORMAL    "\x1B[[\x1B[0;37;40m| \b \b \b \b \b]"
/* bright red */
#define ANSI_LTRED     "\x1B[[\x1B[1;31m| \b \b \b \b]"
/* bright red on black */
#define ANSI_LTREDBLK  "\x1B[[\x1B[1;31;40m| \b \b \b \b \b]"
/* grey (normal white) */
#define ANSI_GREY      "\x1B[[\x1B[0;37m| \b \b \b \b]"
/* brown (dark yellow) */
#define ANSI_BROWN     "\x1B[[\x1B[0;33m| \b \b \b \b]"
/* bright white */
#define ANSI_WHITE     "\x1B[[\x1B[1;37m| \b \b \b \b]"
/* green */
#define ANSI_GREEN     "\x1B[[\x1B[0;32m| \b \b \b \b]"
/* cyan */
#define ANSI_CYAN      "\x1B[[\x1B[0;36m| \b \b \b \b]"
/* yellow (bright) */
#define ANSI_YELLOW    "\x1B[[\x1B[1;33m| \b \b \b \b]"
/* bright blue */
#define ANSI_LTBLUE    "\x1B[[\x1B[1;34m| \b \b \b \b]"
/* magenta */
#define ANSI_MAGENTA   "\x1B[[\x1B[0;35m| \b \b \b \b]"
/* bright cyan */
#define ANSI_LTCYAN    "\x1B[[\x1B[1;36m| \b \b \b \b]"
/* red (normal intensity) */
#define ANSI_RED       "\x1B[[\x1B[0;31m| \b \b \b \b]"
/* bright on, colour kept */
#define ANSI_BOLD      "\x1B[[\x1B[1m| \b \b \b]"
/* red, intensity kept */
#define ANSI_FGRED     "\x1B[[\x1B[31m| \b \b \b]"
/* brown/yellow, intensity kept */
#define ANSI_FGBROWN   "\x1B[[\x1B[33m| \b \b \b]"
/* cyan, intensity kept */
#define ANSI_FGCYAN    "\x1B[[\x1B[36m| \b \b \b]"
/* grey/white, intensity kept */
#define ANSI_FGGREY    "\x1B[[\x1B[37m| \b \b \b]"
/* green, intensity kept */
#define ANSI_FGGREEN   "\x1B[[\x1B[32m| \b \b \b]"

/* repeated prompts (always written after "\r" except in LJNGAME) */

/* the sysop menu prompt */
#define PROMPT_SYSOP  "\x1B[1;30m[\x1B[0mMAJORMUD Sysop\x1B[1;30m]\x1B[0m: "

/***************************************************************************
 *   Btrieve records                                                       *
 ***************************************************************************/

struct player {                    /* WCCUSERS record and the per-channel  */
                                   /* copy (get_player), 1998 bytes        */
     char userid[30];              /* +0x000  BBS user-id (key 0)          */
     char firstname[11];           /* +0x01E  first name (key 1)           */
     char lastname[19];            /* +0x029  last name                    */
     unsigned long exp;            /* +0x03C  experience total (key 2)     */
     unsigned spells[NSPELLCAST];  /* +0x040  spells cast on the character */
     int spellvals[NSPELLCAST];    /* +0x054  value rolled for each        */
     int spellrnds[NSPELLCAST];    /* +0x068  rounds left for each         */
     char title[20];               /* +0x07C  title                        */
     unsigned race;                /* +0x090  race number (WCCRACE)        */
     unsigned class;               /* +0x092  class number (WCCCLASS)      */
     unsigned level;               /* +0x094  level                        */
     unsigned basint;              /* +0x096  base stats: intellect        */
     unsigned baswil;              /* +0x098    willpower                  */
     unsigned basstr;              /* +0x09A    strength                   */
     unsigned bashea;              /* +0x09C    health                     */
     unsigned basagi;              /* +0x09E    agility                    */
     unsigned bascha;              /* +0x0A0    charm                      */
     unsigned intel;               /* +0x0A2  current stats, same order    */
     unsigned wil;                 /* +0x0A4                               */
     unsigned str;                 /* +0x0A6                               */
     unsigned hea;                 /* +0x0A8                               */
     unsigned agi;                 /* +0x0AA                               */
     unsigned cha;                 /* +0x0AC                               */
     int maxhp;                    /* +0x0AE  maximum hit points           */
     int hp;                       /* +0x0B0  hit points                   */
     int maxwgt;                   /* +0x0B2  carrying capacity            */
     unsigned wgt;                 /* +0x0B4  weight carried               */
     int unk_0x0b6;                /* +0x0B6  1000 at creation, never read */
     unsigned maxenergy;           /* +0x0B8  energy per round (inf)       */
     unsigned energy;              /* +0x0BA  energy left this round (inf) */
     int unk_0x0bc;                /* +0x0BC  125 at creation, never read  */
     int poison;                   /* +0x0BE  poison level, >0 poisoned    */
     unsigned maxmr;               /* +0x0C0  computed magic resistance    */
     unsigned mr;                  /* +0x0C2  magic resistance (shown)     */
     long map;                     /* +0x0C4  map of the current room      */
     long room;                    /* +0x0C8  room number                  */
     int light;                    /* +0x0CC  personal light level         */
     int hunger;                   /* +0x0CE  food level                   */
     int thirst;                   /* +0x0D0  drink level                  */
     int unk_0x0d2;                /* +0x0D2  countdown, nothing sets it   */
     unsigned char unk_0x0d4;      /* +0x0D4  0/1 toggle, kept in permrec  */
     unsigned char ninvslots;      /* +0x0D5  100 at creation (inf)        */
     long items[NINVITEMS];        /* +0x0D6  inventory item numbers       */
     int itemuses[NINVITEMS];      /* +0x266  uses per inventory slot      */
     unsigned char nkeyslots;      /* +0x32E  key slots (max 50)           */
     long keys[NKEYS];             /* +0x32F  key item numbers             */
     int keyuses[NKEYS];           /* +0x3F7  uses per key slot            */
     unsigned long qflags2;        /* +0x45B  "set" flags 33..64 (texts)   */
     unsigned long unk_0x45f;      /* +0x45F  cleared with qflags2         */
     long hpbonus;                 /* +0x463  added to max hit points      */
     long manabonus;               /* +0x467  added to max mana            */
     unsigned long expbil;         /* +0x46B  experience, billions         */
     unsigned long exprem;         /* +0x46F  experience below a billion   */
     unsigned char nspellslots;    /* +0x473  spellbook slots              */
     int spellbook[NSPELLBOOK];    /* +0x474  known spell numbers          */
     int evil;                     /* +0x53C  evil points                  */
     signed char lawful;           /* +0x53E  -10 = forced lawful          */
     char unk_0x53f[6];            /* +0x53F  zeroed at creation           */
     int unk_0x545;                /* +0x545  zeroed at creation           */
     long trailmaps[NTRAIL];       /* +0x547  maps of the last rooms       */
     long trailrooms[NTRAIL];      /* +0x597  last rooms                   */
     unsigned char verbose;        /* +0x5E7  1 verbose, 0 brief           */
     int bchannel;                 /* +0x5E8  broadcast channel            */
     unsigned char fasttalk;       /* +0x5EA  1 fast, 0 slow talking       */
     unsigned char statline;       /* +0x5EB  0 off, 1, 2 full, else custom */
     unsigned char hidden;         /* +0x5EC  1 = hidden                   */
     int perception;               /* +0x5ED  perception                   */
     int stealth;                  /* +0x5EF  stealth                      */
     int martial;                  /* +0x5F1  martial arts                 */
     int thievery;                 /* +0x5F3  thievery                     */
     unsigned maxmana;             /* +0x5F5  maximum mana / kai           */
     int mana;                     /* +0x5F7  mana / kai                   */
     int spellcast;                /* +0x5F9  spellcasting                 */
     int traps;                    /* +0x5FB  traps                        */
     int disarm;                   /* +0x5FD  disarm traps                 */
     int picklocks;                /* +0x5FF  picklocks                    */
     int tracking;                 /* +0x601  tracking                     */
     unsigned long runic;          /* +0x603  coins carried: runic         */
     unsigned long platinum;       /* +0x607  platinum                     */
     unsigned long gold;           /* +0x60B  gold                         */
     unsigned long silver;         /* +0x60F  silver                       */
     unsigned long copper;         /* +0x613  copper                       */
     long weapon;                  /* +0x617  wielded weapon item number   */
     long unk_0x61b;               /* +0x61B  cleared with weapon          */
     long worn[NWORN];             /* +0x61F  worn item numbers            */
     int wornuses[NWORN];          /* +0x66F  uses per worn item           */
     int autoengage;               /* +0x697  auto-engage on attack (inf)  */
     int lives;                    /* +0x699  lives left                   */
     unsigned char aided;          /* +0x69B  aided while down             */
     int leader;                   /* +0x69C  channel of group leader, -1  */
     unsigned char rank;           /* +0x69E  group rank: 1 front, 2 back  */
     int group[NGROUP];            /* +0x69F  channels of members, -1      */
     int lighttime;                /* +0x6A9  time left on personal light  */
     signed char readied;          /* +0x6AB  inventory slot readied, -1   */
     unsigned char delay;          /* +0x6AC  command delay ticks          */
     int roomlight;                /* +0x6AD  "Alter Room Light" total     */
     char unk_0x6af[10];           /* +0x6AF  never referenced             */
     char gang[20];                /* +0x6B9  gang name, "" = none         */
     unsigned char hairlen;        /* +0x6CD  hair length 0..5             */
     unsigned char haircol;        /* +0x6CE  hair colour 0..9             */
     unsigned char unk_0x6cf;      /* +0x6CF  kept in permrec only         */
     unsigned char eyecol;         /* +0x6D0  eye colour 0..16             */
     unsigned char unk_0x6d1;      /* +0x6D1  kept in permrec only         */
     unsigned char paging;         /* +0x6D2  1 = paging allowed           */
     int cp;                       /* +0x6D3  unspent character points     */
     char suicpw[9];               /* +0x6D5  suicide password             */
     long attackers;               /* +0x6DE  enemies engaging (inf)       */
     unsigned status;              /* +0x6E2  status flags                 */
     int movedir;                  /* +0x6E4  pending move direction, -1   */
     int dragging;                 /* +0x6E6  channel being dragged, -1    */
     unsigned totalcp;             /* +0x6E8  character points ever earned */
     unsigned char immortal;       /* +0x6EA  " -- Immortal !"             */
     unsigned char pagecnt;        /* +0x6EB  pages this period            */
     unsigned char pagemax;        /* +0x6EC  pages allowed per 3 seconds  */
     unsigned settings;            /* +0x6ED  option flags                 */
     unsigned char gossmax;        /* +0x6EF  gossips allowed per 3 s      */
     unsigned char auctmax;        /* +0x6F0  auctions allowed per 3 s     */
     unsigned char gosscnt;        /* +0x6F1  gossips this period          */
     unsigned char auctcnt;        /* +0x6F2  auctions this period         */
     int sesstime;                 /* +0x6F3  time online this login (inf) */
     int encumpct;                 /* +0x6F5  encumbrance percent          */
     int avbonus;                  /* +0x6F7  best "Alter AV" value        */
     int acbonus;                  /* +0x6F9  "Alter Defence Value" total  */
     int dmgbonus;                 /* +0x6FB  "Alter Damage" total         */
     unsigned char mabase;         /* +0x6FD  martial-arts base 1..75      */
     int arenahp;                  /* +0x6FE  arena hit points (inf)       */
     char unk_0x700[5];            /* +0x700  never referenced             */
     unsigned long qflags;         /* +0x705  "set" flags 1..32            */
     int version;                  /* +0x709  record version (22 = 1.11p)  */
     unsigned char msglevel;       /* +0x70B  0 high, 10 medium, 20 low    */
     unsigned char pvpcnt;         /* +0x70C  player attacks counted (inf) */
     unsigned char randomhp;       /* +0x70D  random hit points (training) */
     char unk_0x70e[20];           /* +0x70E  never referenced             */
     int abils[NABILITY];          /* +0x722  ability numbers              */
     int abilvals[NABILITY];       /* +0x75E  ability values               */
     unsigned char resttick;       /* +0x79A  resting counter              */
     int critbonus;                /* +0x79B  "Alter Critical Hit Chance"  */
     int drbonus;                  /* +0x79D  "Alter Damage Resistance"    */
     int drpct;                    /* +0x79F  "Alter DR by percent"        */
     int energyuse;                /* +0x7A1  "Alter Energy Usage"         */
     int shield;                   /* +0x7A3  "Protective Shield"          */
     int defmod;                   /* +0x7A5  "Defence Modifier"           */
     unsigned long lifemins;       /* +0x7A7  minutes played, earlier logins */
     unsigned char moves;          /* +0x7AB  moves this tick (inf)        */
     unsigned lastdate;            /* +0x7AC  date last on, today() (inf)  */
     unsigned status2;             /* +0x7AE  more status flags            */
     long scanpos;                 /* +0x7B0  Btrieve position, name check */
     unsigned char palette;        /* +0x7B4  colour palette               */
     unsigned deathdate;           /* +0x7B5  date of last death           */
     unsigned flags;               /* +0x7B7  option/state flags           */
     unsigned char sex;            /* +0x7B9  'M' or 'F'                   */
     int healrate;                 /* +0x7BA  "Alter healing rate"         */
     int manarate;                 /* +0x7BC  "Alter Mana Regeneration"    */
     unsigned long racechg;        /* +0x7BE  lifemins at race change      */
     int unk_0x7c2;                /* +0x7C2  kept in permrec only         */
     int unk_0x7c4;                /* +0x7C4  kept in permrec only         */
     long lastmon;                 /* +0x7C6  no-attack item not honoured  */
     unsigned lastmoncnt;          /* +0x7CA  countdown for lastmon (inf)  */
     unsigned char pvptimer;       /* +0x7CC  blows left knocked down      */
     unsigned char medtick;        /* +0x7CD  meditation counter           */
};

struct permrec {                   /* genbb record "WCC PERMANENT USER", 205 */
     char userid[30];              /* +0x00  key part 1                    */
     char modnam[25];              /* +0x1E  "WCC PERMANENT USER"          */
     unsigned deathdate;           /* +0x37  player.deathdate              */
     unsigned char palette;        /* +0x39  player.palette                */
     unsigned char msglevel;       /* +0x3A  player.msglevel               */
     unsigned settings;            /* +0x3B  player.settings               */
     unsigned char pagemax;        /* +0x3D  player.pagemax                */
     unsigned char hairlen;        /* +0x3E  player.hairlen                */
     unsigned char haircol;        /* +0x3F  player.haircol                */
     unsigned char unk_0x40;       /* +0x40  player.unk_0x6cf              */
     unsigned char eyecol;         /* +0x41  player.eyecol                 */
     unsigned char unk_0x42;       /* +0x42  player.unk_0x6d1              */
     unsigned char statline;       /* +0x43  player.statline               */
     unsigned char fasttalk;       /* +0x44  player.fasttalk               */
     unsigned char verbose;        /* +0x45  player.verbose                */
     unsigned char unk_0x46;       /* +0x46  player.unk_0x0d4              */
     unsigned long exp;            /* +0x47  player.exp (saved as 0)       */
     char firstname[11];           /* +0x4B  player.firstname              */
     char lastname[19];            /* +0x56  player.lastname               */
     unsigned flags;               /* +0x69  player.flags                  */
     char statfmt[61];             /* +0x6B  usrstate.statline             */
     unsigned char gossmax;        /* +0xA8  player.gossmax                */
     unsigned char auctmax;        /* +0xA9  player.auctmax                */
     unsigned char daybyte;        /* +0xAA  usrstate.daybyte, same day only */
     int unk_0xab;                 /* +0xAB  player.unk_0x7c2              */
     int unk_0xad;                 /* +0xAD  player.unk_0x7c4              */
     unsigned long expbil;         /* +0xAF  kept experience, billions     */
     unsigned long exprem;         /* +0xB3  kept experience, remainder    */
     char unk_0xb7[22];            /* +0xB7  never written                 */
};

struct evilrec {                   /* genbb record "WCC MAJOR MUD EVIL", 57 */
     char userid[30];              /* +0x00  key part 1                    */
     char modnam[25];              /* +0x1E  "WCC MAJOR MUD EVIL"          */
     int evil;                     /* +0x37  evil points kept over a death */
};

struct roomkey {                   /* WCCMP001 key 0 as built on the stack */
     unsigned long mapnum;         /* +0x00  map number                    */
     unsigned long roomnum;        /* +0x04  room number                   */
};

struct room {                      /* WCCMP001 record and cache slot, 1528 */
     unsigned long mapnum;         /* +0x000  map number (key 0)           */
     unsigned long roomnum;        /* +0x004  room number (key 0)          */
     char unk_0x008[253];          /* +0x008  not used by the DLL          */
     char name[53];                /* +0x105  room name                    */
     char desc[7][71];             /* +0x13A  long description             */
     char mapfile[13];             /* +0x32B  ANSI map file                */
     unsigned long exits[NDIRS];   /* +0x338  destination room, 0 = none   */
     int exittypes[NDIRS];         /* +0x360  exit type (seg39 exittypes)  */
     unsigned long exitpar1s[NDIRS]; /* +0x374  exit parameters; meaning   */
     int exitpar2s[NDIRS];         /* +0x39C    depends on the exit type   */
     long exitpar3s[NDIRS];        /* +0x3B0                               */
     long exitpar4s[NDIRS];        /* +0x3D8                               */
     unsigned long monsters[NROOMMONS]; /* +0x400  active monsters here    */
     int type;                     /* +0x43C  room type (seg39 roomtypes)  */
     long shopnum;                 /* +0x43E  shop/bank/trainer, 0 = none  */
     char owner[30];               /* +0x442  owner's user-id (RF_OWNED)   */
     int minlevel;                 /* +0x460  generation: min level        */
     int maxlevel;                 /* +0x462  max level (arena: player max) */
     long genmonster;              /* +0x464  generation monster number    */
     int light;                    /* +0x468  light level, <0 dark         */
     unsigned ganghouse;           /* +0x46A  gang house number 0..10      */
     long items[NROOMITEMS];       /* +0x46C  visible items                */
     int itemuses[NROOMITEMS];     /* +0x4B0  uses of each, -1 none        */
     long hiditems[NHIDITEMS];     /* +0x4D2  hidden items                 */
     int hiduses[NHIDITEMS];       /* +0x50E  uses of each hidden item     */
     unsigned long runic;          /* +0x52C  coins lying here             */
     unsigned long platinum;       /* +0x530                               */
     unsigned long gold;           /* +0x534                               */
     unsigned long silver;         /* +0x538                               */
     unsigned long copper;         /* +0x53C                               */
     unsigned long hidrunic;       /* +0x540  hidden coins                 */
     unsigned long hidplatinum;    /* +0x544                               */
     unsigned long hidgold;        /* +0x548                               */
     unsigned long hidsilver;      /* +0x54C                               */
     unsigned long hidcopper;      /* +0x550                               */
     unsigned char maxmonsters;    /* +0x554  most monsters generated here */
     int unk_0x555;                /* +0x555  copied by the update only    */
     int mongroup;                 /* +0x557  monster group                */
     unsigned lastkill;            /* +0x559  minute of last kill (run time) */
     unsigned long flags;          /* +0x55B  RF_xxx                       */
     unsigned long foundmask;      /* +0x55F  hidden slots found (run time) */
     unsigned long deathroom;      /* +0x563  reincarnation room, 0 default */
     unsigned long huproom;        /* +0x567  room for a hang-up here      */
     int itemcounts[NROOMITEMS];   /* +0x56B  extra copies per items[] slot */
     int hidcounts[NHIDITEMS];     /* +0x58D  extra copies per hiditems[]  */
     long cmdtext;                 /* +0x5AB  WCCTEXT block: room command  */
     long unk_0x5AF;               /* +0x5AF  copied by the update only    */
     int regendelay;               /* +0x5B3  minutes between regenerations */
     int areamax;                  /* +0x5B5  area monster maximum         */
     int areacount;                /* +0x5B7  area monsters now (run time) */
     unsigned long ctlroom;        /* +0x5B9  controlling room, 0 = none   */
     long specmon;                 /* +0x5BD  specific monster (known #)   */
     long placed[NPLACED];         /* +0x5C1  placed items                 */
     long protmsg;                 /* +0x5E9  WCCTEXT: protected reason    */
     char changed;                 /* +0x5ED  cache slot modified          */
     int picktrap;                 /* +0x5EE  spell on a failed pick-lock  */
     char unk_0x5F0;               /* +0x5F0  never referenced             */
     long roomspell;               /* +0x5F1  occupant spell, medium cycle */
     char unk_0x5F5;               /* +0x5F5  never referenced             */
     unsigned char searchers;      /* +0x5F6  players who found hidden items */
     unsigned char nummonsters;    /* +0x5F7  monsters generated here now  */
};

struct item {                      /* WCCITEMS record, 1061                */
     long number;                  /* +0x000  item number (key 0)          */
     unsigned level;               /* +0x004  detect power to show hiddesc */
     unsigned limit;               /* +0x006  copies allowed, 0 unlimited  */
     char unk_0x008[165];          /* +0x008  never referenced             */
     char name[30];                /* +0x0AD  item name                    */
     char desc[6][61];             /* +0x0CB  description                  */
     char hiddesc[3][61];          /* +0x239  hidden description           */
     unsigned active;              /* +0x2F0  copies in play (limited item) */
     int weight;                   /* +0x2F2  encumbrance                  */
     int type;                     /* +0x2F4  item type (seg39 itemtypes)  */
     int abilities[NITEMABILS];    /* +0x2F6  ability numbers              */
     int charges;                  /* +0x31E  uses of a new copy, -1 none  */
     int energy;                   /* +0x320  energy to use                */
     unsigned cost;                /* +0x322  price in 'currency' units    */
     int classes[10];              /* +0x324  classes allowed, all 0 = any */
     int unk_0x338;                /* +0x338  copied by the update only    */
     int unk_0x33a;                /* +0x33A                               */
     int unk_0x33c;                /* +0x33C                               */
     int mindmg;                   /* +0x33E  weapon damage, minimum       */
     int maxdmg;                   /* +0x340  weapon damage, maximum       */
     int ac;                       /* +0x342  armour class                 */
     long races[10];               /* +0x344  races allowed, all 0 = any   */
     long negates[10];             /* +0x36C  spells negated while worn    */
     int wpntype;                  /* +0x394  weapon type                  */
     int armtype;                  /* +0x396  armour type                  */
     unsigned char worn;           /* +0x398  wear location                */
     int accuracy;                 /* +0x399  accuracy bonus               */
     int dr;                       /* +0x39B  damage resistance            */
     int gettable;                 /* +0x39D  may be picked up             */
     int strreq;                   /* +0x39F  strength required            */
     long unk_0x3a1;               /* +0x3A1  copied by the update only    */
     long unk_0x3a5;               /* +0x3A5                               */
     int unk_0x3a9;                /* +0x3A9                               */
     long cash[NCURRENCY];         /* +0x3AB  containers: coins on OPEN    */
     char unk_0x3bf[24];           /* +0x3BF  never referenced             */
     int unk_0x3d7;                /* +0x3D7  copied by the update only    */
     int speed;                    /* +0x3D9  weapon speed                 */
     char dirty;                   /* +0x3DB  cache slot modified          */
     int abilvals[NITEMABILS];     /* +0x3DC  ability values               */
     long hitmsg;                  /* +0x404  WCCMSG: hit verbs            */
     long missmsg;                 /* +0x408  WCCMSG: miss verbs           */
     long textnum;                 /* +0x40C  WCCTEXT after the description */
     long destroymsg;              /* +0x410  WCCMSG when charges run out  */
     long unk_0x414;               /* +0x414  copied by the update only    */
     long unk_0x418;               /* +0x418                               */
     long unk_0x41c;               /* +0x41C                               */
     char nodrop;                  /* +0x420  may not be dropped/given     */
     unsigned char currency;       /* +0x421  cost currency (CUR_ code)    */
     char retain;                  /* +0x422  kept when charges run out    */
     char robable;                 /* +0x423  may be stolen                */
     char destroy;                 /* +0x424  destroyed on death           */
};

struct shop {                      /* WCCSHOPS record, 500                 */
     long number;                  /* +0x000  shop number (key 0)          */
     char name[40];                /* +0x004  shop name                    */
     char desc[3][53];             /* +0x02C  description                  */
     int type;                     /* +0x0CB  shop type (seg39 shoptypes)  */
     unsigned minlevel;            /* +0x0CD  training: lowest level       */
     unsigned maxlevel;            /* +0x0CF  training: highest level      */
     unsigned markup;              /* +0x0D1  percent over item cost       */
     char ownable;                 /* +0x0D3  sysop dump only              */
     char expandable;              /* +0x0D4  sysop dump only              */
     unsigned trainclass;          /* +0x0D5  training: class, 0 = any     */
     long items[NSHOPITEMS];       /* +0x0D7  item numbers sold            */
     unsigned maxqty[NSHOPITEMS];  /* +0x127  restock ceiling; gang shop   */
                                   /*         (type 11): owner's user-id as */
                                   /*         a string, (char *)maxqty     */
     unsigned qty[NSHOPITEMS];     /* +0x14F  quantity in stock            */
     unsigned regentime[NSHOPITEMS]; /* +0x177  minutes between restocks;  */
                                   /*         gang shop: asking price      */
     int regennum[NSHOPITEMS];     /* +0x19F  copies per restock;          */
                                   /*         gang shop: currency of price */
     unsigned char regenpct[NSHOPITEMS]; /* +0x1C7  restock success %      */
     char dirty;                   /* +0x1DB  cache slot modified          */
     char unk_0x1dc[24];           /* +0x1DC  never referenced             */
};

struct bankbook {                  /* WCCBANKS record, 72                  */
     char userid[30];              /* +0x000  owner (key 0 part 1)         */
     long bank;                    /* +0x01E  bank's shop number (part 2)  */
     unsigned long balance;        /* +0x022  money on deposit             */
     unsigned long loan;           /* +0x026  money owed                   */
     char dirty;                   /* +0x02A  cache slot modified          */
     char unk_0x02b[29];           /* +0x02B  never referenced             */
};

struct itemown {                   /* WCCITOWN record: one limited item, 65 */
     long id;                      /* +0x00  record id (key 0)             */
     long itemnum;                 /* +0x04  item number (key 1)           */
     char owntype;                 /* +0x08  OWN_xxx (key 1)               */
     long mapnum;                  /* +0x09  OWN_ROOM: map                 */
     long roomnum;                 /* +0x0D  OWN_ROOM: room                */
     char userid[30];              /* +0x11  OWN_USER: user-id             */
     long monnum;                  /* +0x2F  OWN_MONSTER: active monster   */
     char unk_0x33[14];            /* +0x33  never referenced              */
};

struct monster {                   /* WCCKNMSR record: known monster, 732  */
     long number;                  /* +0x000  known-monster number (key 0) */
     char unk_0x004[50];           /* +0x004  never referenced             */
     char name[30];                /* +0x036  name                         */
     int montype;                  /* +0x054  generation type              */
     unsigned long level;          /* +0x056  level; exp awarded = exp*level */
     int genindex;                 /* +0x05A  generation index             */
     long wornitem;                /* +0x05C  item worn (abilities only)   */
     long weapon;                  /* +0x060  weapon item                  */
     int dr;                       /* +0x064  damage resistance            */
     int ac;                       /* +0x066  armour class                 */
     int group;                    /* +0x068  group number                 */
     int followpct;                /* +0x06A  % chance to follow a user    */
     int magicres;                 /* +0x06C  magic resistance             */
     char bsdefense;               /* +0x06E  defence against backstab     */
     long exp;                     /* +0x06F  experience                   */
     int maxhp;                    /* +0x073  hit points                   */
     unsigned energy;              /* +0x075  energy per round             */
     int hpregen;                  /* +0x077  hit points per slow tick     */
     int abilities[NRECABILS];     /* +0x079  ability numbers              */
     int abilvals[NRECABILS];      /* +0x08D  ability values               */
     unsigned maxalive;            /* +0x0A1  max alive, 0 = no limit      */
     unsigned curalive;            /* +0x0A3  alive now                    */
     int grouprole;                /* +0x0A5  0..3 none/leader/member/stays */
     char maxfollow;               /* +0x0A7  members a leader takes along */
     char undead;                  /* +0x0A8  affected by 'Kill Dead'      */
     int alignment;                /* +0x0A9  alignment 0..6               */
     int unk_0x0AB;                /* +0x0AB  -> actmon.unk_0x08C          */
     char regenhrs;                /* +0x0AD  regeneration time, hours     */
     unsigned killdate;            /* +0x0AE  date last killed             */
     unsigned killtime;            /* +0x0B0  time last killed             */
     long arrivemsg;               /* +0x0B2  WCCMSG: arrival              */
     long deathmsg;                /* +0x0B6  WCCMSG: death                */
     long items[NMONITEMS];        /* +0x0BA  items carried                */
     int itemuses[NMONITEMS];      /* +0x0E2  uses of each item            */
     char itempcts[NMONITEMS];     /* +0x0F6  % chance each is carried     */
     unsigned long cash[NCURRENCY]; /* +0x100  max runic .. copper         */
     long talktext;                /* +0x114  text block for ASK           */
     unsigned charmlvl;            /* +0x118  user level needed to charm   */
     long namelist;                /* +0x11A  random-name list             */
     char atktypes[NMONATTACKS];   /* +0x11E  attack types, MATK_ codes    */
     int atkaccs[NMONATTACKS];     /* +0x123  accuracy; spell for type 2   */
     char atkpcts[NMONATTACKS];    /* +0x12D  cumulative % chance          */
     int atkmins[NMONATTACKS];     /* +0x132  min damage; cast % (type 2)  */
     int atkmaxs[NMONATTACKS];     /* +0x13C  max damage; cast level       */
     long hitmsgs[NMONATTACKS];    /* +0x146  WCCMSG: hit                  */
     long defmsgs[NMONATTACKS];    /* +0x15A  WCCMSG: deflect / dodge      */
     long missmsgs[NMONATTACKS];   /* +0x16E  WCCMSG: miss                 */
     int atkenergies[NMONATTACKS]; /* +0x182  energy of each attack        */
     long randtext;                /* +0x18C  text block: random event     */
     int charmres;                 /* +0x190  resistance to enslaving      */
     char unk_0x192;               /* +0x192  copied by the update only    */
     int hitspells[NMONATTACKS];   /* +0x193  spell cast on a hit          */
     int deathspell;               /* +0x19D  spell cast when killed       */
     int unk_0x19F;                /* +0x19F  -> actmon.unk_0x12C          */
     int unk_0x1A1;                /* +0x1A1  -> actmon.unk_0x12E          */
     char unk_0x1A3;               /* +0x1A3  -> actmon.unk_0x130          */
     long unk_0x1A4;               /* +0x1A4  -> actmon.unk_0x131          */
     char dirty;                   /* +0x1A8  cache slot modified          */
     int createspell;              /* +0x1A9  spell cast when generated    */
     int spells[NMONSPELLS];       /* +0x1AB  spells after combat rounds   */
     char spellpcts[NMONSPELLS];   /* +0x1B5  cumulative % chance          */
     char spelllvls[NMONSPELLS];   /* +0x1BA  cast level                   */
     char desc[4][71];             /* +0x1BF  description                  */
     char gender;                  /* +0x2DB  0 It, 1 He, 2 She            */
};

struct actmon {                    /* WCCACMSR record and cache slot:      */
                                   /* an active monster, 386               */
     long number;                  /* +0x000  active number (key 0)        */
     long knownnum;                /* +0x004  known-monster number         */
     unsigned long level;          /* +0x008  copy of monster.level        */
     long map;                     /* +0x00C  map of the current room      */
     long room;                    /* +0x010  current room                 */
     int poison;                   /* +0x014  poison per slow tick         */
     unsigned energy;              /* +0x016  energy left this round       */
     int hp;                       /* +0x018  hit points                   */
     char following[30];           /* +0x01A  name of the user followed    */
     long trail[NAMTRAIL];         /* +0x038  rooms passed, [0] latest     */
     long hunters[10];             /* +0x060  active monsters tracking it  */
     long hunting;                 /* +0x088  active monster it tracks     */
     int unk_0x08C;                /* +0x08C  copy of monster.unk_0x0AB    */
     char name[30];                /* +0x08E  name                         */
     long wornitem;                /* +0x0AC  item worn                    */
     long weapon;                  /* +0x0B0  weapon item                  */
     long items[NMONITEMS];        /* +0x0B4  items carried                */
     int itemuses[NMONITEMS];      /* +0x0DC  uses of each item            */
     unsigned long cash[NCURRENCY]; /* +0x0F0  coins carried               */
     int maxhp;                    /* +0x104  maximum hit points           */
     int alignment;                /* +0x106  alignment                    */
     int followpct;                /* +0x108  % chance to follow           */
     int dr;                       /* +0x10A  damage resistance            */
     int ac;                       /* +0x10C  armour class                 */
     long exp;                     /* +0x10E  experience                   */
     int maxenergy;                /* +0x112  energy per round             */
     char friendly;                /* +0x114  'Friend' of the followed user */
     char unk_0x115[6];            /* +0x115  never referenced             */
     long genroom;                 /* +0x11B  room where generated         */
     char inactive;                /* +0x11F  rounds inactive              */
     unsigned flags;               /* +0x120  AMF_xxx                      */
     char unk_0x122[2];            /* +0x122  never referenced             */
     int montype;                  /* +0x124  generation type              */
     int target;                   /* +0x126  user being fought, -1 none   */
     int hpregen;                  /* +0x128  hit points per slow tick     */
     int lastdir;                  /* +0x12A  direction of last move, -1   */
     int unk_0x12C;                /* +0x12C  copy of monster.unk_0x19F    */
     int unk_0x12E;                /* +0x12E  copy of monster.unk_0x1A1    */
     char unk_0x130;               /* +0x130  copy of monster.unk_0x1A3    */
     long unk_0x131;               /* +0x131  copy of monster.unk_0x1A4    */
     char dirty;                   /* +0x135  cache slot modified          */
     long lastupd;                 /* +0x136  slow-update cycle last applied */
     int grouprole;                /* +0x13A  0..3 none/leader/member/stays */
     int spells[NMONSPELLS];       /* +0x13C  spells in effect             */
     int spellvals[NMONSPELLS];    /* +0x146  value of each                */
     int spelldurs[NMONSPELLS];    /* +0x150  rounds left of each          */
     int downrounds;               /* +0x15A  rounds left knocked down     */
     int created;                  /* +0x15C  now() when generated         */
     char unk_0x15E[36];           /* +0x15E  never referenced             */
};

struct spell {                     /* WCCSPELS record, 253                 */
     int number;                   /* +0x000  spell number (key 0)         */
     char name[30];                /* +0x002  spell name                   */
     char descs[2][51];            /* +0x020  description lines            */
     long resist;                  /* +0x086  "Resist Message" (width inf) */
     char unk_0x08A[21];           /* +0x08A  never referenced             */
     int levelcap;                 /* +0x09F  caster level cap, 0 = none   */
     char flags;                   /* +0x0A1  0x01 alternate messages      */
     char unk_0x0A2[3];            /* +0x0A2  never referenced             */
     int abilvals[NRECABILS];      /* +0x0A5  ability values               */
     unsigned energy;              /* +0x0B9  combat energy used           */
     unsigned level;               /* +0x0BB  minimum level to cast        */
     int minval;                   /* +0x0BD  minimum value                */
     int maxval;                   /* +0x0BF  maximum value                */
     int type;                     /* +0x0C1  seg39 spelltypes             */
     char resmode;                 /* +0x0C3  resist mode, SRES_ codes     */
     int diff;                     /* +0x0C4  difficulty, >=200 never fails */
     int durlvl;                   /* +0x0C6  duration bonus per level     */
     int target;                   /* +0x0C8  seg39 spelltargets           */
     int duration;                 /* +0x0CA  base duration, rounds        */
     int element;                  /* +0x0CC  attack element (6 poison)    */
     char unk_0x0CE[2];            /* +0x0CE  never referenced             */
     char resstat;                 /* +0x0D0  stat that resists            */
     int magery;                   /* +0x0D1  seg39 magerytypes            */
     int abilities[NRECABILS];     /* +0x0D3  ability numbers              */
     long msgnum;                  /* +0x0E7  WCCMSG cast texts            */
     int mana;                     /* +0x0EB  mana / kai cost              */
     char maxinc;                  /* +0x0ED  maxval += maxinc*level/maxlvls */
     char maxlvls;                 /* +0x0EE                               */
     int magelvl;                  /* +0x0EF  magery level required        */
     char mininc;                  /* +0x0F1  minval += mininc*level/minlvls */
     char minlvls;                 /* +0x0F2                               */
     char durinc;                  /* +0x0F3  dur. += level/durlvls*durinc */
     char durlvls;                 /* +0x0F4                               */
     char shortnm[6];              /* +0x0F5  command name, e.g. "mmis"    */
     char modified;                /* +0x0FB  cache slot modified          */
     char unk_0x0FC;               /* +0x0FC  never referenced             */
};

struct class {                     /* WCCCLASS record, 153                 */
     unsigned number;              /* +0x000  class number (key 0)         */
     char name[30];                /* +0x002  class name                   */
     int basehp;                   /* +0x020  max HP += level * basehp     */
     int hplevel;                  /* +0x022  random HP per level          */
     int exp;                      /* +0x024  experience percentage        */
     int attmult;                  /* +0x026  "Attack Mult" (report only)  */
     int maxenergy;                /* +0x028  report only                  */
     int restored;                 /* +0x02A  report only                  */
     int abilities[NRECABILS];     /* +0x02C  ability numbers              */
     int magery;                   /* +0x040  magery type                  */
     int magelvl;                  /* +0x042  magery level                 */
     int weapon;                   /* +0x044  max weapon type              */
     int armour;                   /* +0x046  max armour type              */
     int combat;                   /* +0x048  combat value                 */
     int abilvals[NRECABILS];      /* +0x04A  ability values               */
     char unk_0x05E[6];            /* +0x05E  string, compared by the update */
     long titles;                  /* +0x064  WCCTEXT block: level titles  */
     char modified;                /* +0x068  cache slot modified          */
     char unk_0x069[48];           /* +0x069  never referenced             */
};

struct race {                      /* WCCRACE record, 126                  */
     unsigned number;              /* +0x000  race number (key 0)          */
     char name[30];                /* +0x002  race name                    */
     int minint;                   /* +0x020  minimum stats                */
     int minwil;                   /* +0x022                               */
     int minstr;                   /* +0x024                               */
     int minhea;                   /* +0x026                               */
     int minagi;                   /* +0x028                               */
     int mincha;                   /* +0x02A                               */
     int hpbonus;                  /* +0x02C  max HP += level * hpbonus    */
     int maxenergy;                /* +0x02E  report only                  */
     int restored;                 /* +0x030  report only                  */
     int abilities[NRECABILS];     /* +0x032  ability numbers              */
     int basecp;                   /* +0x046  starting character points    */
     int abilvals[NRECABILS];      /* +0x048  ability values               */
     char unk_0x05C[6];            /* +0x05C  string, compared by the update */
     int exp;                      /* +0x062  experience percentage        */
     char modified;                /* +0x064  cache slot modified          */
     char unk_0x065;               /* +0x065  never referenced             */
     int maxint;                   /* +0x066  maximum stats                */
     int maxwil;                   /* +0x068                               */
     int maxstr;                   /* +0x06A                               */
     int maxhea;                   /* +0x06C                               */
     int maxagi;                   /* +0x06E                               */
     int maxcha;                   /* +0x070                               */
     char unk_0x072[12];           /* +0x072  never referenced             */
};

struct mudmsg {                    /* WCCMSG record, 253                   */
     long number;                  /* +0x000  message number (key 0)       */
     char msgs[3][82];             /* +0x004  to actor, target, room       */
     char modified;                /* +0x0FA  cache slot modified          */
     char unk_0x0FB[2];            /* +0x0FB  never referenced             */
};

struct gang {                      /* WCCGANGS record, 253                 */
     char key[20];                 /* +0x000  name in upper case (key 0)   */
     char name[20];                /* +0x014  name as entered              */
     unsigned long exp;            /* +0x028  gang experience (key 1)      */
     char leader[30];              /* +0x02C  leader's character name      */
     int created;                  /* +0x04A  date founded                 */
     int unk_0x04C;                /* +0x04C  0 at creation, never read    */
     int members;                  /* +0x04E  number of members            */
     long flags;                   /* +0x050  GF_xxx                       */
     char modified;                /* +0x054  cache slot modified          */
     unsigned long overexp;        /* +0x055  experience past the cap      */
     int overflows;                /* +0x059  extra wraps of overexp       */
     char unk_0x05B[162];          /* +0x05B  never referenced             */
};

struct action {                    /* WCCACTS record: social action, 1010  */
     char name[30];                /* +0x000  verb (key 0)                 */
     char texts[NACTTEXTS][80];    /* +0x01E  0/1 single, 2-4 user, 5/6    */
                                   /*         monster, 7/8 inventory,      */
                                   /*         9/10 floor                   */
     int targets;                  /* +0x38E  AT_xxx                       */
     char unk_0x390[98];           /* +0x390  never referenced             */
};

struct textblk {                   /* WCCTEXT record buffer, 2022          */
     int part;                     /* +0x000  continuation number, 0 first */
     char unk_0x002[12];           /* +0x002  inside key 0, same in all    */
     long number;                  /* +0x00E  text block number            */
     long link;                    /* +0x012  linked text block            */
     char text[TEXTSIZE];          /* +0x016  text, each byte + 0x20       */
};

struct updrec {                    /* WCCUPDAT record buffer, 2027         */
     long seqnum;                  /* +0x000  sequence number (key 0)      */
     char type;                    /* +0x004  UPD_xxx                      */
     char data[2022];              /* +0x005  image of that record         */
};

/***************************************************************************
 *   Run-time structures                                                   *
 ***************************************************************************/

struct bufcache {                  /* one record cache (LJNBUFF), 14       */
     void *tile;                   /* +0x00  alctile() region, NULL = none */
     char unk_0x04[4];             /* +0x04  never referenced              */
     unsigned used;                /* +0x08  slots holding a record        */
     unsigned hits;                /* +0x0A  lookups found in the cache    */
     unsigned misses;              /* +0x0C  lookups loaded from Btrieve   */
};

struct txtnode {                   /* free text-block buffer (LJNBUFF), 8  */
     char *buf;                    /* +0x00  spare 2022-byte buffer        */
     struct txtnode *next;         /* +0x04  next node                     */
};

struct pendcmd {                   /* queued command line (LJNPEND), 259   */
     char text[255];               /* +0x000  command text                 */
     struct pendcmd *next;         /* +0x0FF  next queued / next free      */
};

struct forgetent {                 /* forget-list entry (LJNFORGT), 15     */
     char name[11];                /* +0x00  forgotten first name          */
     struct forgetent *next;       /* +0x0B  next entry / next free        */
};

struct usrstate {                  /* per-channel state, ustate[usrnum], 173 */
     unsigned long flags;          /* +0x00  USF_xxx                       */
     int listmax;                  /* +0x04  paged list: limit/step (inf)  */
     int listidx;                  /* +0x06  paged list: position (inf)    */
     int topclass;                 /* +0x08  TOPTEN class filter, 0 = all  */
     int toprank;                  /* +0x0A  rank of the next filtered line */
     long listkey;                 /* +0x0C  saved record position; sysop  */
                                   /*        menu: add-on number           */
     char rptname[20];             /* +0x10  user report: name filter      */
     char inviter[11];             /* +0x24  first name of the inviting user */
     char unk_0x02F[19];           /* +0x2F  never referenced              */
     int inplen;                   /* +0x42  characters in inpbuf          */
     char *inpbuf;                 /* +0x44  character-mode input line     */
     int echocol;                  /* +0x48  input echo column (tell_user) */
     char statline[61];            /* +0x4A  custom status line            */
     char escstate;                /* +0x87  0, 1 = ESC, 2 = ESC [         */
     char unk_0x088[4];            /* +0x88  never referenced              */
     struct pendcmd *pending;      /* +0x8C  queued command lines          */
     struct forgetent *forgets;    /* +0x90  forget list                   */
     char *lastinput;              /* +0x94  copy of the last input (inf)  */
     char daybyte;                 /* +0x98  kept in permrec, same day only */
     char unk_0x099[20];           /* +0x99  never referenced              */
};

struct usrflags {                  /* per-channel flags, uflags[usrnum], 8 */
     char debug;                   /* +0x00  sysop debug level             */
     char sysop;                   /* +0x01  has SYSOPKEY                  */
     char gameop;                  /* +0x02  has GAMOPKEY                  */
     char hasgoss;                 /* +0x03  has GOSSKEY, not sysop/gameop */
     char hasauct;                 /* +0x04  has AUCTKEY, not sysop/gameop */
     int listslot;                 /* +0x05  user list: -2 in game, -1 not */
     char ingame;                  /* +0x07  0 not entered, 2 in the game  */
};

struct monqref {                   /* known-monster quick reference, 8     */
     long number;                  /* +0x00  known-monster number          */
     int montype;                  /* +0x04  monster.montype               */
     int genindex;                 /* +0x06  monster.genindex              */
};

struct amonfree {                  /* freed active-monster number, 12      */
     long number;                  /* +0x00  number free for reuse         */
     struct amonfree *prev;        /* +0x04  towards the head              */
     struct amonfree *next;        /* +0x08  towards the tail              */
};

struct itownnode {                 /* limited-item owner list node, 111    */
     char itemname[30];            /* +0x00  item name (sort key)          */
     long ownid;                   /* +0x1E  itemown.id                    */
     char owntype;                 /* +0x22  itemown.owntype               */
     long mapnum;                  /* +0x23  itemown.mapnum                */
     long roomnum;                 /* +0x27  itemown.roomnum               */
     long monnum;                  /* +0x2B  itemown.monnum                */
     char userid[30];              /* +0x2F  itemown.userid                */
     char monname[30];             /* +0x4D  OWN_MONSTER: monster name     */
     struct itownnode *next;       /* +0x6B  next, ascending name order    */
};

struct rstknode {                  /* pending shop restock (LJNRSTK), 13   */
     long shopnum;                 /* +0x00  shop number                   */
     unsigned char slot;           /* +0x04  index into shop.items[]       */
     unsigned duedate;             /* +0x05  due date (DOS format)         */
     unsigned duetime;             /* +0x07  due time (DOS format)         */
     struct rstknode *next;        /* +0x09  next pending / next free      */
};

struct eviltimer {                 /* evil-point timer (LJNEVIL), 13       */
     int attacker;                 /* +0x00  usrnum who earned the points  */
     int victim;                   /* +0x02  usrnum attacked or robbed     */
     signed char rounds;           /* +0x04  rounds left                   */
     int points;                   /* +0x05  evil points granted           */
     unsigned flags;               /* +0x07  1 robbed, 2 type 2 (no star)  */
     struct eviltimer *next;       /* +0x09  next timer                    */
};

struct exitupd {                   /* delayed exit change (LJNEXITS), 15   */
     long room;                    /* +0x00  room (room.roomnum)           */
     long map;                     /* +0x04  map (room.mapnum)             */
     int exit;                     /* +0x08  exit index                    */
     unsigned char delay;          /* +0x0A  countdown, update ticks       */
     struct exitupd *next;         /* +0x0B  next queued / next free       */
};

struct autocmb {                   /* autocombat state per channel, 9      */
     int user;                     /* +0x00  target usrnum, -1 none        */
     unsigned monster;             /* +0x02  target active monster, 0xFFFF */
     int atktype;                  /* +0x04  5 normal, 4 backstab          */
     char casting;                 /* +0x06  nonzero: cast spellnum        */
     int spellnum;                 /* +0x07  spell to cast                 */
};

struct topentry {                  /* top-list entry, topten[100], 99      */
     char userid[30];              /* +0x00  user-id                       */
     char name[11];                /* +0x1E  first name                    */
     char lastname[19];            /* +0x29  last name                     */
     int classnum;                 /* +0x3C  class number, 0 = empty       */
     char gang[20];                /* +0x3E  gang name                     */
     unsigned long exphi;          /* +0x52  experience, billions          */
     unsigned long explo;          /* +0x56  experience, remainder         */
     char edited[7];               /* +0x5A  "EDITED" or ""                */
     int nrecs;                    /* +0x61  WCCUSERS records (entry 0)    */
};

struct mudaddon {                  /* register_mud_addon() block, 48       */
     int version;                  /* +0x00  interface version, must be 3  */
     char name[30];                /* +0x02  add-on title                  */
     void (*menudisplay)(void);    /* +0x20  adds menu lines (prf_menu)    */
     int (*menucommand)(void);     /* +0x24  menu input, !=0 = handled     */
     int (*userdesc)(int usrnum);  /* +0x28  display_user_desc hook/NULL   */
     void (*reloadini)(void);      /* +0x2C  INI settings reloaded         */
};

struct pubuser {                   /* retrieve_public_userinfo() result, 195 */
     char userid[30];              /* +0x00  user-id                       */
     char name[11];                /* +0x1E  first name                    */
     char lastname[19];            /* +0x29  last name                     */
     char title[20];               /* +0x3C  title                         */
     char gang[20];                /* +0x50  gang name                     */
     char race[30];                /* +0x64  race name                     */
     char classname[30];           /* +0x82  class name                    */
     int level;                    /* +0xA0  level                         */
     char *hairlen;                /* +0xA2  hair length text              */
     char *haircolor;              /* +0xA6  hair colour text              */
     char unk_0xAA;                /* +0xAA  player.unk_0x6cf              */
     char *eyecolor;               /* +0xAB  eye colour text               */
     char unk_0xAF;                /* +0xAF  player.unk_0x6d1              */
     char sex;                     /* +0xB0  'M' = male                    */
     char *reputation;             /* +0xB1  legal-level name              */
     int sesstime;                 /* +0xB5  copy of player.sesstime (inf) */
     long playtime;                /* +0xB7  minutes played                */
     unsigned lastdate;            /* +0xBB  copy of player.lastdate (inf) */
     int lives;                    /* +0xBD  lives                         */
     long wealth;                  /* +0xBF  carried wealth in copper      */
};

struct actcode {                   /* add-on code from WCCADDON.SYS, 12    */
     long addon;                   /* +0x00  add-on number                 */
     char *code;                   /* +0x04  code text (allocated)         */
     struct actcode *next;         /* +0x08  next code                     */
};

struct kick {                      /* module timer queue node (LJNBKGND), 12 */
     unsigned long when;           /* +0x00  due time                      */
     void (*rou)();                /* +0x04  routine to call               */
     struct kick *next;            /* +0x08  next node                     */
};

struct ganginv {                   /* pending gang invitation (LJNGANG), 26 */
     int unum;                     /* +0x00  invited channel               */
     char gang[20];                /* +0x02  gang name                     */
     struct ganginv *next;         /* +0x16  next invitation               */
};

struct bigexp {                    /* new_calc_exp_needed() result, 8      */
     unsigned long expbil;         /* +0x00  billions (14:1CD1 %lu%09lu)   */
     unsigned long exprem;         /* +0x04  remainder                     */
};

/* The next three are used only inside one object.  Their sizes are        */
/* CONFIRMED.  fighter and atkres are mapped from LJNCOMBT's code (its     */
/* prelude explains them); mapcell's map comes from LJNMAP's               */
/* process_room() and printmap().                                          */

struct fighter {                   /* one side of a melee round: the       */
                                   /* combat numbers of a player or a      */
                                   /* monster (LJNCOMBT), 562              */
     int av;                       /* +0x000  attack value, "AV"           */
     int dv;                       /* +0x002  defence value, "DV"          */
     int defalign;                 /* +0x004  defence vs foe's alignment   */
     int dr;                       /* +0x006  damage resistance x10, "DR"  */
     unsigned long expval;         /* +0x008  experience for beating it    */
     unsigned long energy;         /* +0x00C  energy per attack, "EU"      */
     int mindmg;                   /* +0x010  least damage of a hit, "D"   */
     int maxdmg;                   /* +0x012  most damage of a hit         */
     int dodge;                    /* +0x014  dodge chance, "DG"           */
     char unk_0x016[4];            /* +0x016  never referenced             */
     char hitverbs[3][82];         /* +0x01A  hit verb: actor/target/room  */
     char unk_0x110[7];            /* +0x110  never referenced             */
     char missverbs[3][82];        /* +0x117  miss verb, the same three    */
     char unk_0x20D[3];            /* +0x20D  never referenced             */
     char weapon[30];              /* +0x210  weapon name                  */
     int crit;                     /* +0x22E  critical hit chance %, "CR"  */
     int defmod;                   /* +0x230  "Defence Modifier"           */
};

struct atkres {                    /* calculate_attack() result: one       */
                                   /* blow of a melee round, 14            */
     int kind;                     /* +0x00  outcome, ATK_xxx (LJNCOMBT)   */
     int damage;                   /* +0x02  hit points to take            */
     int rolled;                   /* +0x04  damage rolled (shown)         */
     int poison;                   /* +0x06  poison given; always 0        */
     unsigned long exp;            /* +0x08  experience (defender expval)  */
     unsigned energy;              /* +0x0C  energy the blow costs         */
};

struct mapcell {                   /* one square of the sysop map, 65      */
     unsigned long roomnum;        /* +0x00  room drawn here, 0 = empty    */
     unsigned long exits[NDIRS];   /* +0x04  room.exits[], hidden ones 0   */
     int exittypes[NDIRS];         /* +0x2C  room.exittypes[] (EXIT_)      */
     char symbol;                  /* +0x40  room type letter, or '*'      */
};

struct actindex {                  /* in-memory action list entry, 32      */
     char name[30];                /* +0x00  action.name, no white space   */
     int targets;                  /* +0x1E  action.targets                */
};

/* struct saunam is completed by gcsp.h, which only the client/server      */
/* agent object (LJNMISC4) includes.  This keeps BC from warning about it  */
/* in every other object; it has no effect on the generated code.          */
#pragma warn -stu

/*--- variables shared between the files -----------------------------------*/

/* LJNUTIL (seg2, data seg35) */
extern char toopowerful;                    /* seg35:0002 */

/* LJNGAME (seg3, data seg36) */
extern char *mudver;                        /* seg36:0000 */
extern int maxnamelen;                      /* seg36:0008 */
extern char devmode;                        /* seg36:000A */
extern char recovflag;                      /* seg36:000B */
extern char subbbs;                         /* seg36:000C */
extern char *recbuf;                        /* seg36:000E */
extern struct player *userbuf;              /* seg36:0012 */
extern char arenasafe;                      /* seg36:001A */
extern int dbcorrupt;                       /* seg36:001C */
extern int nmonqref;                        /* seg36:001E */
extern struct monqref *monqref;             /* seg36:0020 */
extern struct usrflags *uflags;             /* seg36:002E */
extern struct usrstate *ustate;             /* seg36:0032 */
extern FILE *mudmb;                         /* seg36:0036 */
extern FILE *textmb;                        /* seg36:003A */
extern FILE *helpmb;                        /* seg36:003E */
extern BTVFILE *racebb;                     /* seg36:0042 */
extern BTVFILE *classbb;                    /* seg36:0046 */
extern BTVFILE *userbb;                     /* seg36:004A */
extern BTVFILE *roombb;                     /* seg36:004E */
extern BTVFILE *shopbb;                     /* seg36:0052 */
extern BTVFILE *itembb;                     /* seg36:0056 */
extern BTVFILE *itownbb;                    /* seg36:005A */
extern BTVFILE *spellbb;                    /* seg36:005E */
extern BTVFILE *knmonbb;                    /* seg36:0062 */
extern BTVFILE *acmonbb;                    /* seg36:0066 */
extern BTVFILE *bankbb;                     /* seg36:006A */
extern BTVFILE *msgbb;                      /* seg36:006E */
extern BTVFILE *gangbb;                     /* seg36:0072 */
extern BTVFILE *textbb;                     /* seg36:0076 */
extern BTVFILE *actbb;                      /* seg36:007A */
extern BTVFILE *vacnbb;                     /* seg36:007E */
extern int devlevel;                        /* seg36:0082 */
extern char demomode;                       /* seg36:0560 */
extern char demodated;                      /* seg36:0561 */
extern unsigned bootmin;                    /* seg36:0562 */
extern unsigned long cycflags;              /* seg36:056C */
extern int mudstt;                          /* seg36:0E0A */
extern int bbsvernum;                       /* seg36:0E0C */
extern unsigned char mappings[256];         /* seg36:0E0E */
extern char datapath[62];                   /* seg36:0F0E */
/*
LJNGAME.C defines topten and must not see this declaration first: BC
4.52 addresses a variable that was declared extern before its
uninitialised definition with "push SEG", but the original pushes DS
for topten in reload__wccmmud (3:0EF0), so in the original file topten
had no earlier extern declaration (datapath, pushed with SEG at 3:13EF,
did).  The LJNGAME prelude defines LJNGAME_C to leave this line out.
*/
#ifndef LJNGAME_C
extern struct topentry topten[100];         /* seg36:0F4E */
#endif

/* LJNTABLE (seg7, data seg39) */
extern int revdir[10];                      /* seg39:0000 */
extern char *dirnames[10];                  /* seg39:0014 */
extern char *dirnames2[10];                 /* seg39:003C */
extern char *dirnames3[10];                 /* seg39:0064 */
extern char *dirabbrs[10];                  /* seg39:008C */
extern char *exittypes[26];                 /* seg39:00B4 */
extern char *roomtypes[9];                  /* seg39:011C */
extern char *shoptypes[14];                 /* seg39:0140 */
extern char *montypes[40];                  /* seg39:0178 */
extern char *pronouns[3];                   /* seg39:0218 */
extern char *followtypes[5];                /* seg39:0224 */
extern char *alignments[8];                 /* seg39:0238 */
extern char *itemtypes[13];                 /* seg39:0258 */
extern char *materials[8];                  /* seg39:028C */
extern char *magerytypes[7];                /* seg39:02AC */
extern char *weapontypes[5];                /* seg39:02C8 */
extern char *armourtypes[11];               /* seg39:02DC */
extern char *weaponclasses[11];             /* seg39:0308 */
extern char *wornlocs[21];                  /* seg39:0334 */
extern char *coindescs[6];                  /* seg39:0388 */
extern char *currnames[6];                  /* seg39:03A0 */
extern char *currname1[7];                  /* seg39:03B8 */
extern char *objtypes[5];                   /* seg39:03D4 */
extern char *spelltypes[5];                 /* seg39:03E8 */
extern char *resisttypes[8];                /* seg39:03FC */
extern char *spelltargets[15];              /* seg39:041C */
extern char *haircolors[11];                /* seg39:0458 */
extern char *hairlengths[7];                /* seg39:0484 */
extern char *eyecolors[18];                 /* seg39:04A0 */
extern char *statnames[8];                  /* seg39:04E8 */
extern char *ganghouses[12];                /* seg39:0508 */

/* LJNBUFF (seg10, data seg42) */
extern int btvsaves;                        /* seg42:0002 */
extern struct bufcache knowncache;          /* seg42:0036 */
extern struct bufcache bankcache;           /* seg42:007C */
extern char recovering;                     /* seg42:00D6 */
extern char needrecov;                      /* seg42:00D7 */
extern int savereqs;                        /* seg42:00DE */

/* LJNGLOBL (no code, data seg43) */
extern int roombuf;                         /* seg43:0000 */
extern int itembuf;                         /* seg43:0002 */
extern int monsbuf;                         /* seg43:0004 */
extern int kmonsbuf;                        /* seg43:0006 */
extern int spelbuf;                         /* seg43:0008 */
extern int racebuf;                         /* seg43:000A */
extern int shopbuf;                         /* seg43:000C */
extern int classbuf;                        /* seg43:000E */
extern int bankbuf;                         /* seg43:0010 */
extern int messbuf;                         /* seg43:0012 */
extern int gangbuf;                         /* seg43:0014 */
extern int gamcrd;                          /* seg43:0016 */
extern int realcrd;                         /* seg43:0018 */
extern int freemin;                         /* seg43:001A */
extern int buftosav;                        /* seg43:001C */
extern int seccreate;                       /* seg43:0028 */
extern int secoth;                          /* seg43:002A */
extern int secbuff;                         /* seg43:002C */
extern int initflag;                        /* seg43:002E */
extern int minoth;                          /* seg43:0030 */
extern int secslow;                         /* seg43:0032 */
extern int secmed;                          /* seg43:0034 */
extern int secfast;                         /* seg43:0036 */
extern int newplrhp;                        /* seg43:0038 */
extern int newplrunk;                       /* seg43:003A */
extern int newplrenergy;                    /* seg43:003C */
extern int newplrval2;                      /* seg43:003E */
extern int trainlives;                      /* seg43:0040 */
extern char *usrcurnm;                      /* seg43:0042 */
extern int platperrunic;                    /* seg43:0046 */
extern int goldperplat;                     /* seg43:0048 */
extern int silvpergold;                     /* seg43:004A */
extern int copperpersilv;                   /* seg43:004C */
extern int deathhp;                         /* seg43:004E */
extern long startroom;                      /* seg43:0052 */
extern long reincroom;                      /* seg43:0056 */
extern long evilreincroom;                  /* seg43:005A */
extern long jailroom;                       /* seg43:005E */
extern int xtralvl;                         /* seg43:0062 */
extern int regenmins;                       /* seg43:0064 */
extern int gangexp;                         /* seg43:0066 */
extern char talkchar;                       /* seg43:0068 */
extern char yellchar;                       /* seg43:0069 */
extern long exemptitem1;                    /* seg43:006A */
extern long exemptitem2;                    /* seg43:006E */
extern long exemptitem3;                    /* seg43:0072 */
extern int smashrounds;                     /* seg43:0076 */
extern int smashpenalty;                    /* seg43:0078 */
extern int defchatrate;                     /* seg43:007A */
extern int secenergy;                       /* seg43:007C */
extern int licusers;                        /* seg43:007E */
extern int maxingame;                       /* seg43:0080 */
extern int maxtop;                          /* seg43:0082 */
extern char *invglo1;                       /* seg43:0084 */
extern char *invglo2;                       /* seg43:0088 */
extern char *invglo3;                       /* seg43:008C */
extern char *invglo4;                       /* seg43:0090 */
extern char *invglo5;                       /* seg43:0094 */
extern char *invglo6;                       /* seg43:0098 */
extern char *invglo7;                       /* seg43:009C */
extern char *invglo8;                       /* seg43:00A0 */
extern char *invglo9;                       /* seg43:00A4 */
extern char *invglo10;                      /* seg43:00A8 */
extern char punhup;                         /* seg43:00AC */
extern int evilkeep;                        /* seg43:00B0 */
extern char *mailuser;                      /* seg43:00B2 */
extern int profchek;                        /* seg43:00B6 */
extern int initrate;                        /* seg43:00B8 */
extern int pollrate;                        /* seg43:00BA */
extern int curpollrate;                     /* seg43:00BC */
extern char expinten;                       /* seg43:00BE */
extern int lvldiff;                         /* seg43:00C2 */
extern char demolvl;                        /* seg43:00C4 */
extern char minhuphp;                       /* seg43:00C5 */
extern char maxhuphp;                       /* seg43:00C6 */
extern char maxhupit;                       /* seg43:00C7 */
extern int inactive;                        /* seg43:00C8 */
extern char keepexp;                        /* seg43:00CA */
extern char lightevy;                       /* seg43:00CB */
extern char *sysopkey;                      /* seg43:00CC */
extern char *loankey;                       /* seg43:00D0 */
extern char *playkey;                       /* seg43:00D4 */
extern char *noplayky;                      /* seg43:00D8 */
extern char *savekey;                       /* seg43:00DC */
extern char *nodmokey;                      /* seg43:00E0 */
extern char *nokickey;                      /* seg43:00E4 */
extern char *gamopkey;                      /* seg43:00E8 */
extern char *auctkey;                       /* seg43:00EC */
extern char *gosskey;                       /* seg43:00F0 */
extern char *nopaykey;                      /* seg43:00F4 */
extern int gendergo;                        /* seg43:00F8 */
extern char enablawf;                       /* seg43:00FA */
extern int epcycle;                         /* seg43:00FC */
extern int epamount;                        /* seg43:00FE */
extern int maxepday;                        /* seg43:0100 */
extern int deluser;                         /* seg43:0106 */

/* LJNABIL (seg12, data seg45) */
extern char *abilnames[189];                /* seg45:0000 */

/* LJNACMB (seg15, data seg49) */
extern int atktype;                         /* seg49:0000 */
extern int atkmove;                         /* seg49:0002 */
extern char inautocmb;                      /* seg49:000C */
extern char autocasting;                    /* seg49:000D */

/* LJNEVIL (seg17, data seg52) */
extern char *legalcolors[8];                /* seg52:0004 */
extern char *legalnames[8];                 /* seg52:0024 */

/* LJNUPDT (seg21, data seg58) */
extern char upddbopen;                      /* seg58:0008 */
extern int purgemins;                       /* seg58:000A */
extern int purgedays;                       /* seg58:000C */
extern int purgeexp;                        /* seg58:000E */
extern char xrefdelete;                     /* seg58:004C */
extern char xrefitems;                      /* seg58:004D */

/* LJNMISC3 (seg24, data seg64) */
extern char vacavail;                       /* seg64:0000 */

/* LJNGLOB2 (no code, data seg65) */
extern char *clrtbl[40][4];                 /* seg65:0000 */
extern int maxclr;                          /* seg65:0280 */

/* LJNLOG (seg32, data seg76) */
extern int tracklim;                        /* seg76:0000 */
extern char exptopgang;                     /* seg76:0002 */
extern char updspeed;                       /* seg76:0003 */
extern char logsyscmds;                     /* seg76:0004 */
extern int racechgdur;                      /* seg76:0006 */
extern char classchg;                       /* seg76:0008 */
extern char tournament;                     /* seg76:0009 */
extern long maxbankbal;                     /* seg76:000A */
extern char blanklast;                      /* seg76:000E */
extern int logdeaths;                       /* seg76:0010 */
extern int codectwinks;                     /* seg76:0012 */
extern int kidgloves;                       /* seg76:0014 */
extern char mmlogfile[100];                 /* seg76:0080 */
extern char sysrstrooms[16];                /* seg76:00E4 */
extern char sysmapkey[16];                  /* seg76:00F4 */
extern char sysrptkey[16];                  /* seg76:0104 */
extern char sysgotokey[16];                 /* seg76:0114 */
extern char syslightkey[16];                /* seg76:0124 */
extern char sysstatkey[16];                 /* seg76:0134 */
extern char sysaddlifekey[16];              /* seg76:0144 */
extern char sysretrainkey[16];              /* seg76:0154 */
extern char sysalignkey[16];                /* seg76:0164 */
extern char syseditevilkey[16];             /* seg76:0174 */
extern char sysjailkey[16];                 /* seg76:0184 */
extern char sysspeakkey[16];                /* seg76:0194 */
extern char syslistuserkey[16];             /* seg76:01A4 */
extern char syslistlimkey[16];              /* seg76:01B4 */
extern char sysuserinfokey[16];             /* seg76:01C4 */
extern char syschangekey[16];               /* seg76:01D4 */
extern char sysbufferskey[16];              /* seg76:01E4 */
extern char systoptenkey[16];               /* seg76:01F4 */
extern char sysdisbandkey[16];              /* seg76:0204 */
extern char sysclrsuicidekey[16];           /* seg76:0214 */
extern char sysdisgangs[16];                /* seg76:0224 */
/*--- end of the shared variables -----------------------------------------*/

/*--- functions shared between the files -----------------------------------*/

/* LJNUTIL (seg2, data seg35) */
void EXPORT update_allowed_worn_items(struct player *p,int usrnum);
void convert_old_abilities(struct player *p);
int EXPORT load_player(int usrnum);
void EXPORT create_player(int usrnum);
long EXPORT calc_exp_needed(int level,int exp_mod);
void EXPORT add_experience(int usrnum,long exp,char verbose);
long get_user_room(int usrnum);
void set_user_location(int usrnum,long room,long map,char no_history);
char get_user_talk_fast(int usrnum);
void set_user_talk_fast(int usrnum,char fast);
long get_user_map(int usrnum);
char *get_user_name(int usrnum);
int set_user_race(int usrnum,int race);
int set_user_class(int usrnum,int class);
void set_user_channel(int usrnum,char channel);
char get_user_channel(int usrnum);
void set_user_statline(int usrnum,char mode);
void set_user_display_mode(char verbose,int usrnum);
char is_addon_activated(long addon);
char EXPORT drag_user(int usrnum,int draggee,int exit);
char EXPORT sneak(int usrnum,int exit);

char EXPORT
user_allowed_in_room(
int usrnum,
long room,
long map,
int from_type,
char look_only);

void EXPORT clear_search_flags(struct player *p,struct room *rm);
char *get_addon_name(long addon);
char EXPORT move_user(int usrnum,int exit,int how);
int EXPORT h_ljnsame(char *typed,char *name);
int EXPORT ljnsame(char *typed,char *name);

int EXPORT
add_monster_to_room(struct room *rm,long room,long map,long monster);

int EXPORT
take_monster_from_room(struct room *rm,long room,long map,long monster);

int EXPORT confirm_monster_in_room(long room,long map,long monster);
int EXPORT dispose_of_item_in_room(long room,long map,long item,int charges);
int EXPORT dispose_of_item_in_trail(long item,int charges,struct player *p);
int EXPORT check_kill_user(struct player *p,int usrnum);
void EXPORT roll_stats(int usrnum);
void EXPORT calculate_secondary_stats(int usrnum,int mode);

struct item * EXPORT
get_item_from_name(char *name,struct shop *shop,int *count);

struct item * EXPORT
get_shop_item_from_name(char *name,struct shop *shop,int *count);

struct spell * EXPORT get_spell_from_name(char *name);
char EXPORT add_spell_to_spellbook(int usrnum,int spell);
void EXPORT purge_spell_from_spellbook(struct player *p,int spell);

char EXPORT
add_item_to_inventory(int usrnum,long itemno,int charges,struct item *item);

char EXPORT
remove_item_from_inventory(
int usrnum,
long itemno,
int *charges,
struct player *p);

char EXPORT deduct_item_charge(int usrnum,struct item *item,int *charges);
char EXPORT shop_sells_item(struct shop *shop,struct item *item);
void EXPORT buy_item(long shop,char *name);
void EXPORT sell_item(long shop,char *name,char appraise);
char EXPORT user_is_wearing(int unum,long itemno);
char EXPORT wear_armour(int unum,char *name,struct item *item);
void EXPORT remove_armour(int unum,char *name,char force);

int EXPORT
add_item_to_room(long room,long map,long item,char hidden,int charges);

struct item * EXPORT
remove_item_from_room(long room,long map,char *name,char *hidden,int *charges);

long EXPORT deposit_gold(long bank,int unum,long amount);
long EXPORT withdraw_gold(long bankbook,int usrnum,long amount);
long EXPORT borrow_gold(long bankbook,int usrnum,long amount);
long EXPORT repay_gold(long bankbook,int usrnum,long amount);
int EXPORT match_string(char *str,char **table,char exact);
char *get_subject_pronoun_cap(int usrnum);
char *get_subject_pronoun(int usrnum);
char *get_object_pronoun(int usrnum);
char *get_possessive_pronoun(int usrnum);
int EXPORT dir_player_travelling_coord(int usrnum,long room,long map);
int EXPORT direction_player_travelling(int traveller,int viewer);
void EXPORT track_player(int target,int usrnum);
int EXPORT dir_monster_travelling_coord(long monster,long room,long map);
void EXPORT track_monster(unsigned monster,int usrnum);
void EXPORT remove_from_group(int usrnum);
void EXPORT stop_following(int leader,int follower);
int EXPORT get_user_number(char *name,char exact);
int EXPORT get_user_number_from_id(char *userid);
char EXPORT add_to_group(int usrnum,int member,char link_all);
void EXPORT change_user_rank(int usrnum,int rank);
void EXPORT add_delay(int usrnum,char delay);
char EXPORT delay_done(int usrnum);
void EXPORT build_kai_power_cache(void);
void EXPORT update_kai_powers(int usrnum);
char EXPORT train_level(int usrnum);
long EXPORT get_user_currency(int usrnum);
void EXPORT cleanup_currency(int usrnum);

long EXPORT
convert_currency(
unsigned long runic,
unsigned long platinum,
unsigned long gold,
unsigned long silver,
unsigned long copper);

char EXPORT
check_currency(
int usrnum,
long runic,
long platinum,
long gold,
long silver,
long copper);

char EXPORT
deduct_currency(
int usrnum,
long runic,
long platinum,
long gold,
long silver,
long copper,
char show);

int EXPORT get_light_level(int usrnum,struct player *p,char **description);
int EXPORT get_armour_rating(struct player *p,int *absorb);
long EXPORT get_coin_weight(int usrnum,struct player *p);
long EXPORT get_max_weight(int usrnum,struct player *p);
int EXPORT get_encumbrance_percent(int usrnum,struct player *p);
void EXPORT rob_user(int target,char *what);
void EXPORT rob_monster(unsigned monster,char *what);
char EXPORT user_can_use(struct player *p,struct item *item);
char EXPORT user_can_use_spell(struct player *p,struct spell *spell);
char EXPORT dismiss_users_angels(int usrnum);
char EXPORT user_being_dragged(int usrnum);
void EXPORT stop_dragging_user(int usrnum);
void EXPORT stop_users_exit(int usrnum);
void EXPORT search_for_hidden_exits(int usrnum,int attempt);
void EXPORT ask_monster_a_question(long monster,char *question);
char EXPORT monster_could_attack(int usrnum,struct player *p);
char EXPORT check_confusion(int usrnum,struct player *p);
void EXPORT cleanup_when_user_leaves(int usrnum);
char exit_is_available(struct player *p,int exit);

/* LJNGAME (seg3, data seg36) */
void EXPORT majormud_syscyc(void);
void EXPORT reload__wccmmud(void);
void EXPORT init__wccmmud(void);
void EXPORT ljngame_finrou(void);
void pace_automatic_update(long total);
void EXPORT ljngame_user_polling_routine(void);
void EXPORT ljngame_validate_name_polling(void);
int EXPORT ljngame_lonrou(void);
int EXPORT stat_amount_used(unsigned base,unsigned target);
char EXPORT find_user_name(char *name);
int EXPORT ljnvfy(int fldno,char *answer);
void EXPORT ljndun(int save);
void EXPORT edit_character_stats(char newchar);
void EXPORT end_release_note_listing(void);
char EXPORT invalid_global(void);
int EXPORT ljngame_sttrou(void);
void EXPORT handle_char_input(int unum);
void EXPORT ljngame_stsrou(void);
int EXPORT ljngame_injrou(void);
int EXPORT ljngame_lofrou(void);
void EXPORT ljngame_huprou(void);
void EXPORT ljngame_mcurou(void);
void EXPORT ljngame_dlarou(char *uid);
void EXPORT delete_offline_mmud_user(char *userid);
void EXPORT majormud_send_mail(char *to,char *subject,char *text);
void EXPORT internal_error(char *msg,int unum);
void EXPORT send_feedback_mail(int unum);
void update_sysop_status(int code);
char check_demo_days_left(void);
char check_demo_variant(void);
char is_bturno_listed(void);

/* LJNCMDS (seg4, data seg37) */
void EXPORT end_listing(void);
int EXPORT handle_commands(void);

/* LJNPARSE (seg5, data seg38) */
int EXPORT parse_command(int *cmd,char *word);
void EXPORT parse_p_command(int *cmd,char *word);
void EXPORT parse_r_command(int *cmd,char *word);
void EXPORT parse_s_command(int *cmd,char *word);
void EXPORT parse_t_command(int *cmd,char *word);
void EXPORT parse_u_command(int *cmd,char *word);
void EXPORT parse_w_command(int *cmd,char *word);

/* LJNBKGND (seg6, data seg38) */
void EXPORT init_emulation(void);
void EXPORT start_emulation(int unum);
void EXPORT stop_emulation(int unum);
void EXPORT show_current_emulations(void);
void EXPORT background_energy(void);
void EXPORT energy_update_character(int unum);
void EXPORT energy_update_monster(struct actmon *mon);
void EXPORT perform_random_event(int roll);
void EXPORT background_slow(void);
void EXPORT background_medium(void);
void EXPORT background_fast(void);
void EXPORT perform_kicks(void);
void EXPORT my_rtkick(int time,void (*rouptr)());
void EXPORT background_monster_create(void);
void EXPORT background_other(void);
void EXPORT background_save_buffers(void);
void EXPORT background_inactivity(void);
void EXPORT slow_update_characters(void);
void EXPORT medium_update_characters(void);
void EXPORT fast_update_characters(void);
void EXPORT slow_update_monsters(void);
void EXPORT slow_update_next_monster(void);
void EXPORT medium_update_monsters(void);
void EXPORT medium_update_next_monster(void);
void EXPORT fast_update_monsters(void);
void EXPORT fast_update_next_monster(void);
void EXPORT slow_update_monster(struct actmon *mon);
void EXPORT medium_update_monster(struct actmon *mon);
void EXPORT fast_update_monster(struct actmon *mon);
void EXPORT slow_update_character(int unum);
void EXPORT deduct_exempt_credits(int unum);
void EXPORT medium_update_character(int unum);
void EXPORT fast_update_character(int unum);
void EXPORT save_characters(void);
void EXPORT shuffle_mappings(void);

/* LJNTABLE (seg7, data seg39) */
char * EXPORT get_race_name(int racenum);
char * EXPORT get_class_name(int classnum);

/* LJNMONST (seg8, data seg40) */
long EXPORT get_unique_active_monster_number(void);

long EXPORT
calc_minutes_difference(
unsigned nowdate,
unsigned nowtime,
unsigned olddate,
unsigned oldtime);

char * EXPORT get_random_name(long textblk,char *defname);

long EXPORT
generate_monster(
long roomno,
long mapno,
int areatype,
long monnum,
unsigned minlevel,
unsigned maxlevel,
int owner,
char ally,
char force);

int EXPORT check_kill_monster(struct actmon *mon,int usrnum);
char EXPORT move_monster(long monnum,int dir,int usrnum,char follow);

void EXPORT
monster_display_spell_success(
int usrnum,
struct spell *spell,
struct actmon *mon,
char *tgtname,
int damage);

int EXPORT
monster_add_cast_spell_to_user(
int usrnum,
int spellnum,
int duration,
int effect,
struct spell *spell,
struct actmon *mon,
char extend);

int EXPORT
monster_count_valid_targets(
struct spell *spell,
struct actmon *mon,
int *nhit,
int *nmiss);

char EXPORT
monster_add_duration_spell_to_ro(
struct spell *spell,
int value,
struct actmon *mon);

void EXPORT monster_update_room_users_stats(void);

int EXPORT
monster_cast_area(
struct actmon *mon,
struct monster *km,
int slot,
int spellnum,
int level);

int EXPORT
monster_cast(
struct actmon *mon,
struct monster *km,
int slot,
int usrnum,
struct player *plr,
int spellnum);

char EXPORT
monster_rob_user(
struct actmon *mon,
struct monster *km,
int slot,
int usrnum,
struct player *plr);

void EXPORT
handle_following_monsters(int usrnum,long mapno,long roomno,int dir);

char EXPORT give_monsters_a_free_attack(int usrnum);
char EXPORT check_monster_confusion(struct actmon *mon);
void remove_active_monster(struct actmon *mon,int settime);

void
monster_cast_random_spell(
struct monster *km,
struct actmon *mon,
int usrnum,
struct player *plr);

char
user_can_hit_monster(struct player *plr,struct actmon *mon,struct monster *km);

char
spell_can_hit_monster(
struct actmon *mon,
struct monster *km,
struct spell *spell);

int build_free_monster_list(long lastnum);
void dump_active_monster_stats(void);

/* LJNCOMBT (seg9, data seg41) */

long EXPORT
compute_energy_used(
int maxenergy,
int combat,
int level,
int speed,
int agility,
int extra);

char EXPORT
move_player_to_fighter(struct player *plr,struct fighter *ftr,char style);

char EXPORT is_weapon_too_fast_for_user(struct player *plr);
void EXPORT display_attack_values(int unum);

char EXPORT
move_monster_to_fighter(
struct actmon *mon,
struct fighter *ftr,
int attack,
char style);

struct atkres * EXPORT
calculate_attack(struct fighter *atk,struct fighter *def);

char * EXPORT get_damage_descriptor(int damage);
int EXPORT attack_user_user(int usrnum,long target,char announce);
int EXPORT attack_user_monster(int usrnum,long monnum);
int EXPORT attack_monster_user(long monnum,int usrnum);
int EXPORT attack_monster_monster(long attacker,long target);

/* LJNBUFF (seg10, data seg42) */
void EXPORT display_recovery_mode_status(void);
void EXPORT reinitialize_buffers(int rate,char recover);
void EXPORT preload_and_generate_buffers(void);
unsigned long EXPORT get_last_item_number(void);
unsigned long EXPORT get_last_known_monster_number(void);
unsigned long EXPORT get_last_room_number(void);
unsigned EXPORT get_last_spell_number(void);
unsigned long EXPORT get_last_active_monster_number(void);
void EXPORT clear_statistics(void);
void EXPORT display_buffer_statistics(void);
void EXPORT clear_room(int slot);
void EXPORT clear_player(int unum);
void EXPORT clear_item(int slot);
void EXPORT clear_monster(int slot);
void EXPORT clear_known_monster(int slot);
void EXPORT clear_spell(int slot);
void EXPORT clear_class(int slot);
void EXPORT clear_race(int slot);
void EXPORT clear_shop(int slot);
void EXPORT clear_bankbook(int slot);
void EXPORT clear_message(int slot);
void EXPORT clear_gang(int slot);
void EXPORT clear_players_to_null(void);
void EXPORT clear_rooms_to_null(void);
void EXPORT clear_items_to_null(void);
void EXPORT clear_monsters_to_null(void);
void EXPORT clear_known_monsters_to_null(void);
void EXPORT clear_spells_to_null(void);
void EXPORT clear_classes_to_null(void);
void EXPORT clear_races_to_null(void);
void EXPORT clear_shops_to_null(void);
void EXPORT clear_bankbooks_to_null(void);
void EXPORT clear_messages_to_null(void);
void EXPORT clear_gangs_to_null(void);
void EXPORT allocate_buffers(void);
void EXPORT save_next_buffer(void);
void EXPORT save_buffers(int maxsave);
struct room * EXPORT mem_get_room(int slot);
char EXPORT save_room_from_buffer(int slot);

struct room * EXPORT
load_room_into_buffer(unsigned long mapnum,unsigned long roomnum,int slot);

struct room * EXPORT get_room_data(unsigned long roomnum,unsigned long mapnum);
struct player * EXPORT get_player(int unum);
struct item * EXPORT mem_get_item(int slot);
char EXPORT save_item_from_buffer(int slot);
struct item * EXPORT load_item_into_buffer(unsigned long itemnum,int slot);
struct item * EXPORT get_item_data(unsigned long itemnum);
struct actmon * EXPORT mem_get_monster(int slot);
char EXPORT save_monster_from_buffer(int slot);
struct actmon * EXPORT load_monster_into_buffer(unsigned long monnum,int slot);
struct actmon * EXPORT get_monster_data(unsigned long monnum);
int EXPORT delete_monster(unsigned long monnum);
unsigned long EXPORT find_monster_in_memory(char *name);
void dump_active_monsters(void);
struct monster * EXPORT mem_get_known_monster(int slot);
char EXPORT save_known_monster_from_buffer(int slot);

struct monster * EXPORT
load_known_monster_into_buffer(unsigned long monnum,int slot);

struct monster * EXPORT get_known_monster_data(unsigned long monnum);
struct spell * EXPORT mem_get_spell(int slot);
char EXPORT save_spell_from_buffer(int slot);
struct spell * EXPORT load_spell_into_buffer(unsigned spellnum,int slot);
struct spell * EXPORT get_spell_data(unsigned spellnum);
struct class * EXPORT mem_get_class(int slot);
char EXPORT save_class_from_buffer(int slot);
struct class * EXPORT load_class_into_buffer(unsigned classnum,int slot);
struct class * EXPORT get_class_data(unsigned classnum);
struct race * EXPORT mem_get_race(int slot);
char EXPORT save_race_from_buffer(int slot);
struct race * EXPORT load_race_into_buffer(unsigned racenum,int slot);
struct race * EXPORT get_race_data(unsigned racenum);
struct shop * EXPORT mem_get_shop(int slot);
char EXPORT save_shop_from_buffer(int slot);
struct shop * EXPORT load_shop_into_buffer(unsigned long shopnum,int slot);
struct shop * EXPORT get_shop_data(unsigned long shopnum);
struct bankbook * EXPORT mem_get_bankbook(int slot);
char EXPORT save_bankbook_from_buffer(int slot);

struct bankbook * EXPORT
load_bankbook_into_buffer(char *name,unsigned long shopnum,int slot);

struct bankbook * EXPORT get_bankbook_data(char *name,unsigned long shopnum);
void EXPORT remove_users_bankbooks(int unum);
void EXPORT delete_users_bankbooks(char *name);
void EXPORT display_users_bankbooks(int unum);
unsigned long EXPORT get_users_bankbook_balance(int unum);
struct mudmsg * EXPORT mem_get_message(int slot);
char EXPORT save_message_from_buffer(int slot);
struct mudmsg * EXPORT load_message_into_buffer(unsigned long msgnum,int slot);
struct mudmsg * EXPORT get_message_data(unsigned long msgnum);
struct textblk *allocate_text_block(void);
void free_text_block(struct textblk *blk);
char EXPORT get_text_block(unsigned long textid,int seq,struct textblk *blk);
struct gang * EXPORT mem_get_gang(int slot);
char EXPORT save_gang_from_buffer(int slot);
struct gang * EXPORT load_gang_into_buffer(char *name,int slot);
struct gang * EXPORT get_gang_data(char *name);
void EXPORT display_top_gangs(int count);

/* LJNDISP (seg11, data seg44) */
void EXPORT prf_wait_cycle(void);
void EXPORT display_only_topten(void);
void EXPORT display_next_topten(struct topentry *top);
void EXPORT display_topten(int count,struct topentry *top);
void EXPORT display_top_gang_header(void);
void EXPORT display_a_top_gang(struct gang *gang,int rank);
void EXPORT display_next_topten_gang(void);
void EXPORT show_status(int usernum);
void EXPORT show_health(int usernum);
void EXPORT display_class_list(char brief);
void EXPORT display_race_list(char brief);
void EXPORT display_list_of_limited_items(void);
void EXPORT display_new_list_of_limited_item(void);
void EXPORT display_list_of_all_items(void);
void EXPORT display_list_of_all_active_monst(unsigned first,unsigned max);
void EXPORT display_list_of_all_known_monste(void);
void EXPORT display_list_of_all_spells(void);
char EXPORT secret_visible_exit(struct room *room,int exitnum);
char EXPORT visible_exit(struct room *room,int exitnum);
void EXPORT display_visible_exits(int usernum,struct room *room,char send);

void EXPORT
display_items_in_room(int usernum,struct room *room,char send,char search);

void EXPORT
display_entry_movement(
long exitnum,
unsigned long roomnum,
unsigned long mapnum);

void EXPORT display_movement(struct player *plr,struct room *room,int exitnum);
int EXPORT display_users_hidden_in_room(int usernum,struct player *plr);

void EXPORT
display_room_desc(
int usernum,
char longdesc,
char skipmove,
int fromexit,
int unused);

void EXPORT display_conversion_rates(int usernum);
void EXPORT display_long_room_desc(struct room *room);
void EXPORT display_user_desc(long usernum);
void EXPORT display_monster_desc(unsigned long monnum);
void EXPORT display_desc_from_file(char *filename,char *prefix,char once);
void EXPORT display_item_desc(unsigned long itemnum);
void EXPORT display_inventory_items(int usernum);
void EXPORT display_shop_items(unsigned long shopnum,int usernum);
void EXPORT display_scan_of_users(char mode);
void EXPORT display_users_keys(int usernum);
int EXPORT sort_spell_list(struct player *plr);
void EXPORT display_users_spells(int usernum,int cmd);
void EXPORT display_profile(int usernum);
void EXPORT display_bank_balance(unsigned long shopnum,int usernum);
void EXPORT display_spell_desc(unsigned long spellnum);
void EXPORT display_party(int usernum);
char EXPORT display_coin_description(int usernum,char *word);
char EXPORT display_item_in_shop(int usernum,char *itemname);
void EXPORT display_hidden_exit_status(unsigned long flags);
long EXPORT display_long_text(long textnum,char *arg);

long EXPORT
display_long_text_to_room(
unsigned long roomnum,
unsigned long mapnum,
long textnum,
char *arg);

void EXPORT display_online_gang_members(char *gangname,int usernum);
void EXPORT display_gang_members(char *gangname,int usernum);
void display_next_gang_member(void);

void EXPORT
display_debug_room_stats(
unsigned long roomnum,
unsigned long mapnum,
int usernum);

void knock_out_user(int usernum,struct player *plr);
int display_user_money(int usernum,struct player *plr);
void EXPORT display_sysop_user_report(int usernum,int mode,char *filter);
void EXPORT display_next_reported_user(void);
char EXPORT display_protected_reason(struct player *plr);
void display_user_abilities(int usernum);

/* LJNABIL (seg12, data seg45) */

int EXPORT
get_user_ability_value(
int ability,
int usernum,
struct player *plr,
int ability2,
int *value2);

char EXPORT user_has_ability(int ability,int usernum,struct player *plr);

int EXPORT
get_monster_ability_value(
int ability,
unsigned long monnum,
struct actmon *mon,
struct monster *known);

char EXPORT
monster_has_ability(
int ability,
unsigned monnum,
struct actmon *mon,
struct monster *known);

int EXPORT
get_item_ability_value(int ability,unsigned long itemnum,struct item *item);

char EXPORT
item_has_ability(int ability,unsigned long itemnum,struct item *item);

int EXPORT
get_spell_ability_value(int ability,unsigned spellnum,struct spell *spell);

int EXPORT
spell_has_ability(int ability,unsigned spellnum,struct spell *spell);

void EXPORT
update_dynamic_with_ability(struct player *plr,int ability,int value);

void EXPORT negate_dynamic_with_ability(struct player *plr,int ability);
void EXPORT update_dynamic_stats(struct player *plr);

/* LJNSPELL (seg13, data seg46) */
void EXPORT clear_spell_told_flags(void);
char user_item_resists_spell(struct player *plr,unsigned spellnum);

void EXPORT
display_spell_success(
int casternum,
int targetnum,
struct spell *spell,
struct player *caster,
char *targetname,
int amount);

int EXPORT
add_cast_spell_to_user(
int usernum,
unsigned spellnum,
int duration,
int power,
struct spell *spell,
int casternum,
struct player *caster,
char renew);

int EXPORT
add_cast_spell_to_monster(
unsigned long monnum,
unsigned spellnum,
int duration,
int power,
struct spell *spell,
int casternum,
struct player *caster);

char EXPORT
is_valid_target(
struct spell *spell,
struct player *caster,
struct player *target,
int casternum,
int targetnum,
char *evil);

char EXPORT
is_valid_monster_target(
struct spell *spell,
struct player *caster,
unsigned long monnum,
char *evil,
int unused);

int EXPORT
count_valid_targets(
struct spell *spell,
struct player *caster,
int *nplayers,
int *nmonsters,
int casternum,
char *flags);

int EXPORT get_spell_random_modifier(struct spell *spell,struct player *plr);

void EXPORT
add_duration_spell_to_room(struct spell *spell,int power,int casternum);

char EXPORT
add_evil_warnings_to_room(struct spell *spell,int casternum,char evil);

void EXPORT update_room_users_stats(struct spell *spell,int casternum);
void EXPORT silly_spell(int usernum,struct spell *spell,char targtype);
void terminate_user_poison_spell(int usernum,struct player *plr);
char EXPORT cast_no_target(struct spell *spell,int casternum,char mode);

char EXPORT
cast_user_target(
struct spell *spell,
int casternum,
long targetnum,
char manual,
char flag);

char EXPORT
cast_monster_target(
struct spell *spell,
int casternum,
unsigned long monnum,
char manual);

char EXPORT
cast_item_target(
struct spell *spell,
int casternum,
unsigned long itemnum,
char manual);

void EXPORT
perform_routine_spell_player_upk(
int usernum,
struct player *plr,
struct spell *spell,
int power);

void EXPORT
perform_spell_termination_player(
int usernum,
struct player *plr,
struct spell *spell,
int power,
char chain);

void EXPORT
perform_routine_spell_monster_up(
struct actmon *mon,
struct spell *spell,
int power);

void EXPORT
perform_spell_termination_monste(
struct actmon *mon,
struct spell *spell,
int power);

unsigned EXPORT get_spell_match_type(struct spell *spell);

/* LJNUSE (seg14, data seg47) */
char EXPORT use_no_target(struct item *item,int usrnum,int dir);

char EXPORT
use_player_target(struct item *item,int usrnum,long target,int dir);

char EXPORT
use_monster_target(struct item *item,int usrnum,long target,int dir);

char EXPORT use_item_target(struct item *item,int usrnum,long target,int dir);
char EXPORT use_spell_target(struct item *item,int usrnum,long target,int dir);

void EXPORT
equip_apply_item_abilities(int usrnum,struct player *plr,struct item *item);

void EXPORT
unequip_apply_item_abilities(int usrnum,struct player *plr,struct item *item);

char EXPORT remove_logical_from_user(struct item *item,char *userid);
char EXPORT remove_logical_from_room(struct item *item,long map,long room);
char EXPORT remove_logical_from_monster(struct item *item,long actnum);
char EXPORT add_logical_to_user(struct item *item,char *userid);
char EXPORT add_logical_to_room(struct item *item,long map,long room);
char EXPORT add_logical_to_monster(struct item *item,long actnum);

/* LJNHELP (seg14, data seg48) */
void EXPORT help_text(char *topic);

/* LJNACMB (seg15, data seg49) */
void EXPORT clear_autocombat_info(int unum);
void EXPORT clear_backstab_attack_type(int unum);
void EXPORT display_autocombat_broken(int unum,char toroom);
char EXPORT is_inside_autocombat(int unum);
char EXPORT is_combatting_user(int unum,int target);
char EXPORT is_combatting_monster(int unum,long monnum);
char EXPORT is_being_attacked(int unum);
char EXPORT is_in_pvp_combat(int unum);
char EXPORT attacker_is_in_same_room(int unum);
long EXPORT match_combat_target(int unum,char *name,int *type);
int EXPORT get_my_attack_type(int unum);
int EXPORT attacker_type(int unum);
void EXPORT validate_auto_combat(int unum);
char EXPORT restart_autocombat(int unum,char spell);
void EXPORT init_autocombat(void);
void EXPORT do_autocombat(void);
char EXPORT do_autocombat_for_user(int unum);

void EXPORT
engage_autocombat(
int unum,
int target_usr,
unsigned target_mon,
char spell,
int spellnum);

void EXPORT kill_autocombat(int unum,char reset);
void EXPORT kill_autocombat_against(int target_usr);
void EXPORT kill_autocombat_against_monster(long monnum);

void EXPORT
distribute_experience(
int unum,
unsigned long exp,
int target_usr,
long target_mon,
long room,
long map);

void do_charmed_monster_combat(int unum,struct actmon *mon);
void do_backstab_autocombat(void);

/* LJNMAP (seg16, data seg50) */
void EXPORT process_room(long room,signed char x,signed char y);

void EXPORT
printmap(
long room,
long map,
char *mapfile,
char numbers,
signed char width,
signed char height);

/* LJNMISC1 (seg16, data seg51) */
void decode_text_block(struct textblk *tb);
char check_activation_code(char *code,int product);
void free_addon_sys(void);
char match_addon_sys_text(char *str,long key);

/* LJNEVIL (seg17, data seg52) */
char EXPORT get_legal_level(int evilpts);
void EXPORT remove_single_timer(int attacker,int victim);
char EXPORT should_give_evil(int attacker,int victim);

char EXPORT
add_evil_points(
int attacker,
int victim,
int points,
signed char ticks,
char kind);

char EXPORT already_evil(int attacker,int victim);
char EXPORT evil_for_robbing(int attacker,int victim);
char EXPORT display_evil_star(int attacker,int victim);

void EXPORT
add_evil_timer(int attacker,int victim,signed char ticks,int points,char kind);

void EXPORT decrement_evil_timers(int attacker);
void EXPORT display_evil_timers(struct player *plr,int attacker);
void EXPORT save_evil_points(int unum);
void EXPORT delete_evil_points(char *userid);
int EXPORT get_saved_evil_points(char *userid);
void EXPORT clear_evil_points_routine(void);
char EXPORT begin_clearing_evil_points(void);
char EXPORT attempt_to_forgive(int attacker,int victim);
char EXPORT is_in_retaliation(int unum);

/* LJNEXITS (seg17, data seg53) */
void EXPORT background_update_exits(void);
void EXPORT add_exit_to_list(long room,long map,int dir,int ticks);

/* LJNPEND (seg18, data seg54) */
int EXPORT execute_input(char queued);
char EXPORT commands_pending(int unum);
void EXPORT cleanup_pending_commands(int unum);
void EXPORT execute_pending_command(int unum);
void EXPORT add_delayed_command(void);

/* LJNCMDA (seg19, data seg55) */
int EXPORT cmd_any_attack(struct player *p,int cmd);
int EXPORT cmd_attack(struct player *p,int cmd);
int EXPORT cmd_backstab(struct player *p,int cmd);
int EXPORT cmd_killblow(struct player *p,int cmd);
int EXPORT cmd_smash(struct player *p,int cmd);
int EXPORT cmd_bash(struct player *p,int cmd);
int EXPORT cmd_jumpkick(struct player *p,int cmd);
int EXPORT cmd_kick(struct player *p,int cmd);
int EXPORT cmd_punch(struct player *p,int cmd);
int EXPORT cmd_look(struct player *p,int cmd);
int EXPORT cmd_track(struct player *p,int cmd);
int EXPORT cmd_tame(struct player *p,int cmd);
int EXPORT cmd_mesmerize(struct player *p,int cmd);
int EXPORT cmd_rob(struct player *p,int cmd);
int EXPORT cmd_stock(struct player *p,int cmd);
int EXPORT cmd_unstock(struct player *p,int cmd);
int EXPORT cmd_markup(struct player *p,int cmd);
int EXPORT cmd_list(struct player *p,int cmd);
int EXPORT cmd_buy(struct player *p,int cmd);
int EXPORT cmd_sell(struct player *p,int cmd);
int EXPORT cmd_leave(struct player *p,int cmd);
int EXPORT cmd_follow(struct player *p,int cmd);
int EXPORT cmd_identity(struct player *p,int cmd);
int EXPORT cmd_join(struct player *p,int cmd);
int EXPORT cmd_broadcast(struct player *p,int cmd);
int EXPORT cmd_guard(struct player *p,int cmd);
int EXPORT cmd_sneak(struct player *p,int cmd);
int EXPORT cmd_picklock(struct player *p,int cmd);
int EXPORT cmd_search(struct player *p,int cmd);
int EXPORT cmd_open(struct player *p,int cmd);
int EXPORT cmd_close(struct player *p,int cmd);
int EXPORT cmd_drag(struct player *p,int cmd);
int EXPORT cmd_invite(struct player *p,int cmd);
int EXPORT cmd_uninvite(struct player *p,int cmd);
int EXPORT cmd_train(struct player *p,int cmd);
int EXPORT cmd_whisper(struct player *p,int cmd);
int EXPORT cmd_direct_message(struct player *p,int cmd);
int EXPORT cmd_lock(struct player *p,int cmd);
int EXPORT cmd_map(struct player *p,int cmd);
int EXPORT cmd_create(struct player *p,int cmd);
int EXPORT cmd_aid(struct player *p,int cmd);
int EXPORT cmd_ask(struct player *p,int cmd);
int EXPORT cmd_greet(struct player *p,int cmd);
int EXPORT cmd_forgive(struct player *p,int cmd);
int EXPORT cmd_broadgang(struct player *p,int cmd);
int EXPORT cmd_disband(struct player *p,int cmd);
int EXPORT cmd_topten(struct player *p,int cmd);
int EXPORT cmd_set(struct player *p,int cmd);
int EXPORT cmd_experience(struct player *p,int cmd);
int EXPORT cmd_share(struct player *p,int cmd);
int EXPORT cmd_promote(struct player *p,int cmd);
int EXPORT cmd_demote(struct player *p,int cmd);

/* LJNRSTK (seg20, data seg56) */
void EXPORT check_initiate_restocking(long shop);
void EXPORT restock_items(void);
void EXPORT display_all_restocking_required(long shop);

/* LJNMISC2 (seg20, data seg57) */
char *make_activation_code(char *s,int n);
char *make_tcpip_code(char *bturno,char *text,char *part);
char *make_addon_code(char *bturno,long addon,char *key);

/* LJNUPDT (seg21, data seg58) */
void EXPORT update_polling_routine(void);
void EXPORT close_update_db(void);
void EXPORT automatic_update_polling_routine(void);
char EXPORT begin_updating(char *filename);
char EXPORT check_begin_updating(char *filename);
char EXPORT refresh_search_active(struct item *item);
char EXPORT refresh_search_rooms(struct item *item);
char EXPORT refresh_search_users(struct item *item);
char EXPORT refresh_search_none(struct item *item);
void EXPORT refresh_items_polling_routine(void);
void EXPORT begin_refreshing_limited_items(char mode);
void EXPORT xref_users_polling_routine(void);
void reset_user_check_key(void);
void EXPORT xref_users_items_polling_routine(void);
void EXPORT begin_user_xref(void);
void EXPORT begin_user_item_xref(void);
void EXPORT load_monster_quickreferences(void);

/* LJNGANG (seg22, data seg59) */
char EXPORT invite_to_gang(int unum,char *gangname);
void EXPORT clear_gang_invitations(int unum,char *gangname);
char EXPORT remove_from_gang(int unum,char *gangname);
char EXPORT remove_offline_user_from_gang(char *name,char *gangname);
void EXPORT join_gang(int unum,char *gangname);

/* LJNACTS (seg22, data seg60) */
void EXPORT initialize_ljngame_actions(void);
void EXPORT display_list_of_actions(void);
int EXPORT find_mud_action(char *word,struct action *act);
int EXPORT handle_ljn_actions(void);

/* LJNCMDB (seg23, data seg61) */
int EXPORT cmd_use(struct player *plr,int cmd);
int EXPORT cmd_cast(struct player *plr,int cmd,int argbase);
int EXPORT cmd_quit(struct player *plr);
int EXPORT cmd_get(struct player *plr,int cmd);
int EXPORT cmd_sysop(struct player *plr,int cmd);
int EXPORT cmd_drop(struct player *plr,int cmd);
int EXPORT cmd_hide(struct player *plr,int cmd);
int EXPORT cmd_light(struct player *plr,int cmd);
int EXPORT cmd_eat(struct player *plr,int cmd);
int EXPORT cmd_drink(struct player *plr,int cmd);
int EXPORT cmd_give(struct player *plr,int cmd);
int EXPORT cmd_equip(struct player *plr,int cmd);
int EXPORT cmd_deposit(struct player *plr,int cmd);
int EXPORT cmd_withdraw(struct player *plr,int cmd);
int EXPORT cmd_borrow(struct player *plr,int cmd);
int EXPORT cmd_repay(struct player *plr,int cmd);
int EXPORT cmd_bankbook(struct player *plr,int cmd);
int EXPORT cmd_move(struct player *plr,int cmd);
int EXPORT cmd_disarm(struct player *plr);
int EXPORT cmd_suicide(struct player *plr,int cmd);
int EXPORT cmd_gossip(struct player *plr,int cmd);
int EXPORT cmd_auction(struct player *plr,int cmd);
int EXPORT cmd_appraise(struct player *plr,int cmd);
int EXPORT cmd_global(struct player *plr,int cmd);
int EXPORT cmd_purge(struct player *plr,int cmd);

/* LJNMULT (seg24, data seg62) */
void EXPORT reset_multiple_options(void);
int EXPORT add_multiple_option(char *name);
int EXPORT terminate_multiple_matches(char discard);

/* LJNTELL (seg24, data seg63) */
int EXPORT tell_group(char group,int except_unum);
int EXPORT tell_gang(char *gangname,int unum);

int EXPORT
tell_game(int except_unum,unsigned mask,char prompt,unsigned char sound);

int EXPORT
tell_room(
long map,
long room,
int except_unum1,
int except_unum2,
unsigned char noise,
char tell_blind,
char prompt,
unsigned char sound);

void EXPORT cleanup_data_for_cs(char *text);
int EXPORT tell_user(int unum);

/* LJNMISC3 (seg24, data seg64) */
void init_vacation_module(void);
void display_vacation_menu(void);
void handle_vacation_input(void);

/* LJNSUPP (seg25, data seg66) */
char user_is_in_game(int unum);
char user_is_in_module(int unum);
void rebuild_user_list(void);
void reset_room_monster_gen(long room,long map,char area);
char EXPORT item_is_in_stock(long itemnum,struct shop *shop);
char * EXPORT proper_currency_name(long amount,int type);
char EXPORT can_see(int unum,struct player *plr,int *light,char **lightdesc);
char EXPORT can_sneak(int unum);
char user_ip_is_authorized(int unum);
void send_screen_start_code(int unum);
void send_screen_end_code(int unum);
char move_room_contents(long from_room,long map,long to_room);
char erase_item_from_room(long room,long map,long itemnum);
int dos_time_to_minutes(unsigned dostime);
unsigned minutes_to_dos_time(unsigned minutes);

char
pvp_level_range_ok(
struct player *attacker,
struct player *victim,
int attacker_unum,
int victim_unum);

void call_fu_pause_vars(void);
void call_fu_unpause_vars(void);
char add_user_ability(struct player *plr,int ability,int amount);
void run_room_exit_action(struct room *rm,long msgnum,int actnum,int exitnum);
int is_valid_class(int classnum);
int is_valid_race(int racenum);
int check_database_problem(void);
int calc_hide_sneak_chance(struct player *plr,int maxchance,int except_unum);
void perform_sysop_text_block(int unum);
char EXPORT can_user_change_race(char *userid,int *cost);
char EXPORT one_time_race_change(char *userid,int race);
char EXPORT one_time_class_change(char *userid,int classnum);

char * EXPORT
get_component_string(char *text,unsigned char which,unsigned char *chosen);

void open_door_by_force(struct room *rm,int exit,int unum);
int EXPORT share_currency(int unum,int amount,int type,char in_room);
char *get_class_title(int classnum,int level,char sex);
char EXPORT ready_weapon(int unum,char *name,struct item *item);
void EXPORT save_player(int unum);
void EXPORT delete_player(int unum);
int EXPORT find_player(char *charname);
void start_screen_mode(int unum);
void end_screen_mode(int unum);

/* LJNMISC4 (seg26, data seg67) */
void register_mud_agent(void);
void mud_agent_read(int direction,struct saunam *dpknam);
void mud_agent_write(struct saunam *dpknam,unsigned length,void *value);
void mud_agent_xferdone(void);
void mud_agent_abort(void);

/* LJNSPEC (seg27, data seg68) */
char EXPORT perform_matched_action(int usrnum,char *line);
char EXPORT perform_special_command(int usrnum,long textid);
char EXPORT perform_text_block_as_special_co(int usrnum,long textid);

/* LJNPERM (seg28, data seg69) */
void EXPORT save_permanent_info(int unum,char keepsome);
void EXPORT delete_permanent_info(struct player *plr);
char EXPORT update_user_with_permanent_info(struct player *plr);
void load_permanent_statline(struct player *plr);
void EXPORT clear_permanent_routine(void);
char EXPORT begin_clearing_permanent_info(void);

/* LJNBULL (seg28, data seg70) */
void EXPORT display_sysop_bulletin(void);
int EXPORT sysop_bulletin_done(int quitex);
void EXPORT edit_sysop_bulletin(void);

/* LJNPRMPT (seg29, data seg71) */
void EXPORT prf_menu(int usrnum);
char * EXPORT get_hp_colour(int hp,int maxhp,int scheme);

char * EXPORT
substitute_string(char *tmpl,struct player *plr,int usrnum,char *title);

void EXPORT prf_custom_statline(char *tmpl,struct player *plr,int usrnum);
void EXPORT prf_prompt(int usrnum);
void EXPORT deposit_gangleaders_account(struct shop *shop,long amount);
struct bigexp * EXPORT new_calc_exp_needed(int level,int modifier);
void EXPORT restructure_experience(struct player *plr);

/* LJNMISC5 (seg30, data seg72) */
char EXPORT wildcard_match(char *patterns,char *text);
int EXPORT pick_valid_random_direction(long map,long room);
int EXPORT commit_suicide(int usrnum);
void EXPORT update_weight_carried(struct player *plr,int usrnum);
void EXPORT add_quest_exp(int usrnum,unsigned long exp,char show);

/* LJNADDON (seg30, data seg73) */
int EXPORT register_mud_addon(struct mudaddon *addon);
int EXPORT addon_adding_life_to_user(int usrnum);
int EXPORT retrieve_public_usrnum_userinfo(int usrnum,struct pubuser *info);
int EXPORT retrieve_public_userinfo(char *name,struct pubuser *info);
int EXPORT addon_adjust_user_wealth(int usrnum,long amount);
char * EXPORT get_mud_ini_value(char *key);
void call_addon_menu_hooks(void);
int call_addon_command_hooks(void);
void call_addon_ini_hooks(void);
int call_addon_desc_hooks(int target,int usrnum);

/* LJNFIND (seg31, data seg74) */

long EXPORT
find_action_target(
long room,
long map,
char *name,
int *type,
int *extra,
int *count,
unsigned flags);

long EXPORT find_any_action_target(long room,long map,char *name,int *type);

struct item * EXPORT
find_item_in_inventory(
int usrnum,
char *name,
int *charges,
int *words,
char *slot,
int *count,
unsigned flags);

struct item * EXPORT
find_item_in_room(
long room,
long map,
char *name,
char *hidden,
int *charges,
char *revealed,
int *count);

struct spell * EXPORT
find_spell_in_spellbook(
int usrnum,
char *name,
int *words,
char partial,
int *count);

/* LJNFORGT (seg31, data seg75) */
int EXPORT cmd_forget(int usrnum);
void EXPORT clear_forget_list(int usrnum);
char EXPORT is_user_forgotten(int usrnum,int other);

/* LJNLOG (seg32, data seg76) */
void load_mud_ini(void);
char *get_ini_value(char *key);
void edit_mud_ini(void);

/* LJNLOG2 (seg32, data seg77) */
void open_mmlog(void);
void close_mmlog(void);
void EXPORT mmlog(char *fmt,...);
void EXPORT errorlog(char *fmt,...);

/* LJNSPDAT (seg32, data seg78) */
void EXPORT free_spell_data(struct spell **spellp);
struct spell * EXPORT alloc_get_spell_data(int spellnum);

/* LJNROOMC (seg33, data seg79) */
void EXPORT room_cast_on_user(int usrnum,int spellnum);
void EXPORT room_cast_on_monster(long monid,int spellnum);

/* LJNTOP (seg34, data seg80) */
void EXPORT update_edit(struct topentry *list);
void EXPORT generate_top_list(struct topentry *list);
int EXPORT remove_reroll(int usrnum);
int EXPORT update_top_list(int usrnum);
/*--- end of the shared functions -----------------------------------------*/

#endif /* MAJORMUD_H */
#endif
