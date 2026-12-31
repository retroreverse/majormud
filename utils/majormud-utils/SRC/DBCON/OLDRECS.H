/***************************************************************************
 *                                                                         *
 *   OLDRECS.H                                                             *
 *                                                                         *
 *   The records of older MajorMUD data files, which DBCON converts to     *
 *   those of MUDRECS.H.  Fields have the same names as there.             *
 *                                                                         *
 **************************************************************************/

#define OLDINVABIL   10            /* abilities of an old item             */
#define OLDABILITY   20            /* abilities of an old character        */
#define OLDMONITEMS   5            /* items an old monster carries         */
#define OLDMONABILS   5            /* abilities of an old monster          */

struct oldplayer {                 /* WCCUSERS record                      */
     char userid[30];                   /* +0x000 BBS user-id (key 0) */
     char firstname[11];                /* +0x01E first name (key 1) */
     char lastname[19];                 /* +0x029 last name */
     unsigned long exp;                 /* +0x03C experience total (key 2) */
     USHORT race;                       /* +0x040 race number (WCCRACE) */
     USHORT class;                      /* +0x042 class number (WCCCLASS) */
     USHORT level;                      /* +0x044 level */
     USHORT basint;                     /* +0x046 base stats: intellect */
     USHORT baswil;                     /* +0x048 willpower */
     USHORT basstr;                     /* +0x04A strength */
     USHORT bashea;                     /* +0x04C health */
     USHORT basagi;                     /* +0x04E agility */
     USHORT bascha;                     /* +0x050 charm */
     USHORT intel;                      /* +0x052 current stats, same order */
     USHORT wil;                        /* +0x054 current willpower */
     USHORT str;                        /* +0x056 current strength */
     USHORT hea;                        /* +0x058 current health */
     USHORT agi;                        /* +0x05A current agility */
     USHORT cha;                        /* +0x05C current charm */
     SHORT maxhp;                       /* +0x05E maximum hit points */
     SHORT hp;                          /* +0x060 hit points */
     USHORT maxwgt;                     /* +0x062 carrying capacity */
     USHORT wgt;                        /* +0x064 weight carried */
     SHORT baseenergy;                  /* +0x066 1000 at creation, never read */
     USHORT maxenergy;                  /* +0x068 energy per round (inf) */
     USHORT energy;                     /* +0x06A energy left this round (inf) */
     SHORT startval2;                   /* +0x06C 125 at creation, never read */
     SHORT poison;                      /* +0x06E poison level, >0 poisoned */
     USHORT maxmr;                      /* +0x070 computed magic resistance */
     USHORT mr;                         /* +0x072 magic resistance (shown) */
     long map;                          /* +0x074 map of the current room */
     long room;                         /* +0x078 room number */
     SHORT light;                       /* +0x07C personal light level */
     SHORT hunger;                      /* +0x07E food level */
     SHORT thirst;                      /* +0x080 drink level */
     SHORT sparetimer;                  /* +0x082 countdown, nothing sets it */
     unsigned char spareflag;           /* +0x084 0/1 toggle, kept in permrec */
     unsigned char ninvslots;           /* +0x085 100 at creation (inf) */
     long items[NINVITEMS];             /* DOS +0x086, NT +0x088 inventory item numbers */
     SHORT itemuses[NINVITEMS];         /* DOS +0x216, NT +0x218 uses per inventory slot */
     unsigned char nkeyslots;           /* DOS +0x2DE, NT +0x2E0 key slots (max 50) */
     long keys[NKEYS];                  /* DOS +0x2DF, NT +0x2E4 key item numbers */
     SHORT keyuses[NKEYS];              /* DOS +0x3A7, NT +0x3AC uses per key slot */
     unsigned long qflags2;             /* DOS +0x40B, NT +0x410 "set" flags 33..64 (texts) */
     unsigned long spareqflags;         /* DOS +0x40F, NT +0x414 cleared with qflags2 */
     long oldflags[21];            /* DOS +0x413, NT +0x418 not converted */
     unsigned long expbil;              /* DOS +0x467, NT +0x46C experience, billions */
     unsigned long exprem;              /* DOS +0x46B, NT +0x470 experience below a billion */
     unsigned char nspellslots;         /* DOS +0x46F, NT +0x474 spellbook slots */
     USHORT spellbook[NSPELLBOOK];      /* DOS +0x470, NT +0x476 known spell numbers */
     SHORT evil;                        /* DOS +0x538, NT +0x53E evil points */
     signed char lawful;                /* DOS +0x53A, NT +0x540 -10 = forced lawful */
     char sparechars[6];                /* DOS +0x53B, NT +0x541 zeroed at creation */
     SHORT sparenum;                    /* DOS +0x541, NT +0x548 zeroed at creation */
     long trailmaps[NTRAIL];            /* DOS +0x543, NT +0x54C maps of the last rooms */
     long trailrooms[NTRAIL];           /* DOS +0x593, NT +0x59C last rooms */
     unsigned char verbose;             /* DOS +0x5E3, NT +0x5EC 1 verbose, 0 brief */
     SHORT bchannel;                    /* DOS +0x5E4, NT +0x5EE broadcast channel */
     unsigned char fasttalk;            /* DOS +0x5E6, NT +0x5F0 1 fast, 0 slow talking */
     unsigned char statline;            /* DOS +0x5E7, NT +0x5F1 0 off, 1, 2 full, else custom */
     unsigned char hidden;              /* DOS +0x5E8, NT +0x5F2 1 = hidden */
     SHORT perception;                  /* DOS +0x5E9, NT +0x5F4 perception */
     SHORT stealth;                     /* DOS +0x5EB, NT +0x5F6 stealth */
     SHORT martial;                     /* DOS +0x5ED, NT +0x5F8 martial arts */
     SHORT thievery;                    /* DOS +0x5EF, NT +0x5FA thievery */
     USHORT maxmana;                    /* DOS +0x5F1, NT +0x5FC maximum mana / kai */
     SHORT mana;                        /* DOS +0x5F3, NT +0x5FE mana / kai */
     SHORT spellcast;                   /* DOS +0x5F5, NT +0x600 spellcasting */
     SHORT traps;                       /* DOS +0x5F7, NT +0x602 traps */
     SHORT disarm;                      /* DOS +0x5F9, NT +0x604 disarm traps */
     SHORT picklocks;                   /* DOS +0x5FB, NT +0x606 picklocks */
     SHORT tracking;                    /* DOS +0x5FD, NT +0x608 tracking */
     unsigned long runic;               /* DOS +0x5FF, NT +0x60C coins carried: runic */
     unsigned long platinum;            /* DOS +0x603, NT +0x610 platinum */
     unsigned long gold;                /* DOS +0x607, NT +0x614 gold */
     unsigned long silver;              /* DOS +0x60B, NT +0x618 silver */
     unsigned long copper;              /* DOS +0x60F, NT +0x61C copper */
     long weapon;                       /* DOS +0x613, NT +0x620 wielded weapon item number */
     long spareweapon;                  /* DOS +0x617, NT +0x624 cleared with weapon */
     long worn[NWORN];                  /* DOS +0x61B, NT +0x628 worn item numbers */
     SHORT wornuses[NWORN];             /* DOS +0x66B, NT +0x678 uses per worn item */
     SHORT autoengage;                  /* DOS +0x693, NT +0x6A0 auto-engage on attack (inf) */
     SHORT lives;                       /* DOS +0x695, NT +0x6A2 lives left */
     unsigned char aided;               /* DOS +0x697, NT +0x6A4 aided while down */
     SHORT leader;                      /* DOS +0x698, NT +0x6A6 channel of group leader, -1 */
     unsigned char rank;                /* DOS +0x69A, NT +0x6A8 group rank: 1 front, 2 back */
     SHORT group[NGROUP];               /* DOS +0x69B, NT +0x6AA channels of members, -1 */
     USHORT spells[NSPELLCAST];         /* DOS +0x6A5, NT +0x6B4 spells cast on the character */
     SHORT spellvals[NSPELLCAST];       /* DOS +0x6B9, NT +0x6C8 value rolled for each */
     SHORT spellrnds[NSPELLCAST];       /* DOS +0x6CD, NT +0x6DC rounds left for each */
     SHORT lighttime;                   /* DOS +0x6E1, NT +0x6F0 time left on personal light */
     signed char readied;               /* DOS +0x6E3, NT +0x6F2 inventory slot readied, -1 */
     unsigned char delay;               /* DOS +0x6E4, NT +0x6F3 command delay ticks */
     SHORT roomlight;                   /* DOS +0x6E5, NT +0x6F4 "Alter Room Light" total */
     char spareblk1[10];                /* DOS +0x6E7, NT +0x6F6 never referenced */
     char gang[20];                     /* DOS +0x6F1, NT +0x700 gang name, "" = none */
     unsigned char hairlen;             /* DOS +0x705, NT +0x714 hair length 0..5 */
     unsigned char haircol;             /* DOS +0x706, NT +0x715 hair colour 0..9 */
     unsigned char sparelook1;          /* DOS +0x707, NT +0x716 kept in permrec only */
     unsigned char eyecol;              /* DOS +0x708, NT +0x717 eye colour 0..16 */
     unsigned char sparelook2;          /* DOS +0x709, NT +0x718 kept in permrec only */
     unsigned char paging;              /* DOS +0x70A, NT +0x719 1 = paging allowed */
     SHORT cp;                          /* DOS +0x70B, NT +0x71A unspent character points */
     char suicpw[9];                    /* DOS +0x70D, NT +0x71C suicide password */
     long attackers;                    /* DOS +0x716, NT +0x728 enemies engaging (inf) */
     SHORT status;                      /* DOS +0x71A, NT +0x72C status flags */
     SHORT movedir;                     /* DOS +0x71C, NT +0x72E pending move direction, -1 */
     SHORT dragging;                    /* DOS +0x71E, NT +0x730 channel being dragged, -1 */
     SHORT totalcp;                     /* DOS +0x720, NT +0x732 character points ever earned */
     unsigned char immortal;            /* DOS +0x722, NT +0x734 " -- Immortal !" */
     unsigned char pagecnt;             /* DOS +0x723, NT +0x735 pages this period */
     unsigned char pagemax;             /* DOS +0x724, NT +0x736 pages allowed per 3 seconds */
     SHORT settings;                    /* DOS +0x725, NT +0x738 option flags */
     unsigned char gossmax;             /* DOS +0x727, NT +0x73A gossips allowed per 3 s */
     unsigned char auctmax;             /* DOS +0x728, NT +0x73B auctions allowed per 3 s */
     unsigned char gosscnt;             /* DOS +0x729, NT +0x73C gossips this period */
     unsigned char auctcnt;             /* DOS +0x72A, NT +0x73D auctions this period */
     SHORT sesstime;                    /* DOS +0x72B, NT +0x73E time online this login (inf) */
     SHORT encumpct;                    /* DOS +0x72D, NT +0x740 encumbrance percent */
     SHORT avbonus;                     /* DOS +0x72F, NT +0x742 best "Alter AV" value */
     SHORT acbonus;                     /* DOS +0x731, NT +0x744 "Alter Defence Value" total */
     SHORT dmgbonus;                    /* DOS +0x733, NT +0x746 "Alter Damage" total */
     unsigned char mabase;              /* DOS +0x735, NT +0x748 martial-arts base 1..75 */
     SHORT arenahp;                     /* DOS +0x736, NT +0x74A arena hit points (inf) */
     long sparelong;                    /* DOS +0x738, NT +0x74C never referenced */
     char sparechar;                    /* DOS +0x73C, NT +0x750 never referenced */
     unsigned long qflags;              /* DOS +0x73D, NT +0x754 "set" flags 1..32 */
     SHORT version;                     /* DOS +0x741, NT +0x758 record version (22 = 1.11p) */
     unsigned char msglevel;            /* DOS +0x743, NT +0x75A 0 high, 10 medium, 20 low */
     unsigned char pvpcnt;              /* DOS +0x744, NT +0x75B player attacks counted (inf) */
     unsigned char randomhp;            /* DOS +0x745, NT +0x75C random hit points (training) */
     char spareblk2[20];                /* DOS +0x746, NT +0x75D never referenced */
     SHORT abils[OLDABILITY];           /* DOS +0x75A, NT +0x772 ability numbers */
     SHORT abilvals[OLDABILITY];        /* DOS +0x782, NT +0x79A ability values */
     unsigned char resttick;            /* DOS +0x7AA, NT +0x7C2 resting counter */
     SHORT critbonus;                   /* DOS +0x7AB, NT +0x7C4 "Alter Critical Hit Chance" */
     SHORT drbonus;                     /* DOS +0x7AD, NT +0x7C6 "Alter Damage Resistance" */
     SHORT drpct;                       /* DOS +0x7AF, NT +0x7C8 "Alter DR by percent" */
     SHORT energyuse;                   /* DOS +0x7B1, NT +0x7CA "Alter Energy Usage" */
     SHORT shield;                      /* DOS +0x7B3, NT +0x7CC "Protective Shield" */
     SHORT defmod;                      /* DOS +0x7B5, NT +0x7CE "Defence Modifier" */
     unsigned long lifemins;            /* DOS +0x7B7, NT +0x7D0 minutes played, earlier logins */
     unsigned char moves;               /* DOS +0x7BB, NT +0x7D4 moves this tick (inf) */
     SHORT lastdate;                    /* DOS +0x7BC, NT +0x7D6 date last on, today() (inf) */
     SHORT status2;                     /* DOS +0x7BE, NT +0x7D8 more status flags */
     long scanpos;                      /* DOS +0x7C0, NT +0x7DC Btrieve position, name check */
     unsigned char palette;             /* DOS +0x7C4, NT +0x7E0 colour palette */
     USHORT deathdate;                  /* DOS +0x7C5, NT +0x7E2 date of last death */
     SHORT flags;                       /* DOS +0x7C7, NT +0x7E4 option/state flags */
     char title[20];                    /* DOS +0x7C9, NT +0x7E6 title */
     unsigned char sex;                 /* DOS +0x7DD, NT +0x7FA 'M' or 'F' */
     SHORT healrate;                    /* DOS +0x7DE, NT +0x7FC "Alter healing rate" */
     SHORT manarate;                    /* DOS +0x7E0, NT +0x7FE "Alter Mana Regeneration" */
     unsigned long racechg;             /* DOS +0x7E2, NT +0x800 lifemins at race change */
     SHORT sparestat1;                  /* DOS +0x7E6, NT +0x804 kept in permrec only */
     SHORT sparestat2;                  /* DOS +0x7E8, NT +0x806 kept in permrec only */
     long lastmon;                      /* DOS +0x7EA, NT +0x808 no-attack item not honoured */
     USHORT lastmoncnt;                 /* DOS +0x7EE, NT +0x80C countdown for lastmon (inf) */
     unsigned char pvptimer;            /* DOS +0x7F0, NT +0x80E blows left knocked down */
     unsigned char medtick;             /* DOS +0x7F1, NT +0x80F meditation counter */
};

struct oldroom {                   /* WCCMP001 record                      */
     unsigned long mapnum;              /* +0x000 map number (key 0) */
     unsigned long roomnum;             /* +0x004 room number (key 0) */
     char spareblk[253];                /* +0x008 not used by the DLL */
     char name[53];                     /* +0x105 room name */
     char desc[7][71];                  /* +0x13A long description */
     char mapfile[13];                  /* +0x32B ANSI map file */
     unsigned long exits[NDIRS];        /* +0x338 destination room, 0 = none */
     USHORT exittypes[NDIRS];           /* +0x360 exit type (seg39 exittypes) */
     unsigned long exitpar1s[NDIRS];    /* +0x374 exit parameters; meaning */
     SHORT exitpar2s[NDIRS];            /* +0x39C depends on the exit type */
     long exitpar3s[NDIRS];             /* +0x3B0 Third parameter for each directional exit */
     long exitpar4s[NDIRS];             /* +0x3D8 Fourth parameter for each directional exit */
     USHORT monsters[NROOMMONS];   /* +0x400 active monster numbers were short */
     USHORT type;                       /* +0x41E room type (seg39 roomtypes) */
     long shopnum;                      /* +0x420 shop/bank/trainer, 0 = none */
     char owner[30];                    /* +0x424 owner's user-id (RF_OWNED) */
     USHORT minlevel;                   /* +0x442 generation: min level */
     USHORT maxlevel;                   /* +0x444 max level (arena: player max) */
     long genmonster;                   /* DOS +0x446, NT +0x448 generation monster number */
     SHORT light;                       /* DOS +0x44A, NT +0x44C light level, <0 dark */
     USHORT ganghouse;                  /* DOS +0x44C, NT +0x44E gang house number 0..10 */
     long items[NROOMITEMS];            /* DOS +0x44E, NT +0x450 visible items */
     SHORT itemuses[NROOMITEMS];        /* DOS +0x492, NT +0x494 uses of each, -1 none */
     long hiditems[NHIDITEMS];          /* DOS +0x4B4, NT +0x4B8 hidden items */
     SHORT hiduses[NHIDITEMS];          /* DOS +0x4F0, NT +0x4F4 uses of each hidden item */
     unsigned long runic;               /* DOS +0x50E, NT +0x514 coins lying here */
     unsigned long platinum;            /* DOS +0x512, NT +0x518 Platinum coins on the visible floor */
     unsigned long gold;                /* DOS +0x516, NT +0x51C Gold coins on the visible floor */
     unsigned long silver;              /* DOS +0x51A, NT +0x520 Silver coins on the visible floor */
     unsigned long copper;              /* DOS +0x51E, NT +0x524 Copper coins on the visible floor */
     unsigned long hidrunic;            /* DOS +0x522, NT +0x528 hidden coins */
     unsigned long hidplatinum;         /* DOS +0x526, NT +0x52C Platinum coins hidden in the room */
     unsigned long hidgold;             /* DOS +0x52A, NT +0x530 Gold coins hidden in the room */
     unsigned long hidsilver;           /* DOS +0x52E, NT +0x534 Silver coins hidden in the room */
     unsigned long hidcopper;           /* DOS +0x532, NT +0x538 Copper coins hidden in the room */
     unsigned char maxmonsters;         /* DOS +0x536, NT +0x53C most monsters generated here */
     SHORT sparegen;                    /* DOS +0x537, NT +0x53E copied by the update only */
     USHORT mongroup;                   /* DOS +0x539, NT +0x540 monster group */
     USHORT lastkill;                   /* DOS +0x53B, NT +0x542 minute of last kill (run time) */
     unsigned long flags;               /* DOS +0x53D, NT +0x544 RF_xxx */
     unsigned long foundmask;           /* DOS +0x541, NT +0x548 hidden slots found (run time) */
     unsigned long deathroom;           /* DOS +0x545, NT +0x54C reincarnation room, 0 default */
     unsigned long huproom;             /* DOS +0x549, NT +0x550 room for a hang-up here */
     SHORT itemcounts[NROOMITEMS];      /* DOS +0x54D, NT +0x554 extra copies per items[] slot */
     SHORT hidcounts[NHIDITEMS];        /* DOS +0x56F, NT +0x576 extra copies per hiditems[] */
     long cmdtext;                      /* DOS +0x58D, NT +0x594 WCCTEXT block: room command */
     long sparetext;                    /* DOS +0x591, NT +0x598 copied by the update only */
     SHORT regendelay;                  /* DOS +0x595, NT +0x59C minutes between regenerations */
     SHORT areamax;                     /* DOS +0x597, NT +0x59E area monster maximum */
     SHORT areacount;                   /* DOS +0x599, NT +0x5A0 area monsters now (run time) */
     unsigned long ctlroom;             /* DOS +0x59B, NT +0x5A4 controlling room, 0 = none */
     long specmon;                      /* DOS +0x59F, NT +0x5A8 specific monster (known #) */
     long placed[NPLACED];              /* DOS +0x5A3, NT +0x5AC placed items */
     long protmsg;                      /* DOS +0x5CB, NT +0x5D4 WCCTEXT: protected reason */
     char changed;                      /* DOS +0x5CF, NT +0x5D8 cache slot modified */
     SHORT picktrap;                    /* DOS +0x5D0, NT +0x5DA spell on a failed pick-lock */
     char sparechar1;                   /* DOS +0x5D2, NT +0x5DC never referenced */
     long roomspell;                    /* DOS +0x5D3, NT +0x5E0 occupant spell, medium cycle */
     char sparechar2;                   /* DOS +0x5D7, NT +0x5E4 never referenced */
     unsigned char searchers;           /* DOS +0x5D8, NT +0x5E5 players who found hidden items */
     unsigned char nummonsters;         /* DOS +0x5D9, NT +0x5E6 monsters generated here now */
};

struct tstroom {                   /* a test version of the room record    */
     unsigned long mapnum;              /* +0x000 map number (key 0) */
     unsigned long roomnum;             /* +0x004 room number (key 0) */
     char name[53];                     /* +0x008 room name */
     char desc[7][71];                  /* +0x03D long description */
     char mapfile[13];                  /* +0x22E ANSI map file */
     unsigned long exits[NDIRS];        /* DOS +0x23B, NT +0x23C destination room, 0 = none */
     USHORT exittypes[NDIRS];           /* DOS +0x263, NT +0x264 exit type (seg39 exittypes) */
     unsigned long exitpar1s[NDIRS];    /* DOS +0x277, NT +0x278 exit parameters; meaning */
     SHORT exitpar2s[NDIRS];            /* DOS +0x29F, NT +0x2A0 depends on the exit type */
     long exitpar3s[NDIRS];             /* DOS +0x2B3, NT +0x2B4 Third parameter for each directional exit */
     long exitpar4s[NDIRS];             /* DOS +0x2DB, NT +0x2DC Fourth parameter for each directional exit */
     unsigned long monsters[NROOMMONS]; /* DOS +0x303, NT +0x304 active monsters here */
     USHORT type;                       /* DOS +0x33F, NT +0x340 room type (seg39 roomtypes) */
     long shopnum;                      /* DOS +0x341, NT +0x344 shop/bank/trainer, 0 = none */
     char owner[30];                    /* DOS +0x345, NT +0x348 owner's user-id (RF_OWNED) */
     USHORT minlevel;                   /* DOS +0x363, NT +0x366 generation: min level */
     USHORT maxlevel;                   /* DOS +0x365, NT +0x368 max level (arena: player max) */
     long genmonster;                   /* DOS +0x367, NT +0x36C generation monster number */
     SHORT light;                       /* DOS +0x36B, NT +0x370 light level, <0 dark */
     USHORT ganghouse;                  /* DOS +0x36D, NT +0x372 gang house number 0..10 */
     long items[NROOMITEMS];            /* DOS +0x36F, NT +0x374 visible items */
     SHORT itemuses[NROOMITEMS];        /* DOS +0x3B3, NT +0x3B8 uses of each, -1 none */
     long hiditems[NHIDITEMS];          /* DOS +0x3D5, NT +0x3DC hidden items */
     SHORT hiduses[NHIDITEMS];          /* DOS +0x411, NT +0x418 uses of each hidden item */
     unsigned long runic;               /* DOS +0x42F, NT +0x438 coins lying here */
     unsigned long platinum;            /* DOS +0x433, NT +0x43C Platinum coins on the visible floor */
     unsigned long gold;                /* DOS +0x437, NT +0x440 Gold coins on the visible floor */
     unsigned long silver;              /* DOS +0x43B, NT +0x444 Silver coins on the visible floor */
     unsigned long copper;              /* DOS +0x43F, NT +0x448 Copper coins on the visible floor */
     unsigned long hidrunic;            /* DOS +0x443, NT +0x44C hidden coins */
     unsigned long hidplatinum;         /* DOS +0x447, NT +0x450 Platinum coins hidden in the room */
     unsigned long hidgold;             /* DOS +0x44B, NT +0x454 Gold coins hidden in the room */
     unsigned long hidsilver;           /* DOS +0x44F, NT +0x458 Silver coins hidden in the room */
     unsigned long hidcopper;           /* DOS +0x453, NT +0x45C Copper coins hidden in the room */
     unsigned char maxmonsters;         /* DOS +0x457, NT +0x460 most monsters generated here */
     SHORT sparegen;                    /* DOS +0x458, NT +0x462 copied by the update only */
     USHORT mongroup;                   /* DOS +0x45A, NT +0x464 monster group */
     USHORT lastkill;                   /* DOS +0x45C, NT +0x466 minute of last kill (run time) */
     unsigned long flags;               /* DOS +0x45E, NT +0x468 RF_xxx */
     unsigned long foundmask;           /* DOS +0x462, NT +0x46C hidden slots found (run time) */
     unsigned long deathroom;           /* DOS +0x466, NT +0x470 reincarnation room, 0 default */
     unsigned long huproom;             /* DOS +0x46A, NT +0x474 room for a hang-up here */
     SHORT itemcounts[NROOMITEMS];      /* DOS +0x46E, NT +0x478 extra copies per items[] slot */
     SHORT hidcounts[NHIDITEMS];        /* DOS +0x490, NT +0x49A extra copies per hiditems[] */
     long cmdtext;                      /* DOS +0x4AE, NT +0x4B8 WCCTEXT block: room command */
     unsigned char searchers;           /* DOS +0x4B2, NT +0x4BC players who found hidden items */
     unsigned char nummonsters;         /* DOS +0x4B3, NT +0x4BD monsters generated here now */
     long sparetext;                    /* DOS +0x4B4, NT +0x4C0 copied by the update only */
     SHORT regendelay;                  /* DOS +0x4B8, NT +0x4C4 minutes between regenerations */
     SHORT areamax;                     /* DOS +0x4BA, NT +0x4C6 area monster maximum */
     SHORT areacount;                   /* DOS +0x4BC, NT +0x4C8 area monsters now (run time) */
     unsigned long ctlroom;             /* DOS +0x4BE, NT +0x4CC controlling room, 0 = none */
     long specmon;                      /* DOS +0x4C2, NT +0x4D0 specific monster (known #) */
     long placed[NPLACED];              /* DOS +0x4C6, NT +0x4D4 placed items */
     long protmsg;                      /* DOS +0x4EE, NT +0x4FC WCCTEXT: protected reason */
     char changed;                      /* DOS +0x4F2, NT +0x500 cache slot modified */
     SHORT picktrap;                    /* DOS +0x4F3, NT +0x502 spell on a failed pick-lock */
     char sparechar1;                   /* DOS +0x4F5, NT +0x504 never referenced */
     long roomspell;                    /* DOS +0x4F6, NT +0x508 occupant spell, medium cycle */
     char spareblk[253];                /* DOS +0x4FA, NT +0x50C not used by the DLL */
     char sparechar2;                   /* DOS +0x5F7, NT +0x609 never referenced */
};

struct olditem {                   /* WCCITEMS record                      */
     long number;                       /* +0x000 item number (key 0) */
     char name[30];                     /* +0x004 item name */
     char desc[6][61];                  /* +0x022 description */
     char hiddesc[3][61];               /* +0x190 hidden description */
     USHORT level;                      /* DOS +0x247, NT +0x248 detect power to show hiddesc */
     USHORT limit;                      /* DOS +0x249, NT +0x24A copies allowed, 0 unlimited */
     USHORT active;                     /* DOS +0x24B, NT +0x24C copies in play (limited item) */
     USHORT weight;                     /* DOS +0x24D, NT +0x24E encumbrance */
     USHORT type;                       /* DOS +0x24F, NT +0x250 item type (seg39 itemtypes) */
     USHORT abilities[OLDINVABIL];      /* DOS +0x251, NT +0x252 ability numbers */
     SHORT charges;                     /* DOS +0x265, NT +0x266 uses of a new copy, -1 none */
     USHORT energy;                     /* DOS +0x267, NT +0x268 energy to use */
     USHORT cost;                       /* DOS +0x269, NT +0x26A price in 'currency' units */
     unsigned char currency;            /* DOS +0x26B, NT +0x26C cost currency (CUR_ code) */
     char retain;                       /* DOS +0x26C, NT +0x26D kept when charges run out */
     char robable;                      /* DOS +0x26D, NT +0x26E may be stolen */
     char destroy;                      /* DOS +0x26E, NT +0x26F destroyed on death */
     USHORT classes[10];                /* DOS +0x26F, NT +0x270 classes allowed, all 0 = any */
     SHORT spareattr1;                  /* DOS +0x283, NT +0x284 copied by the update only */
     SHORT spareattr2;                  /* DOS +0x285, NT +0x286 Reserved legacy field */
     SHORT spareattr3;                  /* DOS +0x287, NT +0x288 Reserved legacy field */
     USHORT mindmg;                     /* DOS +0x289, NT +0x28A weapon damage, minimum */
     USHORT maxdmg;                     /* DOS +0x28B, NT +0x28C weapon damage, maximum */
     USHORT ac;                         /* DOS +0x28D, NT +0x28E armour class */
     long races[10];                    /* DOS +0x28F, NT +0x290 races allowed, all 0 = any */
     long negates[10];                  /* DOS +0x2B7, NT +0x2B8 spells negated while worn */
     SHORT wpntype;                     /* DOS +0x2DF, NT +0x2E0 weapon type */
     SHORT armtype;                     /* DOS +0x2E1, NT +0x2E2 armour type */
     unsigned char worn;                /* DOS +0x2E3, NT +0x2E4 wear location */
     SHORT accuracy;                    /* DOS +0x2E4, NT +0x2E6 accuracy bonus */
     USHORT dr;                         /* DOS +0x2E6, NT +0x2E8 damage resistance */
     SHORT gettable;                    /* DOS +0x2E8, NT +0x2EA may be picked up */
     SHORT strreq;                      /* DOS +0x2EA, NT +0x2EC strength required */
     long sparelong1;                   /* DOS +0x2EC, NT +0x2F0 copied by the update only */
     long sparelong2;                   /* DOS +0x2F0, NT +0x2F4 Reserved legacy field */
     SHORT spareattr4;                  /* DOS +0x2F4, NT +0x2F8 Reserved legacy field */
     long cash[NCURRENCY];              /* DOS +0x2F6, NT +0x2FC containers: coins on OPEN */
     long spareitems[4];                /* DOS +0x30A, NT +0x310 copied by the update only */
     SHORT spareuses[4];                /* DOS +0x31A, NT +0x320 copied by the update only */
     SHORT spareattr5;                  /* DOS +0x322, NT +0x328 copied by the update only */
     SHORT speed;                       /* DOS +0x324, NT +0x32A weapon speed */
     char dirty;                        /* DOS +0x326, NT +0x32C cache slot modified */
     SHORT abilvals[OLDINVABIL];        /* DOS +0x327, NT +0x32E ability values */
     long hitmsg;                       /* DOS +0x33B, NT +0x344 WCCMSG: hit verbs */
     long missmsg;                      /* DOS +0x33F, NT +0x348 WCCMSG: miss verbs */
     long textnum;                      /* DOS +0x343, NT +0x34C WCCTEXT after the description */
     long destroymsg;                   /* DOS +0x347, NT +0x350 WCCMSG when charges run out */
     long sparemsg1;                    /* DOS +0x34B, NT +0x354 copied by the update only */
     long sparemsg2;                    /* DOS +0x34F, NT +0x358 Reserved legacy field */
     long sparemsg3;                    /* DOS +0x353, NT +0x35C Reserved legacy field */
     char nodrop;                       /* DOS +0x357, NT +0x360 may not be dropped/given */
     char spareblk1[165];               /* DOS +0x358, NT +0x361 never referenced */
};

struct oldmonster {                /* WCCKNMSR record                      */
     long number;                       /* +0x000 known-monster number (key 0) */
     char name[30];                     /* +0x004 name */
     SHORT montype;                     /* +0x022 generation type */
     USHORT level;                      /* +0x024 level; exp awarded = exp*level */
     USHORT genindex;                   /* +0x026 generation index */
     long wornitem;                     /* +0x028 item worn (abilities only) */
     long weapon;                       /* +0x02C weapon item */
     SHORT dr;                          /* +0x030 damage resistance */
     SHORT ac;                          /* +0x032 armour class */
     USHORT group;                      /* +0x034 group number */
     SHORT followpct;                   /* +0x036 % chance to follow a user */
     SHORT magicres;                    /* +0x038 magic resistance */
     char bsdefense;                    /* +0x03A defence against backstab */
     USHORT exp;                        /* DOS +0x03B, NT +0x03C experience */
     SHORT maxhp;                       /* DOS +0x03D, NT +0x03E hit points */
     USHORT energy;                     /* DOS +0x03F, NT +0x040 energy per round */
     USHORT hpregen;                    /* DOS +0x041, NT +0x042 hit points per slow tick */
     USHORT abilities[OLDMONABILS];     /* DOS +0x043, NT +0x044 ability numbers */
     SHORT abilvals[OLDMONABILS];       /* DOS +0x04D, NT +0x04E ability values */
     USHORT maxalive;                   /* DOS +0x057, NT +0x058 max alive, 0 = no limit */
     USHORT curalive;                   /* DOS +0x059, NT +0x05A alive now */
     USHORT grouprole;                  /* DOS +0x05B, NT +0x05C 0..3 none/leader/member/stays */
     char maxfollow;                    /* DOS +0x05D, NT +0x05E members a leader takes along */
     char undead;                       /* DOS +0x05E, NT +0x05F affected by 'Kill Dead' */
     USHORT alignment;                  /* DOS +0x05F, NT +0x060 alignment 0..6 */
     SHORT sparekind;                   /* DOS +0x061, NT +0x062 -> actmon.sparekind */
     char regenhrs;                     /* DOS +0x063, NT +0x064 regeneration time, hours */
     USHORT killdate;                   /* DOS +0x064, NT +0x066 date last killed */
     USHORT killtime;                   /* DOS +0x066, NT +0x068 time last killed */
     long arrivemsg;                    /* DOS +0x068, NT +0x06C WCCMSG: arrival */
     long deathmsg;                     /* DOS +0x06C, NT +0x070 WCCMSG: death */
     long items[OLDMONITEMS];           /* DOS +0x070, NT +0x074 items carried */
     SHORT itemuses[OLDMONITEMS];       /* DOS +0x084, NT +0x088 uses of each item */
     char itempcts[OLDMONITEMS];        /* DOS +0x08E, NT +0x092 % chance each is carried */
     unsigned long cash[NCURRENCY];     /* DOS +0x093, NT +0x098 max runic .. copper */
     char desc[4][71];                  /* DOS +0x0A7, NT +0x0AC description */
     char gender;                       /* DOS +0x1C3, NT +0x1C8 0 It, 1 He, 2 She */
     long talktext;                     /* DOS +0x1C4, NT +0x1CC text block for ASK */
     SHORT charmlvl;                    /* DOS +0x1C8, NT +0x1D0 user level needed to charm */
     long namelist;                     /* DOS +0x1CA, NT +0x1D4 random-name list */
     char atktypes[NMONATTACKS];        /* DOS +0x1CE, NT +0x1D8 attack types, MATK_ codes */
     USHORT atkaccs[NMONATTACKS];       /* DOS +0x1D3, NT +0x1DE accuracy; spell for type 2 */
     char atkpcts[NMONATTACKS];         /* DOS +0x1DD, NT +0x1E8 cumulative % chance */
     SHORT atkmins[NMONATTACKS];        /* DOS +0x1E2, NT +0x1EE min damage; cast % (type 2) */
     SHORT atkmaxs[NMONATTACKS];        /* DOS +0x1EC, NT +0x1F8 max damage; cast level */
     long hitmsgs[NMONATTACKS];         /* DOS +0x1F6, NT +0x204 WCCMSG: hit */
     long defmsgs[NMONATTACKS];         /* DOS +0x20A, NT +0x218 WCCMSG: deflect / dodge */
     long missmsgs[NMONATTACKS];        /* DOS +0x21E, NT +0x22C WCCMSG: miss */
     SHORT atkenergies[NMONATTACKS];    /* DOS +0x232, NT +0x240 energy of each attack */
     long randtext;                     /* DOS +0x23C, NT +0x24C text block: random event */
     SHORT charmres;                    /* DOS +0x240, NT +0x250 resistance to enslaving */
     char spareattr;                    /* DOS +0x242, NT +0x252 copied by the update only */
     USHORT hitspells[NMONATTACKS];     /* DOS +0x243, NT +0x254 spell cast on a hit */
     SHORT deathspell;                  /* DOS +0x24D, NT +0x25E spell cast when killed */
     SHORT spareeff1;                   /* DOS +0x24F, NT +0x260 -> actmon.spareeff1 */
     SHORT spareeff2;                   /* DOS +0x251, NT +0x262 -> actmon.spareeff2 */
     char spareeff3;                    /* DOS +0x253, NT +0x264 -> actmon.spareeff3 */
     long spareeff4;                    /* DOS +0x254, NT +0x268 -> actmon.spareeff4 */
     char dirty;                        /* DOS +0x258, NT +0x26C cache slot modified */
     SHORT createspell;                 /* DOS +0x259, NT +0x26E spell cast when generated */
     SHORT spells[NMONSPELLS];          /* DOS +0x25B, NT +0x270 spells after combat rounds */
     char spellpcts[NMONSPELLS];        /* DOS +0x265, NT +0x27A cumulative % chance */
     char spelllvls[NMONSPELLS];        /* DOS +0x26A, NT +0x27F cast level */
     char spareblk[50];                 /* DOS +0x26F, NT +0x284 never referenced */
};

struct oldactmon {                 /* WCCACMSR record                      */
     USHORT number;                     /* +0x000 active number (key 0) */
     long knownnum;                     /* DOS +0x002, NT +0x004 known-monster number */
     USHORT level;                      /* DOS +0x006, NT +0x008 copy of monster.level */
     long map;                          /* DOS +0x008, NT +0x00C map of the current room */
     long room;                         /* DOS +0x00C, NT +0x010 current room */
     SHORT poison;                      /* DOS +0x010, NT +0x014 poison per slow tick */
     USHORT energy;                     /* DOS +0x012, NT +0x016 energy left this round */
     SHORT hp;                          /* DOS +0x014, NT +0x018 hit points */
     char following[30];                /* DOS +0x016, NT +0x01A name of the user followed */
     long trail[NAMTRAIL];              /* DOS +0x034, NT +0x038 rooms passed, [0] latest */
     USHORT hunters[10];                /* DOS +0x05C, NT +0x060 active monsters tracking it */
     USHORT hunting;                    /* DOS +0x070, NT +0x074 active monster it tracks */
     SHORT sparekind;                   /* DOS +0x072, NT +0x076 copy of monster.sparekind */
     char name[30];                     /* DOS +0x074, NT +0x078 name */
     long wornitem;                     /* DOS +0x092, NT +0x098 item worn */
     long weapon;                       /* DOS +0x096, NT +0x09C weapon item */
     long items[OLDMONITEMS];           /* DOS +0x09A, NT +0x0A0 items carried */
     SHORT itemuses[OLDMONITEMS];       /* DOS +0x0AE, NT +0x0B4 uses of each item */
     unsigned long cash[NCURRENCY];     /* DOS +0x0B8, NT +0x0C0 coins carried */
     SHORT maxhp;                       /* DOS +0x0CC, NT +0x0D4 maximum hit points */
     USHORT alignment;                  /* DOS +0x0CE, NT +0x0D6 alignment */
     SHORT followpct;                   /* DOS +0x0D0, NT +0x0D8 % chance to follow */
     SHORT dr;                          /* DOS +0x0D2, NT +0x0DA damage resistance */
     SHORT ac;                          /* DOS +0x0D4, NT +0x0DC armour class */
     USHORT exp;                        /* DOS +0x0D6, NT +0x0DE experience */
     USHORT maxenergy;                  /* DOS +0x0D8, NT +0x0E0 energy per round */
     char friendly;                     /* DOS +0x0DA, NT +0x0E2 'Friend' of the followed user */
     char spareblk1[6];                 /* DOS +0x0DB, NT +0x0E3 never referenced */
     long genroom;                      /* DOS +0x0E1, NT +0x0EC room where generated */
     char inactive;                     /* DOS +0x0E5, NT +0x0F0 rounds inactive */
     ULONG flags;                       /* DOS +0x0E6, NT +0x0F4 AMF_xxx */
     SHORT montype;                     /* DOS +0x0EA, NT +0x0F8 generation type */
     SHORT target;                      /* DOS +0x0EC, NT +0x0FA user being fought, -1 none */
     USHORT hpregen;                    /* DOS +0x0EE, NT +0x0FC hit points per slow tick */
     SHORT lastdir;                     /* DOS +0x0F0, NT +0x0FE direction of last move, -1 */
     SHORT spareeff1;                   /* DOS +0x0F2, NT +0x100 copy of monster.spareeff1 */
     SHORT spareeff2;                   /* DOS +0x0F4, NT +0x102 copy of monster.spareeff2 */
     char spareeff3;                    /* DOS +0x0F6, NT +0x104 copy of monster.spareeff3 */
     long spareeff4;                    /* DOS +0x0F7, NT +0x108 copy of monster.spareeff4 */
     char dirty;                        /* DOS +0x0FB, NT +0x10C cache slot modified */
     long lastupd;                      /* DOS +0x0FC, NT +0x110 slow-update cycle last applied */
     USHORT grouprole;                  /* DOS +0x100, NT +0x114 0..3 none/leader/member/stays */
     USHORT spells[NMONSPELLS];         /* DOS +0x102, NT +0x116 spells in effect */
     SHORT spellvals[NMONSPELLS];       /* DOS +0x10C, NT +0x120 value of each */
     SHORT spelldurs[NMONSPELLS];       /* DOS +0x116, NT +0x12A rounds left of each */
     SHORT downrounds;                  /* DOS +0x120, NT +0x134 rounds left knocked down */
     SHORT created;                     /* DOS +0x122, NT +0x136 now() when generated */
     char spareblk2[34];                /* DOS +0x124, NT +0x138 never referenced */
};

struct oldtextblk {                /* WCCTEXT record                       */
     long number;                       /* +0x000 text block number */
     USHORT part;                       /* +0x004 continuation number, 0 first */
     long link;                         /* DOS +0x006, NT +0x008 linked text block */
     char text[TEXTSIZE];               /* DOS +0x00A, NT +0x00C text, each byte + 0x20 */
};
