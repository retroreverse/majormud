/***************************************************************************
 *                                                                         *
 *   LJNABTXT.C                                                            *
 *                                                                         *
 *   The names of MajorMUD's abilities.  This file has no code: the table  *
 *   is a file of its own, which the link order of the data shows (it lies *
 *   between the data of LJNHELP and LJNACMB).  The functions that work    *
 *   with abilities are in LJNABIL.                                        *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
The ability names, indexed by ability number: 188 names (0-187) and a NULL
that ends the table, so 189 entries.  The ABL_ constants of majormud.h are
named after this text, and the comment on each line gives the constant.
The game prints these names in the sysop's monster description
(display_monster_desc(), "Ability: %s (%d)"), in the spell casting code's
"%s (%d/%d)" lines and in dump_ability().  Other files use the table
(seg45:0000), so it is not static.
*/
char *abilnames[189]={
     "No ability",                         /*   0 0x00 ABL_NONE            */
     "Inflict Damage Ignoring Armour",     /*   1 0x01 ABL_DAMAGENOARMOUR  */
     "Alter Defence Value",                /*   2 0x02 ABL_DEFENCE         */
     "Alter Cold Attack Damage (Defence)", /*   3 0x03 ABL_COLDDEFENCE     */
     "Alter Damage (Attacking)",           /*   4 0x04 ABL_DAMAGE          */
     "Alter Hot Attack Damage (Defence)",  /*   5 0x05 ABL_HOTDEFENCE      */
     "Enslave Creature",                   /*   6 0x06 ABL_ENSLAVE         */
     "Alter Damage Resistance Value",      /*   7 0x07 ABL_DAMAGERESIST    */
     "Steal Hit Points",                   /*   8 0x08 ABL_STEALHP         */
     "Shadow Stealth",                     /*   9 0x09 ABL_SHADOWSTEALTH   */
     "Protective Shield",                  /*  10 0x0A ABL_SHIELD          */
     "Alter Energy Level",                 /*  11 0x0B ABL_ENERGY          */
     "Summon Creature",                    /*  12 0x0C ABL_SUMMON          */
     "Alter User Light",                   /*  13 0x0D ABL_USERLIGHT       */
     "Alter Room Light",                   /*  14 0x0E ABL_ROOMLIGHT       */
     "Alter Hunger",                       /*  15 0x0F ABL_HUNGER          */
     "Alter Thirst",                       /*  16 0x10 ABL_THIRST          */
     "Inflict Damage on Armour",           /*  17 0x11 ABL_DAMAGEARMOUR    */
     "Heal",                               /*  18 0x12 ABL_HEAL            */
     "Poison",                             /*  19 0x13 ABL_POISON          */
     "Cure Poison",                        /*  20 0x14 ABL_CUREPOISON      */
     "Poison Immunity",                    /*  21 0x15 ABL_POISONIMMUNE    */
     "Alter AV (Bless)",                   /*  22 0x16 ABL_AVBLESS         */
     "Kill Dead",                          /*  23 0x17 ABL_KILLDEAD        */
     "Alter defence against Evil",         /*  24 0x18 ABL_DEFVSEVIL       */
     "Alter defence against Good",         /*  25 0x19 ABL_DEFVSGOOD       */
     "Detect Magic",                       /*  26 0x1A ABL_DETECTMAGIC     */
     "Stealth",                            /*  27 0x1B ABL_STEALTH         */
     "Magical",                            /*  28 0x1C ABL_MAGICAL         */
     "Punch",                              /*  29 0x1D ABL_PUNCH           */
     "Kick",                               /*  30 0x1E ABL_KICK            */
     "Bash",                               /*  31 0x1F ABL_BASH            */
     "Smash",                              /*  32 0x20 ABL_SMASH           */
     "Killblow",                           /*  33 0x21 ABL_KILLBLOW        */
     "Dodge",                              /*  34 0x22 ABL_DODGE           */
     "Jumpkick",                           /*  35 0x23 ABL_JUMPKICK        */
     "Magic Resistance",                   /*  36 0x24 ABL_MAGICRESIST     */
     "Picklocks",                          /*  37 0x25 ABL_PICKLOCKS       */
     "Tracking",                           /*  38 0x26 ABL_TRACKING        */
     "Thievery",                           /*  39 0x27 ABL_THIEVERY        */
     "Find Traps",                         /*  40 0x28 ABL_FINDTRAPS       */
     "Disarm Traps",                       /*  41 0x29 ABL_DISARMTRAPS     */
     "Link to Spell",                      /*  42 0x2A ABL_LINKSPELL       */
     "One Time Cast",                      /*  43 0x2B ABL_ONETIMECAST     */
     "Alter Intellect",                    /*  44 0x2C ABL_INTELLECT       */
     "Alter Wisdom",                       /*  45 0x2D ABL_WISDOM          */
     "Alter Strength",                     /*  46 0x2E ABL_STRENGTH        */
     "Alter Health",                       /*  47 0x2F ABL_HEALTH          */
     "Alter Agility",                      /*  48 0x30 ABL_AGILITY         */
     "Alter Charm",                        /*  49 0x31 ABL_CHARM           */
     "Quest",                              /*  50 0x32 ABL_QUEST           */
     "Anti Magic",                         /*  51 0x33 ABL_ANTIMAGIC       */
     "Evil in Combat",                     /*  52 0x34 ABL_EVILINCOMBAT    */
     "Blinding Light",                     /*  53 0x35 ABL_BLINDINGLIGHT   */
     "Alter General Light",                /*  54 0x36 ABL_GENLIGHT        */
     "Alter General Light Duration",       /*  55 0x37 ABL_GENLIGHTTIME    */
     "Recharge Item",                      /*  56 0x38 ABL_RECHARGE        */
     "See Hidden",                         /*  57 0x39 ABL_SEEHIDDEN       */
     "Alter Critical Hit Chance",          /*  58 0x3A ABL_CRITICAL        */
     "Class Item Inclusion",               /*  59 0x3B ABL_CLASSITEM       */
     "Flee",                               /*  60 0x3C ABL_FLEE            */
     "Affect Exit",                        /*  61 0x3D ABL_AFFECTEXIT      */
     "Alter Evil Chance",                  /*  62 0x3E ABL_EVILCHANCE      */
     "Alter Experience",                   /*  63 0x3F ABL_EXPERIENCE      */
     "Add CP",                             /*  64 0x40 ABL_ADDCP           */
     "Resist Stone",                       /*  65 0x41 ABL_RESISTSTONE     */
     "Resist Lightning",                   /*  66 0x42 ABL_RESISTLIGHTNING */
     "Quickness",                          /*  67 0x43 ABL_QUICKNESS       */
     "Slowness",                           /*  68 0x44 ABL_SLOWNESS        */
     "Mana",                               /*  69 0x45 ABL_MANA            */
     "Spellcasting",                       /*  70 0x46 ABL_SPELLCASTING    */
     "Confusion",                          /*  71 0x47 ABL_CONFUSION       */
     "Damaging shield",                    /*  72 0x48 ABL_DAMAGESHIELD    */
     "Dispell magic",                      /*  73 0x49 ABL_DISPELMAGIC     */
     "Hold person",                        /*  74 0x4A ABL_HOLDPERSON      */
     "Paralyze",                           /*  75 0x4B ABL_PARALYZE        */
     "Mute",                               /*  76 0x4C ABL_MUTE            */
     "Perception",                         /*  77 0x4D ABL_PERCEPTION      */
     "Animal",                             /*  78 0x4E ABL_ANIMAL          */
     "Magebind",                           /*  79 0x4F ABL_MAGEBIND        */
     "Affects Animal",                     /*  80 0x50 ABL_AFFECTSANIMAL   */
     "Freedom",                            /*  81 0x51 ABL_FREEDOM         */
     "Cursed",                             /*  82 0x52 ABL_CURSED          */
     "Major Curse",                        /*  83 0x53 ABL_MAJORCURSE      */
     "Remove Curse",                       /*  84 0x54 ABL_REMOVECURSE     */
     "Shatter",                            /*  85 0x55 ABL_SHATTER         */
     "Quality",                            /*  86 0x56 ABL_QUALITY         */
     "Alter Energy Usage",                 /*  87 0x57 ABL_ENERGYUSE       */
     "Alter HP",                           /*  88 0x58 ABL_ALTERHP         */
     "Alter Punch AV",                     /*  89 0x59 ABL_PUNCHAV         */
     "Alter Kick AV",                      /*  90 0x5A ABL_KICKAV          */
     "Alter Jumpkick AV",                  /*  91 0x5B ABL_JUMPKICKAV      */
     "Alter Punch DMG",                    /*  92 0x5C ABL_PUNCHDMG        */
     "Alter Kick DMG",                     /*  93 0x5D ABL_KICKDMG         */
     "Alter Jumpkick DMG",                 /*  94 0x5E ABL_JUMPKICKDMG     */
     "Slay",                               /*  95 0x5F ABL_SLAY            */
     "Alter Encumbrance",                  /*  96 0x60 ABL_ENCUMBRANCE     */
     "Good Aligned",                       /*  97 0x61 ABL_GOOD            */
     "Evil Aligned",                       /*  98 0x62 ABL_EVIL            */
     "Alter DR by percent",                /*  99 0x63 ABL_DRPERCENT       */
     "Loyal Item",                         /* 100 0x64 ABL_LOYALITEM       */
     "Confuse Message",                    /* 101 0x65 ABL_CONFUSEMSG      */
     "Race Stealth",                       /* 102 0x66 ABL_RACESTEALTH     */
     "Class Stealth",                      /* 103 0x67 ABL_CLASSSTEALTH    */
     "Defence Modifier",                   /* 104 0x68 ABL_DEFENCEMOD      */
     "Alter AV (Curse)",                   /* 105 0x69 ABL_AVCURSE         */
     "3rd Alter Attack Value",             /* 106 0x6A ABL_AVTHIRD         */
     "Blind User",                         /* 107 0x6B ABL_BLINDUSER       */
     "Affects Living",                     /* 108 0x6C ABL_AFFECTSLIVING   */
     "Non Living",                         /* 109 0x6D ABL_NONLIVING       */
     "Not Good Aligned",                   /* 110 0x6E ABL_NOTGOOD         */
     "Not Evil Aligned",                   /* 111 0x6F ABL_NOTEVIL         */
     "Neutral Aligned",                    /* 112 0x70 ABL_NEUTRAL         */
     "Not Neutral Aligned",                /* 113 0x71 ABL_NOTNEUTRAL      */
     "Auto Use Abilities",                 /* 114 0x72 ABL_AUTOUSE         */
     "Descriptive Message",                /* 115 0x73 ABL_DESCMSG         */
     "Alter Backstab Attack Value",        /* 116 0x74 ABL_BACKSTABAV      */
     "Alter Backstab Min. Damage",         /* 117 0x75 ABL_BACKSTABMIN     */
     "Alter Backstab Max. Damage",         /* 118 0x76 ABL_BACKSTABMAX     */
     "Delete at cleanup",                  /* 119 0x77 ABL_DELCLEANUP      */
     "Starting Message",                   /* 120 0x78 ABL_STARTMSG        */
     "Recharge at cleanup",                /* 121 0x79 ABL_RECHARGECLEANUP */
     "Remove spell",                       /* 122 0x7A ABL_REMOVESPELL     */
     "Alter healing rate",                 /* 123 0x7B ABL_HEALRATE        */
     "Negate ability",                     /* 124 0x7C ABL_NEGATE          */
     "Quest type one",                     /* 125 0x7D ABL_QUEST1          */
     "Quest type two",                     /* 126 0x7E ABL_QUEST2          */
     "Quest type three",                   /* 127 0x7F ABL_QUEST3          */
     "Quest type four",                    /* 128 0x80 ABL_QUEST4          */
     "Quest type five",                    /* 129 0x81 ABL_QUEST5          */
     "Quest type six",                     /* 130 0x82 ABL_QUEST6          */
     "Quest type seven",                   /* 131 0x83 ABL_QUEST7          */
     "Quest type eight",                   /* 132 0x84 ABL_QUEST8          */
     "Quest type nine",                    /* 133 0x85 ABL_QUEST9          */
     "Quest type ten",                     /* 134 0x86 ABL_QUEST10         */
     "Minimum level allowed",              /* 135 0x87 ABL_MINLEVEL        */
     "Maximum level allowed",              /* 136 0x88 ABL_MAXLEVEL        */
     "Shockshield Message",                /* 137 0x89 ABL_SHOCKMSG        */
     "Visible Placed Item",                /* 138 0x8A ABL_VISIBLEPLACED   */
     "Spell Immunity",                     /* 139 0x8B ABL_SPELLIMMUNE     */
     "Teleport Room",                      /* 140 0x8C ABL_TELEPORTROOM    */
     "Teleport Map",                       /* 141 0x8D ABL_TELEPORTMAP     */
     "Hit Magical",                        /* 142 0x8E ABL_HITMAGICAL      */
     "Clear Item",                         /* 143 0x8F ABL_CLEARITEM       */
     "Non Magical Spell",                  /* 144 0x90 ABL_NONMAGICAL      */
     "Alter Mana Regeneration",            /* 145 0x91 ABL_MANARATE        */
     "Guarded by Monster",                 /* 146 0x92 ABL_GUARDED         */
     "Resist Water",                       /* 147 0x93 ABL_RESISTWATER     */
     "Trigger Text Block",                 /* 148 0x94 ABL_TEXTBLOCK       */
     "Delete from inventory at cleanup",   /* 149 0x95 ABL_DELINVCLEANUP   */
     "Heal Mana",                          /* 150 0x96 ABL_HEALMANA        */
     "Cast on ending",                     /* 151 0x97 ABL_ENDCAST         */
     "Rune",                               /* 152 0x98 ABL_RUNE            */
     "Terminate Spell",                    /* 153 0x99 ABL_TERMSPELL       */
     "Remain Visible at cleanup",          /* 154 0x9A ABL_KEEPVISIBLE     */
     "Death text block",                   /* 155 0x9B ABL_DEATHTEXT       */
     "Quest item",                         /* 156 0x9C ABL_QUESTITEM       */
     "Scatter items",                      /* 157 0x9D ABL_SCATTER         */
     "Required to hit",                    /* 158 0x9E ABL_REQTOHIT        */
     "Kai Bind",                           /* 159 0x9F ABL_KAIBIND         */
     "Give Spell (temporarily)",           /* 160 0xA0 ABL_GIVESPELL       */
     "Open Door",                          /* 161 0xA1 ABL_OPENDOOR        */
     "Lore",                               /* 162 0xA2 ABL_LORE            */
     "Spell Component",                    /* 163 0xA3 ABL_COMPONENT       */
     "Cast on ending chance",              /* 164 0xA4 ABL_ENDCASTCHANCE   */
     "Alter spell damage",                 /* 165 0xA5 ABL_SPELLDAMAGE     */
     "Alter spell duration",               /* 166 0xA6 ABL_SPELLDURATION   */
     "Unequip item",                       /* 167 0xA7 ABL_UNEQUIP         */
     "Equip item",                         /* 168 0xA8 ABL_EQUIP           */
     "Cannot wear location",               /* 169 0xA9 ABL_CANNOTWEAR      */
     "Put to sleep",                       /* 170 0xAA ABL_SLEEP           */
     "Invisibility",                       /* 171 0xAB ABL_INVISIBLE       */
     "See Invisible",                      /* 172 0xAC ABL_SEEINVISIBLE    */
     "Scry",                               /* 173 0xAD ABL_SCRY            */
     "Steal Mana",                         /* 174 0xAE ABL_STEALMANA       */
     "Steal HP to Mana",                   /* 175 0xAF ABL_STEALHPTOMANA   */
     "Steal Mana to HP",                   /* 176 0xB0 ABL_STEALMANATOHP   */
     "Spell Colours",                      /* 177 0xB1 ABL_SPELLCOLOURS    */
     "Shadowform",                         /* 178 0xB2 ABL_SHADOWFORM      */
     "Find traps value",                   /* 179 0xB3 ABL_FINDTRAPSVAL    */
     "Picklocks value",                    /* 180 0xB4 ABL_PICKLOCKSVAL    */
     "Gang House Deed",                    /* 181 0xB5 ABL_GANGDEED        */
     "Gang House Tax",                     /* 182 0xB6 ABL_GANGTAX         */
     "Gang House Item",                    /* 183 0xB7 ABL_GANGITEM        */
     "Gang Shop Item (controller)",        /* 184 0xB8 ABL_GANGSHOPITEM    */
     "Do not Attack if Item Nmbr",         /* 185 0xB9 ABL_NOATTACKITEM    */
     "Perfect Stealth",                    /* 186 0xBA ABL_PERFECTSTEALTH  */
     "Meditate",                           /* 187 0xBB ABL_MEDITATE        */
     NULL                                  /* 188      end of the table    */
};
