/***************************************************************************
 *                                                                         *
 *   MUDRECS.H                                                             *
 *                                                                         *
 *   The records of MajorMUD's data files, version 1.11p.  The structures  *
 *   have the compiler's own alignment: natural under Windows NT, none     *
 *   under DOS.  Include after "mudport.h".                                *
 *                                                                         *
 **************************************************************************/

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
#define NACTTEXTS    11            /* message texts of a social action     */
#define TEXTSIZE   2000            /* text bytes of one WCCTEXT record     */

struct player {                    /* WCCUSERS record */
     char userid[30];              /* BBS user-id (key 0) */
     char firstname[11];           /* first name (key 1) */
     char lastname[19];            /* last name */
     unsigned long exp;            /* experience total (key 2) */
     USHORT spells[NSPELLCAST];    /* spells cast on the character */
     SHORT spellvals[NSPELLCAST];  /* value rolled for each */
     SHORT spellrnds[NSPELLCAST];  /* rounds left for each */
     char title[20];               /* title */
     USHORT race;                  /* race number (WCCRACE) */
     USHORT class;                 /* class number (WCCCLASS) */
     USHORT level;                 /* level */
     USHORT basint;                /* base stats: intellect */
     USHORT baswil;                /*   willpower */
     USHORT basstr;                /*   strength */
     USHORT bashea;                /*   health */
     USHORT basagi;                /*   agility */
     USHORT bascha;                /*   charm */
     USHORT intel;                 /* current stats, same order */
     USHORT wil;                        /* +0x0A4 current willpower */
     USHORT str;                        /* +0x0A6 current strength */
     USHORT hea;                        /* +0x0A8 current health */
     USHORT agi;                        /* +0x0AA current agility */
     USHORT cha;                        /* +0x0AC current charm */
     SHORT maxhp;                  /* maximum hit points */
     SHORT hp;                     /* hit points */
     USHORT maxwgt;                /* carrying capacity */
     USHORT wgt;                   /* weight carried */
     SHORT baseenergy;             /* 1000 at creation, never read */
     USHORT maxenergy;             /* energy per round (inf) */
     USHORT energy;                /* energy left this round (inf) */
     SHORT startval2;              /* 125 at creation, never read */
     SHORT poison;                 /* poison level, >0 poisoned */
     USHORT maxmr;                 /* computed magic resistance */
     USHORT mr;                    /* magic resistance (shown) */
     long map;                     /* map of the current room */
     long room;                    /* room number */
     SHORT light;                  /* personal light level */
     SHORT hunger;                 /* food level */
     SHORT thirst;                 /* drink level */
     SHORT sparetimer;             /* countdown, nothing sets it */
     unsigned char spareflag;      /* 0/1 toggle, kept in permrec */
     unsigned char ninvslots;      /* 100 at creation (inf) */
     long items[NINVITEMS];        /* inventory item numbers */
     SHORT itemuses[NINVITEMS];    /* uses per inventory slot */
     unsigned char nkeyslots;      /* key slots (max 50) */
     long keys[NKEYS];             /* key item numbers */
     SHORT keyuses[NKEYS];         /* uses per key slot */
     unsigned long qflags2;        /* "set" flags 33..64 (texts) */
     unsigned long spareqflags;    /* cleared with qflags2 */
     long hpbonus;                 /* added to max hit points */
     long manabonus;               /* added to max mana */
     unsigned long expbil;         /* experience, billions */
     unsigned long exprem;         /* experience below a billion */
     unsigned char nspellslots;    /* spellbook slots */
     USHORT spellbook[NSPELLBOOK]; /* known spell numbers */
     SHORT evil;                   /* evil points */
     signed char lawful;           /* -10 = forced lawful */
     char sparechars[6];           /* zeroed at creation */
     SHORT sparenum;               /* zeroed at creation */
     long trailmaps[NTRAIL];       /* maps of the last rooms */
     long trailrooms[NTRAIL];      /* last rooms */
     unsigned char verbose;        /* 1 verbose, 0 brief */
     SHORT bchannel;               /* broadcast channel */
     unsigned char fasttalk;       /* 1 fast, 0 slow talking */
     unsigned char statline;       /* 0 off, 1, 2 full, else custom */
     unsigned char hidden;         /* 1 = hidden */
     SHORT perception;             /* perception */
     SHORT stealth;                /* stealth */
     SHORT martial;                /* martial arts */
     SHORT thievery;               /* thievery */
     USHORT maxmana;               /* maximum mana / kai */
     SHORT mana;                   /* mana / kai */
     SHORT spellcast;              /* spellcasting */
     SHORT traps;                  /* traps */
     SHORT disarm;                 /* disarm traps */
     SHORT picklocks;              /* picklocks */
     SHORT tracking;               /* tracking */
     unsigned long runic;          /* coins carried: runic */
     unsigned long platinum;       /* platinum */
     unsigned long gold;           /* gold */
     unsigned long silver;         /* silver */
     unsigned long copper;         /* copper */
     long weapon;                  /* wielded weapon item number */
     long spareweapon;             /* cleared with weapon */
     long worn[NWORN];             /* worn item numbers */
     SHORT wornuses[NWORN];        /* uses per worn item */
     SHORT autoengage;             /* auto-engage on attack (inf) */
     SHORT lives;                  /* lives left */
     unsigned char aided;          /* aided while down */
     SHORT leader;                 /* channel of group leader, -1 */
     unsigned char rank;           /* group rank: 1 front, 2 back */
     SHORT group[NGROUP];          /* channels of members, -1 */
     SHORT lighttime;              /* time left on personal light */
     signed char readied;          /* inventory slot readied, -1 */
     unsigned char delay;          /* command delay ticks */
     SHORT roomlight;              /* "Alter Room Light" total */
     char spareblk1[10];           /* never referenced */
     char gang[20];                /* gang name, "" = none */
     unsigned char hairlen;        /* hair length 0..5 */
     unsigned char haircol;        /* hair colour 0..9 */
     unsigned char sparelook1;     /* kept in permrec only */
     unsigned char eyecol;         /* eye colour 0..16 */
     unsigned char sparelook2;     /* kept in permrec only */
     unsigned char paging;         /* 1 = paging allowed */
     SHORT cp;                     /* unspent character points */
     char suicpw[9];               /* suicide password */
     long attackers;               /* enemies engaging (inf) */
     SHORT status;                 /* status flags */
     SHORT movedir;                /* pending move direction, -1 */
     SHORT dragging;               /* channel being dragged, -1 */
     SHORT totalcp;                /* character points ever earned */
     unsigned char immortal;       /* " -- Immortal !" */
     unsigned char pagecnt;        /* pages this period */
     unsigned char pagemax;        /* pages allowed per 3 seconds */
     SHORT settings;               /* option flags */
     unsigned char gossmax;        /* gossips allowed per 3 s */
     unsigned char auctmax;        /* auctions allowed per 3 s */
     unsigned char gosscnt;        /* gossips this period */
     unsigned char auctcnt;        /* auctions this period */
     SHORT sesstime;               /* time online this login (inf) */
     SHORT encumpct;               /* encumbrance percent */
     SHORT avbonus;                /* best "Alter AV" value */
     SHORT acbonus;                /* "Alter Defence Value" total */
     SHORT dmgbonus;               /* "Alter Damage" total */
     unsigned char mabase;         /* martial-arts base 1..75 */
     SHORT arenahp;                /* arena hit points (inf) */
     long sparelong;               /* never referenced */
     char sparechar;               /* never referenced */
     unsigned long qflags;         /* "set" flags 1..32 */
     SHORT version;                /* record version (22 = 1.11p) */
     unsigned char msglevel;       /* 0 high, 10 medium, 20 low */
     unsigned char pvpcnt;         /* player attacks counted (inf) */
     unsigned char randomhp;       /* random hit points (training) */
     char spareblk2[20];           /* never referenced */
     SHORT abils[NABILITY];        /* ability numbers */
     SHORT abilvals[NABILITY];     /* ability values */
     unsigned char resttick;       /* resting counter */
     SHORT critbonus;              /* "Alter Critical Hit Chance" */
     SHORT drbonus;                /* "Alter Damage Resistance" */
     SHORT drpct;                  /* "Alter DR by percent" */
     SHORT energyuse;              /* "Alter Energy Usage" */
     SHORT shield;                 /* "Protective Shield" */
     SHORT defmod;                 /* "Defence Modifier" */
     unsigned long lifemins;       /* minutes played, earlier logins */
     unsigned char moves;          /* moves this tick (inf) */
     SHORT lastdate;               /* date last on, today() (inf) */
     SHORT status2;                /* more status flags */
     long scanpos;                 /* Btrieve position, name check */
     unsigned char palette;        /* colour palette */
     USHORT deathdate;             /* date of last death */
     SHORT flags;                  /* option/state flags */
     unsigned char sex;            /* 'M' or 'F' */
     SHORT healrate;               /* "Alter healing rate" */
     SHORT manarate;               /* "Alter Mana Regeneration" */
     unsigned long racechg;        /* lifemins at race change */
     SHORT sparestat1;             /* kept in permrec only */
     SHORT sparestat2;             /* kept in permrec only */
     long lastmon;                 /* no-attack item not honoured */
     USHORT lastmoncnt;            /* countdown for lastmon (inf) */
     unsigned char pvptimer;       /* blows left knocked down */
     unsigned char medtick;        /* meditation counter */
};

#define RF_GANGHOUSE 0x40          /* room.flags: gang house               */

struct roomkey {                   /* WCCMP001 key 0 */
     long mapnum;                       /* +0x000 Map number in the room key */
     long roomnum;                      /* +0x004 Room number within the map */
};

struct room {                      /* WCCMP001 record and cache slot */
     unsigned long mapnum;         /* map number (key 0) */
     unsigned long roomnum;        /* room number (key 0) */
     char spareblk[253];           /* not used by the DLL */
     char name[53];                /* room name */
     char desc[7][71];             /* long description */
     char mapfile[13];             /* ANSI map file */
     unsigned long exits[NDIRS];   /* destination room, 0 = none */
     USHORT exittypes[NDIRS];      /* exit type (seg39 exittypes) */
     unsigned long exitpar1s[NDIRS];/* exit parameters; meaning */
     SHORT exitpar2s[NDIRS];       /*   depends on the exit type */
     long exitpar3s[NDIRS];             /* +0x3B0 Third parameter for each directional exit */
     long exitpar4s[NDIRS];             /* +0x3D8 Fourth parameter for each directional exit */
     unsigned long monsters[NROOMMONS];/* active monsters here */
     USHORT type;                  /* room type (seg39 roomtypes) */
     long shopnum;                 /* shop/bank/trainer, 0 = none */
     char owner[30];               /* owner's user-id (RF_OWNED) */
     USHORT minlevel;              /* generation: min level */
     USHORT maxlevel;              /* max level (arena: player max) */
     long genmonster;              /* generation monster number */
     SHORT light;                  /* light level, <0 dark */
     USHORT ganghouse;             /* gang house number 0..10 */
     long items[NROOMITEMS];       /* visible items */
     SHORT itemuses[NROOMITEMS];   /* uses of each, -1 none */
     long hiditems[NHIDITEMS];     /* hidden items */
     SHORT hiduses[NHIDITEMS];     /* uses of each hidden item */
     unsigned long runic;          /* coins lying here */
     unsigned long platinum;            /* DOS +0x530, NT +0x538 Platinum coins on the visible floor */
     unsigned long gold;                /* DOS +0x534, NT +0x53C Gold coins on the visible floor */
     unsigned long silver;              /* DOS +0x538, NT +0x540 Silver coins on the visible floor */
     unsigned long copper;              /* DOS +0x53C, NT +0x544 Copper coins on the visible floor */
     unsigned long hidrunic;       /* hidden coins */
     unsigned long hidplatinum;         /* DOS +0x544, NT +0x54C Platinum coins hidden in the room */
     unsigned long hidgold;             /* DOS +0x548, NT +0x550 Gold coins hidden in the room */
     unsigned long hidsilver;           /* DOS +0x54C, NT +0x554 Silver coins hidden in the room */
     unsigned long hidcopper;           /* DOS +0x550, NT +0x558 Copper coins hidden in the room */
     unsigned char maxmonsters;    /* most monsters generated here */
     SHORT sparegen;               /* copied by the update only */
     USHORT mongroup;              /* monster group */
     USHORT lastkill;              /* minute of last kill (run time) */
     unsigned long flags;          /* RF_xxx */
     unsigned long foundmask;      /* hidden slots found (run time) */
     unsigned long deathroom;      /* reincarnation room, 0 default */
     unsigned long huproom;        /* room for a hang-up here */
     SHORT itemcounts[NROOMITEMS]; /* extra copies per items[] slot */
     SHORT hidcounts[NHIDITEMS];   /* extra copies per hiditems[] */
     long cmdtext;                 /* WCCTEXT block: room command */
     long sparetext;               /* copied by the update only */
     SHORT regendelay;             /* minutes between regenerations */
     SHORT areamax;                /* area monster maximum */
     SHORT areacount;              /* area monsters now (run time) */
     unsigned long ctlroom;        /* controlling room, 0 = none */
     long specmon;                 /* specific monster (known #) */
     long placed[NPLACED];         /* placed items */
     long protmsg;                 /* WCCTEXT: protected reason */
     char changed;                 /* cache slot modified */
     SHORT picktrap;               /* spell on a failed pick-lock */
     char sparechar1;              /* never referenced */
     long roomspell;               /* occupant spell, medium cycle */
     char sparechar2;              /* never referenced */
     unsigned char searchers;      /* players who found hidden items */
     unsigned char nummonsters;    /* monsters generated here now */
};

struct item {                      /* WCCITEMS record */
     long number;                  /* item number (key 0) */
     USHORT level;                 /* detect power to show hiddesc */
     USHORT limit;                 /* copies allowed, 0 unlimited */
     char spareblk1[165];          /* never referenced */
     char name[30];                /* item name */
     char desc[6][61];             /* description */
     char hiddesc[3][61];          /* hidden description */
     USHORT active;                /* copies in play (limited item) */
     USHORT weight;                /* encumbrance */
     USHORT type;                  /* item type (seg39 itemtypes) */
     USHORT abilities[NITEMABILS]; /* ability numbers */
     SHORT charges;                /* uses of a new copy, -1 none */
     USHORT energy;                /* energy to use */
     USHORT cost;                  /* price in 'currency' units */
     USHORT classes[10];           /* classes allowed, all 0 = any */
     SHORT spareattr1;             /* copied by the update only */
     SHORT spareattr2;                  /* +0x33A Reserved legacy field */
     SHORT spareattr3;                  /* +0x33C Reserved legacy field */
     USHORT mindmg;                /* weapon damage, minimum */
     USHORT maxdmg;                /* weapon damage, maximum */
     USHORT ac;                    /* armour class */
     long races[10];               /* races allowed, all 0 = any */
     long negates[10];             /* spells negated while worn */
     SHORT wpntype;                /* weapon type */
     SHORT armtype;                /* armour type */
     unsigned char worn;           /* wear location */
     SHORT accuracy;               /* accuracy bonus */
     USHORT dr;                    /* damage resistance */
     SHORT gettable;               /* may be picked up */
     SHORT strreq;                 /* strength required */
     long sparelong1;              /* copied by the update only */
     long sparelong2;                   /* DOS +0x3A5, NT +0x3A8 Reserved legacy field */
     SHORT spareattr4;                  /* DOS +0x3A9, NT +0x3AC Reserved legacy field */
     long cash[NCURRENCY];         /* containers: coins on OPEN */
     long spareitems[4];           /* copied by the update only */
     SHORT spareuses[4];           /* copied by the update only */
     SHORT spareattr5;             /* copied by the update only */
     SHORT speed;                  /* weapon speed */
     char dirty;                   /* cache slot modified */
     SHORT abilvals[NITEMABILS];   /* ability values */
     long hitmsg;                  /* WCCMSG: hit verbs */
     long missmsg;                 /* WCCMSG: miss verbs */
     long textnum;                 /* WCCTEXT after the description */
     long destroymsg;              /* WCCMSG when charges run out */
     long sparemsg1;               /* copied by the update only */
     long sparemsg2;                    /* DOS +0x418, NT +0x420 Reserved legacy field */
     long sparemsg3;                    /* DOS +0x41C, NT +0x424 Reserved legacy field */
     char nodrop;                  /* may not be dropped/given */
     unsigned char currency;       /* cost currency (CUR_ code) */
     char retain;                  /* kept when charges run out */
     char robable;                 /* may be stolen */
     char destroy;                 /* destroyed on death */
};

struct shop {                      /* WCCSHOPS record */
     long number;                  /* shop number (key 0) */
     char name[40];                /* shop name */
     char desc[3][53];             /* description */
     USHORT type;                  /* shop type (seg39 shoptypes) */
     USHORT minlevel;              /* training: lowest level */
     USHORT maxlevel;              /* training: highest level */
     USHORT markup;                /* percent over item cost */
     char ownable;                 /* sysop dump only */
     char expandable;              /* sysop dump only */
     USHORT trainclass;            /* training: class, 0 = any */
     long items[NSHOPITEMS];       /* item numbers sold */
     USHORT maxqty[NSHOPITEMS];    /* restock ceiling; gang shop */
                                   /*         (type 11): owner's user-id as */
                                   /*         a string, (char *)maxqty     */
     USHORT qty[NSHOPITEMS];       /* quantity in stock */
     USHORT regentime[NSHOPITEMS]; /* minutes between restocks; */
                                   /*         gang shop: asking price      */
     SHORT regennum[NSHOPITEMS];   /* copies per restock; */
                                   /*         gang shop: currency of price */
     unsigned char regenpct[NSHOPITEMS];/* restock success % */
     char dirty;                   /* cache slot modified */
     char spareblk[24];            /* never referenced */
};

struct itemown {                   /* WCCITOWN record: one limited item */
     long id;                      /* record id (key 0) */
     long itemnum;                 /* item number (key 1) */
     char owntype;                 /* OWN_xxx (key 1) */
     long mapnum;                  /* OWN_ROOM: map */
     long roomnum;                 /* OWN_ROOM: room */
     char userid[30];              /* OWN_USER: user-id */
     long monnum;                  /* OWN_MONSTER: active monster */
     char spareblk[14];            /* never referenced */
};

struct monster {                   /* WCCKNMSR record: known monster */
     long number;                  /* known-monster number (key 0) */
     char spareblk[50];            /* never referenced */
     char name[30];                /* name */
     SHORT montype;                /* generation type */
     unsigned long level;          /* level; exp awarded = exp*level */
     USHORT genindex;              /* generation index */
     long wornitem;                /* item worn (abilities only) */
     long weapon;                  /* weapon item */
     SHORT dr;                     /* damage resistance */
     SHORT ac;                     /* armour class */
     USHORT group;                 /* group number */
     SHORT followpct;              /* % chance to follow a user */
     SHORT magicres;               /* magic resistance */
     char bsdefense;               /* defence against backstab */
     long exp;                     /* experience */
     SHORT maxhp;                  /* hit points */
     USHORT energy;                /* energy per round */
     USHORT hpregen;               /* hit points per slow tick */
     USHORT abilities[NRECABILS];  /* ability numbers */
     SHORT abilvals[NRECABILS];    /* ability values */
     USHORT maxalive;              /* max alive, 0 = no limit */
     USHORT curalive;              /* alive now */
     USHORT grouprole;             /* 0..3 none/leader/member/stays */
     char maxfollow;               /* members a leader takes along */
     char undead;                  /* affected by 'Kill Dead' */
     USHORT alignment;             /* alignment 0..6 */
     SHORT sparekind;              /* -> actmon.sparekind */
     char regenhrs;                /* regeneration time, hours */
     USHORT killdate;              /* date last killed */
     USHORT killtime;              /* time last killed */
     long arrivemsg;               /* WCCMSG: arrival */
     long deathmsg;                /* WCCMSG: death */
     long items[NMONITEMS];        /* items carried */
     SHORT itemuses[NMONITEMS];    /* uses of each item */
     char itempcts[NMONITEMS];     /* % chance each is carried */
     unsigned long cash[NCURRENCY];/* max runic .. copper */
     long talktext;                /* text block for ASK */
     SHORT charmlvl;               /* user level needed to charm */
     long namelist;                /* random-name list */
     char atktypes[NMONATTACKS];   /* attack types, MATK_ codes */
     USHORT atkaccs[NMONATTACKS];  /* accuracy; spell for type 2 */
     char atkpcts[NMONATTACKS];    /* cumulative % chance */
     SHORT atkmins[NMONATTACKS];   /* min damage; cast % (type 2) */
     SHORT atkmaxs[NMONATTACKS];   /* max damage; cast level */
     long hitmsgs[NMONATTACKS];    /* WCCMSG: hit */
     long defmsgs[NMONATTACKS];    /* WCCMSG: deflect / dodge */
     long missmsgs[NMONATTACKS];   /* WCCMSG: miss */
     SHORT atkenergies[NMONATTACKS];/* energy of each attack */
     long randtext;                /* text block: random event */
     SHORT charmres;               /* resistance to enslaving */
     char spareattr;               /* copied by the update only */
     USHORT hitspells[NMONATTACKS];/* spell cast on a hit */
     SHORT deathspell;             /* spell cast when killed */
     SHORT spareeff1;              /* -> actmon.spareeff1 */
     SHORT spareeff2;              /* -> actmon.spareeff2 */
     char spareeff3;               /* -> actmon.spareeff3 */
     long spareeff4;               /* -> actmon.spareeff4 */
     char dirty;                   /* cache slot modified */
     SHORT createspell;            /* spell cast when generated */
     SHORT spells[NMONSPELLS];     /* spells after combat rounds */
     char spellpcts[NMONSPELLS];   /* cumulative % chance */
     char spelllvls[NMONSPELLS];   /* cast level */
     char desc[4][71];             /* description */
     char gender;                  /* 0 It, 1 He, 2 She */
};

struct actmon {                    /* WCCACMSR record and cache slot: an active monster */
     long number;                  /* active number (key 0) */
     long knownnum;                /* known-monster number */
     unsigned long level;          /* copy of monster.level */
     long map;                     /* map of the current room */
     long room;                    /* current room */
     SHORT poison;                 /* poison per slow tick */
     USHORT energy;                /* energy left this round */
     SHORT hp;                     /* hit points */
     char following[30];           /* name of the user followed */
     long trail[NAMTRAIL];         /* rooms passed, [0] latest */
     long hunters[10];             /* active monsters tracking it */
     long hunting;                 /* active monster it tracks */
     SHORT sparekind;              /* copy of monster.sparekind */
     char name[30];                /* name */
     long wornitem;                /* item worn */
     long weapon;                  /* weapon item */
     long items[NMONITEMS];        /* items carried */
     SHORT itemuses[NMONITEMS];    /* uses of each item */
     unsigned long cash[NCURRENCY];/* coins carried */
     SHORT maxhp;                  /* maximum hit points */
     USHORT alignment;             /* alignment */
     SHORT followpct;              /* % chance to follow */
     SHORT dr;                     /* damage resistance */
     SHORT ac;                     /* armour class */
     long exp;                     /* experience */
     USHORT maxenergy;             /* energy per round */
     char friendly;                /* 'Friend' of the followed user */
     char spareblk1[6];            /* never referenced */
     long genroom;                 /* room where generated */
     char inactive;                /* rounds inactive */
     ULONG flags;                  /* AMF_xxx */
     SHORT montype;                /* generation type */
     SHORT target;                 /* user being fought, -1 none */
     USHORT hpregen;               /* hit points per slow tick */
     SHORT lastdir;                /* direction of last move, -1 */
     SHORT spareeff1;              /* copy of monster.spareeff1 */
     SHORT spareeff2;              /* copy of monster.spareeff2 */
     char spareeff3;               /* copy of monster.spareeff3 */
     long spareeff4;               /* copy of monster.spareeff4 */
     char dirty;                   /* cache slot modified */
     long lastupd;                 /* slow-update cycle last applied */
     USHORT grouprole;             /* 0..3 none/leader/member/stays */
     USHORT spells[NMONSPELLS];    /* spells in effect */
     SHORT spellvals[NMONSPELLS];  /* value of each */
     SHORT spelldurs[NMONSPELLS];  /* rounds left of each */
     SHORT downrounds;             /* rounds left knocked down */
     SHORT created;                /* now() when generated */
     char spareblk2[36];           /* never referenced */
};

struct spell {                     /* WCCSPELS record */
     USHORT number;                /* spell number (key 0) */
     char name[30];                /* spell name */
     char descs[2][51];            /* description lines */
     long resist;                  /* "Resist Message" (width inf) */
     char spareblk1[21];           /* never referenced */
     SHORT levelcap;               /* caster level cap, 0 = none */
     char flags;                   /* 0x01 alternate messages */
     char spareblk2[3];            /* never referenced */
     SHORT abilvals[NRECABILS];    /* ability values */
     USHORT energy;                /* combat energy used */
     USHORT level;                 /* minimum level to cast */
     SHORT minval;                 /* minimum value */
     SHORT maxval;                 /* maximum value */
     SHORT type;                   /* seg39 spelltypes */
     char resmode;                 /* resist mode, SRES_ codes */
     SHORT diff;                   /* difficulty, >=200 never fails */
     SHORT durlvl;                 /* duration bonus per level */
     SHORT target;                 /* seg39 spelltargets */
     SHORT duration;               /* base duration, rounds */
     SHORT element;                /* attack element (6 poison) */
     char spareblk3[2];            /* never referenced */
     char resstat;                 /* stat that resists */
     USHORT magery;                /* seg39 magerytypes */
     USHORT abilities[NRECABILS];  /* ability numbers */
     long msgnum;                  /* WCCMSG cast texts */
     SHORT mana;                   /* mana / kai cost */
     char maxinc;                  /* maxval += maxinc*level/maxlvls */
     char maxlvls;                      /* DOS +0x0EE, NT +0x0F3 Caster level interval for maximum effect */
     SHORT magelvl;                /* magery level required */
     char mininc;                  /* minval += mininc*level/minlvls */
     char minlvls;                      /* DOS +0x0F2, NT +0x0F7 Caster level interval for minimum effect */
     char durinc;                  /* dur. += level/durlvls*durinc */
     char durlvls;                      /* DOS +0x0F4, NT +0x0F9 Caster level interval for duration */
     char shortnm[6];              /* command name, e.g. "mmis" */
     char modified;                /* cache slot modified */
     char sparechar;               /* never referenced */
};

struct class {                     /* WCCCLASS record */
     USHORT number;                /* class number (key 0) */
     char name[30];                /* class name */
     SHORT basehp;                 /* max HP += level * basehp */
     SHORT hplevel;                /* random HP per level */
     SHORT exp;                    /* experience percentage */
     USHORT attmult;               /* "Attack Mult" (report only) */
     USHORT maxenergy;             /* report only */
     USHORT restored;              /* report only */
     USHORT abilities[NRECABILS];  /* ability numbers */
     USHORT magery;                /* magery type */
     SHORT magelvl;                /* magery level */
     SHORT weapon;                 /* max weapon type */
     SHORT armour;                 /* max armour type */
     USHORT combat;                /* combat value */
     SHORT abilvals[NRECABILS];    /* ability values */
     char sparename[6];            /* string, compared by the update */
     long titles;                  /* WCCTEXT block: level titles */
     char modified;                /* cache slot modified */
     char spareblk[48];            /* never referenced */
};

struct race {                      /* WCCRACE record */
     USHORT number;                /* race number (key 0) */
     char name[30];                /* race name */
     SHORT minint;                 /* minimum stats */
     SHORT minwil;                      /* +0x022 Minimum willpower for this race */
     SHORT minstr;                      /* +0x024 Minimum strength for this race */
     SHORT minhea;                      /* +0x026 Minimum health for this race */
     SHORT minagi;                      /* +0x028 Minimum agility for this race */
     SHORT mincha;                      /* +0x02A Minimum charm for this race */
     SHORT hpbonus;                /* max HP += level * hpbonus */
     USHORT maxenergy;             /* report only */
     USHORT restored;              /* report only */
     USHORT abilities[NRECABILS];  /* ability numbers */
     SHORT basecp;                 /* starting character points */
     SHORT abilvals[NRECABILS];    /* ability values */
     char sparename[6];            /* string, compared by the update */
     SHORT exp;                    /* experience percentage */
     char modified;                /* cache slot modified */
     char sparechar;               /* never referenced */
     SHORT maxint;                 /* maximum stats */
     SHORT maxwil;                      /* +0x068 Maximum willpower for this race */
     SHORT maxstr;                      /* +0x06A Maximum strength for this race */
     SHORT maxhea;                      /* +0x06C Maximum health for this race */
     SHORT maxagi;                      /* +0x06E Maximum agility for this race */
     SHORT maxcha;                      /* +0x070 Maximum charm for this race */
     char spareblk[12];            /* never referenced */
};

struct mudmsg {                    /* WCCMSG record */
     long number;                  /* message number (key 0) */
     char msgs[3][82];             /* to actor, target, room */
     char modified;                /* cache slot modified */
     char spareblk[2];             /* never referenced */
};

struct action {                    /* WCCACTS record: social action */
     char name[30];                /* verb (key 0) */
     char texts[NACTTEXTS][80];    /* 0/1 single, 2-4 user, 5/6 */
                                   /*         monster, 7/8 inventory,      */
                                   /*         9/10 floor                   */
     SHORT targets;                /* AT_xxx */
     char spareblk[98];            /* never referenced */
};

struct textblk {                   /* WCCTEXT record buffer */
     USHORT part;                  /* continuation number, 0 first */
     char keyrest[12];             /* inside key 0, same in all */
     long number;                  /* text block number */
     long link;                    /* linked text block */
     char text[TEXTSIZE];          /* text, each byte + 0x20 */
};

struct bankbook {                  /* WCCBANKS record */
     char userid[30];              /* owner (key 0) */
     long bank;                    /* bank's shop number (key 0) */
     unsigned long balance;        /* money on deposit */
     unsigned long loan;           /* money owed */
     char dirty;                   /* cache slot modified */
     char spareblk[29];            /* never referenced */
};

struct gang {                      /* WCCGANGS record */
     char key[20];                 /* name in upper case (key 0) */
     char name[20];                /* name as entered */
     unsigned long exp;            /* gang experience (key 1) */
     char leader[30];              /* leader's character name */
     SHORT created;                /* date founded */
     SHORT sparenum;               /* never read */
     SHORT members;                /* number of members */
     long flags;                   /* GF_xxx */
     char modified;                /* cache slot modified */
     unsigned long overexp;        /* experience past the cap */
     USHORT overflows;             /* extra wraps of overexp */
     char spareblk[162];           /* never referenced */
};

struct updrec {                    /* WCCUPDAT record buffer */
     long seqnum;                  /* sequence number (key 0) */
     char type;                    /* UPD_xxx */
     union {                       /* image of that record */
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
