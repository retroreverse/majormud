#ifdef GCWINNT
/***************************************************************************
 *                                                                         *
 *   LJNABIL.C                                                             *
 *                                                                         *
 *   MajorMUD ability system.  Characters, races, classes, spells,         *
 *   items and monsters all carry "ability slots": an ability number (the  *
 *   ABL_ constants of majormud.h) with a value beside it.  The number     *
 *   says what the slot does, the value how much (or which spell, message  *
 *   or item it refers to).  The ability names are in LJNABTXT.  This file *
 *   holds the lookups the rest of the game uses to ask "how much          *
 *   of an ability does this character or monster have, counting every     *
 *   source?" and "does anything give it this ability?", the same lookups  *
 *   for a single item or spell record, and the code that rebuilds a       *
 *   character's ability-driven ("dynamic") stats: attack and defence      *
 *   bonuses, damage resistance, energy use, healing and mana rates, room  *
 *   light, and the status effects such as Confusion, Blindness and Hold.  *
 *   Its main users are the character update code (LJNUTIL), spell         *
 *   casting (LJNSPELL), combat (LJNCOMBT), monster behaviour (LJNMONST)   *
 *   and the commands.                                                     *
 *                                                                         *
 **************************************************************************/
#else
/***************************************************************************
 *                                                                         *
 *   LJNABIL.C                                                             *
 *                                                                         *
 *   MajorMUD ability system.  Characters, races, classes, spells,         *
 *   items and monsters all carry "ability slots": an ability number (the  *
 *   ABL_ constants of majormud.h) with a value beside it.  The number     *
 *   says what the slot does, the value how much (or which spell, message  *
 *   or item it refers to).  This file holds the table of ability names    *
 *   (abilnames), the lookups the rest of the game uses to ask "how much   *
 *   of an ability does this character or monster have, counting every     *
 *   source?" and "does anything give it this ability?", the same lookups  *
 *   for a single item or spell record, and the code that rebuilds a       *
 *   character's ability-driven ("dynamic") stats: attack and defence      *
 *   bonuses, damage resistance, energy use, healing and mana rates, room  *
 *   light, and the status effects such as Confusion, Blindness and Hold.  *
 *   Its main users are the character update code (LJNUTIL), spell         *
 *   casting (LJNSPELL), combat (LJNCOMBT), monster behaviour (LJNMONST)   *
 *   and the commands.                                                     *
 *                                                                         *
 **************************************************************************/
#endif

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

#define NOBEST     (-32000)        /* start of a best-value total:         */
                                   /*   nothing found yet (0 at the end)   */
#ifndef GCWINNT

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
#endif

/*
Works out how much of one ability a character has, counting everything
that can give a character abilities, in this order: the character's own
ability slots, the spells cast on it, its race, its class, the items it
wears, the weapon it wields, and the items it only carries (except
weapons and wearable items, which count only when wielded or worn).  This
is the main ability query of the game: secondary stats, combat, spell
casting and movement all call it (48 call sites in other files).

The character is either given by user number, or by pointer when usernum
is -1.  A second ability can be totalled in the same pass: its total goes
to *value2 (pass NULL when only one ability is wanted).

Most abilities add up over all sources.  A few do not stack: for them the
best (highest) single value counts.  Those totals start at NOBEST, so that
a negative value can still be the best one, and a NOBEST left at the end
means "nothing gives it" and becomes 0.

A spell cast on the character that carries "Negate ability" (ABL_NEGATE)
with the ability's number as its value cancels the ability: the result is
0.  With value2 NULL the function returns 0 at once; otherwise the
negation is remembered and applied at the end.  Returns the total of the
first ability.  When there is no character or ability is 0, the result is
0 and *value2 is not set (it keeps whatever the caller had in it).
*/
int EXPORT
get_user_ability_value(            /* total of an ability for a character  */
int ability,                       /*   ability number (ABL_)              */
int usernum,                       /*   user number, -1 to use plr         */
struct player *plr,                /*   the character (if usernum is -1)   */
int ability2,                      /*   second ability number              */
int *value2)                       /*   its total, or NULL                 */
{
     int value=0;
     struct race *rac;
     struct class *cls;
     struct spell *spl;
     struct item *itm;
     int i;
     int addup=1;
     int addup2=1;
     char negated=0;
     char negated2=0;
     int j;
     int itemval;

     /* find the character's record when a user number was given           */
     if (usernum != -1) {
          plr=get_player(usernum);
     }
     if (plr != NULL && ability != ABL_NONE) {
          /*
          The abilities that do not stack: Alter AV (Bless), (Curse) and
          the third attack value, Confusion, Damaging shield, Alter Energy
          Usage and Confuse Message.  The best value counts, so the total
          starts at NOBEST and keeps the highest value found.
          */
          switch (ability) {
          case ABL_AVBLESS:
          case ABL_CONFUSION:
          case ABL_DAMAGESHIELD:
          case ABL_ENERGYUSE:
          case ABL_CONFUSEMSG:
          case ABL_AVCURSE:
          case ABL_AVTHIRD:
               value=NOBEST;
               addup=0;
               break;
          }
          /* the same rule for the second ability, if one is wanted        */
          if (value2 != NULL) {
               *value2=0;
               switch (ability2) {
               case ABL_AVBLESS:
               case ABL_CONFUSION:
               case ABL_DAMAGESHIELD:
               case ABL_ENERGYUSE:
               case ABL_CONFUSEMSG:
               case ABL_AVCURSE:
               case ABL_AVTHIRD:
                    addup2=0;
                    *value2=NOBEST;
                    break;
               }
          }
          /* 1. the character's own ability slots (trained or given)       */
          for (i=0 ; i < NABILITY ; i++) {
               if (plr->abils[i] == ability) {
                    if (addup) {   /* stacking: add it to the total        */
                         value+=plr->abilvals[i];
                    }
                    else if (plr->abilvals[i] > value) {  /* else the best */
                         value=plr->abilvals[i];
                    }
               }
               /* the second ability, by the same rules                    */
               if (value2 != NULL && plr->abils[i] == ability2) {
                    if (addup2) {
                         *value2+=plr->abilvals[i];
                    }
                    else if (plr->abilvals[i] > *value2) {
                         *value2=plr->abilvals[i];
                    }
               }
          }
          /* 2. the spells currently cast on the character                 */
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    spl=get_spell_data(plr->spells[i]);
                    if (spl != NULL) {
                         for (j=0 ; j < NRECABILS ; j++) {
                              if (spl->abilities[j] == ability) {
                                   /*
                                   A spell slot whose value is 0 takes the
                                   value rolled when the spell was cast
                                   (the character's spellvals[]).
                                   */
                                   if (spl->abilvals[j] != 0) {
                                        if (addup) {
                                             value+=spl->abilvals[j];
                                        }
                                        else if (spl->abilvals[j] > value) {
                                             value=spl->abilvals[j];
                                        }
                                   }
                                   else if (addup) {
                                        value+=plr->spellvals[i];
                                   }
                                   else if (plr->spellvals[i] > value) {
                                        value=plr->spellvals[i];
                                   }
                              }
                              /*
                              "Negate ability" naming this ability cancels
                              it: at once when only one ability is wanted,
                              otherwise at the end (see negated below).
                              */
                              if (spl->abilities[j] == ABL_NEGATE
                               && spl->abilvals[j] == ability) {
                                   if (value2 != NULL) {
                                        negated=1;
                                   }
                                   else {
                                        return(0);              /* negated */
                                   }
                              }
                              /* the same two tests for the second ability */
                              if (value2 != NULL) {
                                   if (spl->abilities[j] == ability2) {
                                        if (spl->abilvals[j] != 0) {
                                             if (addup2) {
                                                  *value2+=spl->abilvals[j];
                                             }
                                             else if (spl->abilvals[j]
                                                       > *value2) {
                                                  *value2=spl->abilvals[j];
                                             }
                                        }
                                        else if (addup2) {
                                             *value2+=plr->spellvals[i];
                                        }
                                        else if (plr->spellvals[i] > *value2) {
                                             *value2=plr->spellvals[i];
                                        }
                                   }
                                   if (spl->abilities[j] == ABL_NEGATE
                                    && spl->abilvals[j] == ability2) {
                                        negated2=1;
                                   }
                              }
                         }
                    }
               }
          }
          /* 3. the character's race                                       */
          rac=get_race_data(plr->race);
          if (rac != NULL) {
               for (i=0 ; i < NRECABILS ; i++) {
                    if (rac->abilities[i] == ability) {
                         if (addup) {
                              value+=rac->abilvals[i];
                         }
                         else if (rac->abilvals[i] > value) {
                              value=rac->abilvals[i];
                         }
                    }
                    /* the second ability                                  */
                    if (value2 != NULL && rac->abilities[i] == ability2) {
                         if (addup2) {
                              *value2+=rac->abilvals[i];
                         }
                         else if (rac->abilvals[i] > *value2) {
                              *value2=rac->abilvals[i];
                         }
                    }
               }
          }
          /* 4. the character's class                                      */
          cls=get_class_data(plr->class);
          if (cls != NULL) {
               for (i=0 ; i < NRECABILS ; i++) {
                    if (cls->abilities[i] == ability) {
                         if (addup) {
                              value+=cls->abilvals[i];
                         }
                         else if (cls->abilvals[i] > value) {
                              value=cls->abilvals[i];
                         }
                    }
                    /* the second ability                                  */
                    if (value2 != NULL && cls->abilities[i] == ability2) {
                         if (addup2) {
                              *value2+=cls->abilvals[i];
                         }
                         else if (cls->abilvals[i] > *value2) {
                              *value2=cls->abilvals[i];
                         }
                    }
               }
          }
          /*
          5. the items worn.  get_item_ability_value() gives the value of
          the item's first slot with that ability, or 0 when it has none.
          */
          for (i=0 ; i < NWORN ; i++) {
               if (plr->worn[i] != 0L) {
                    itm=get_item_data(plr->worn[i]);
                    if (itm != NULL) {
                         itemval=get_item_ability_value(ability,0L,itm);
                         if (addup) {
                              value+=itemval;
                         }
                         else if (value < itemval) {
                              value=itemval;
                         }
                         /* the second ability from the same item          */
                         if (value2 != NULL) {
                              itemval=get_item_ability_value(ability2,0L,itm);
                              if (addup2) {
                                   *value2+=itemval;
                              }
                              else if (*value2 < itemval) {
                                   *value2=itemval;
                              }
                         }
                    }
               }
          }
          /* 6. the wielded weapon                                         */
          if (plr->weapon != 0L) {
               itm=get_item_data(plr->weapon);
               if (itm != NULL) {
                    itemval=get_item_ability_value(ability,0L,itm);
                    if (addup) {
                         value+=itemval;
                    }
                    else if (value < itemval) {
                         value=itemval;
                    }
                    /* the second ability from the same item               */
                    if (value2 != NULL) {
                         itemval=get_item_ability_value(ability2,0L,itm);
                         if (addup2) {
                              *value2+=itemval;
                         }
                         else if (*value2 < itemval) {
                              *value2=itemval;
                         }
                    }
               }
          }
          /*
          7. the items only carried in the inventory.  Weapons and items
          with a wear location count only when wielded or worn (above),
          so a spare sword or an unworn ring in the pack gives nothing.
          */
          for (i=0 ; i < NINVITEMS ; i++) {
               if (plr->items[i] != 0L) {
                    itm=get_item_data(plr->items[i]);
                    if (itm != NULL && itm->type != ITEM_WEAPON
                     && itm->worn == WORN_NOWHERE) {
                         itemval=get_item_ability_value(ability,0L,itm);
                         if (addup) {
                              value+=itemval;
                         }
                         else if (value < itemval) {
                              value=itemval;
                         }
                         /* the second ability from the same item          */
                         if (value2 != NULL) {
                              itemval=get_item_ability_value(ability2,0L,itm);
                              if (addup2) {
                                   *value2+=itemval;
                              }
                              else if (*value2 < itemval) {
                                   *value2=itemval;
                              }
                         }
                    }
               }
          }
     }
     /*
     The results.  A negation found among the spells wins over every
     source; then a best-value total that found nothing becomes 0.
     */
     if (negated) {
          value=0;
     }
     if (value2 != NULL && negated2) {
          *value2=0;
     }
     /* a best-value total that found nothing is 0                         */
     if (value == NOBEST) {
          value=0;
     }
     if (value2 != NULL && *value2 == NOBEST) {
          *value2=0;
     }
     return(value);
}

/*
Tells whether anything gives a character an ability at all, without
adding up values: the spells cast on it, its race, its class, its own
ability slots, the items it wears, its weapon, and the items it only
carries (except weapons and wearable items, as in the function above).
The character is given by user number, or by pointer when usernum is -1.
Used where only the presence of an ability matters: spell casting, the
secondary stats, training, the status display and commands such as BASH
and SNEAK.  Returns 1 if some source has the
ability, 0 if none does (also when there is no character or ability is
0).  Unlike get_user_ability_value(), "Negate ability" is not looked at.
*/
char EXPORT
user_has_ability(                  /* does anything give a character it?   */
int ability,                       /*   ability number (ABL_)              */
int usernum,                       /*   user number, -1 to use plr         */
struct player *plr)                /*   the character (if usernum is -1)   */
{
     struct race *rac;
     struct class *cls;
     struct spell *spl;
     struct item *itm;
     int i;
     int j;

     /* find the character's record when a user number was given           */
     if (usernum != -1) {
          plr=get_player(usernum);
     }
     if (plr != NULL && ability != ABL_NONE) {
          /* the spells currently cast on the character                    */
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    spl=get_spell_data(plr->spells[i]);
                    if (spl != NULL) {
                         for (j=0 ; j < NRECABILS ; j++) {
                              /*
                              (sic) The "slot is in use" test reads slot i
                              (the index of the spell on the character)
                              instead of slot j, so the spell's abilities
                              are found only while its slot i is not
                              empty.  i is below NSPELLCAST (10), so the
                              read stays inside the record's ten slots.
                              */
                              if (spl->abilities[i] != 0
                               && spl->abilities[j] == ability) {
                                   return(1);
                              }
                         }
                    }
               }
          }
          /* the character's race                                          */
          rac=get_race_data(plr->race);
          if (rac != NULL) {
               for (i=0 ; i < NRECABILS ; i++) {
                    if (rac->abilities[i] != 0
                     && rac->abilities[i] == ability) {
                         return(1);
                    }
               }
          }
          /* the character's class                                         */
          cls=get_class_data(plr->class);
          if (cls != NULL) {
               for (i=0 ; i < NRECABILS ; i++) {
                    if (cls->abilities[i] != 0
                     && cls->abilities[i] == ability) {
                         return(1);
                    }
               }
          }
          /* the character's own ability slots                             */
          for (i=0 ; i < NABILITY ; i++) {
               if (plr->abils[i] != 0 && plr->abils[i] == ability) {
                    return(1);
               }
          }
          /* the items worn and the wielded weapon, looked up by number    */
          for (i=0 ; i < NWORN ; i++) {
               if (plr->worn[i] != 0L
                && item_has_ability(ability,plr->worn[i],NULL)) {
                    return(1);
               }
          }
          if (plr->weapon != 0L
           && item_has_ability(ability,plr->weapon,NULL)) {
               return(1);
          }
          /*
          The items only carried: weapons and wearable items do not count
          here.  The record is read once for the type test, and
          item_has_ability() reads it again by number.
          */
          for (i=0 ; i < NINVITEMS ; i++) {
               if (plr->items[i] != 0L) {
                    itm=get_item_data(plr->items[i]);
                    if (itm != NULL && itm->type != ITEM_WEAPON
                     && itm->worn == WORN_NOWHERE
                     && item_has_ability(ability,plr->items[i],NULL)) {
                         return(1);
                    }
               }
          }
     }
     return(0);
}

/*
The monster counterpart of get_user_ability_value(): how much of one
ability an active monster has, counting the spells cast on it, its
known-monster record (the template it was generated from), the items it
carries, its weapon and its worn item.  Unlike a character's pack, every
item a monster carries counts.  Combat, spell casting and the monster
description call it.

The monster is given by active monster number, or by pointer when monnum
is 0.  known may pass its known-monster record when the caller already
has it; with NULL it is looked up here.

The non-stacking abilities are those of characters plus the elemental
defences and resistances (Alter Cold and Hot Attack Damage (Defence),
Resist Stone, Resist Lightning): for them the best value counts.  A spell
on the monster that carries "Negate ability" for this ability makes the
function return 0 at once.  Returns the total, or 0 when there is no
monster.
*/
int EXPORT
get_monster_ability_value(         /* total of an ability for a monster    */
int ability,                       /*   ability number (ABL_)              */
unsigned long monnum,              /*   active monster number, 0 for mon   */
struct actmon *mon,                /*   the active monster (if monnum 0)   */
struct monster *known)             /*   its known monster, or NULL         */
{
     int value=0;
     struct spell *spl;
     int i;
     char addup=1;
     int j;
     int itemval;

     /* find the active monster when a number was given                    */
     if (monnum > 0L) {
          mon=get_monster_data(monnum);
     }
     if (mon != NULL) {
          /* the monster's template record, unless the caller passed it    */
          if (known == NULL) {
               known=get_known_monster_data(mon->knownnum);
          }
          /*
          The abilities that do not stack for monsters: the best value
          counts, so the total starts at NOBEST.
          */
          switch (ability) {
          case ABL_COLDDEFENCE:
          case ABL_HOTDEFENCE:
          case ABL_AVBLESS:
          case ABL_RESISTSTONE:
          case ABL_RESISTLIGHTNING:
          case ABL_CONFUSION:
          case ABL_DAMAGESHIELD:
          case ABL_ENERGYUSE:
          case ABL_CONFUSEMSG:
          case ABL_AVCURSE:
          case ABL_AVTHIRD:
               addup=0;
               value=NOBEST;
               break;
          }
          /* the spells currently cast on the monster                      */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (mon->spells[i] != 0) {
                    spl=get_spell_data(mon->spells[i]);
                    if (spl != NULL) {
                         for (j=0 ; j < NRECABILS ; j++) {
                              if (spl->abilities[j] == ability) {
                                   /*
                                   A spell slot whose value is 0 takes the
                                   value rolled when the spell was cast
                                   (the monster's spellvals[]).
                                   */
                                   if (spl->abilvals[j] != 0) {
                                        if (addup) {
                                             value+=spl->abilvals[j];
                                        }
                                        else if (spl->abilvals[j] > value) {
                                             value=spl->abilvals[j];
                                        }
                                   }
                                   else if (addup) {
                                        value+=mon->spellvals[i];
                                   }
                                   else if (mon->spellvals[i] > value) {
                                        value=mon->spellvals[i];
                                   }
                              }
                              /* "Negate ability" for this one: none at all */
                              if (spl->abilities[j] == ABL_NEGATE
                               && spl->abilvals[j] == ability) {
                                   return(0);
                              }
                         }
                    }
               }
          }
          /* the known-monster (template) record                           */
          if (known != NULL) {
               for (i=0 ; i < NRECABILS ; i++) {
                    if (known->abilities[i] == ability) {
                         if (addup) {
                              value+=known->abilvals[i];
                         }
                         else if (known->abilvals[i] > value) {
                              value=known->abilvals[i];
                         }
                    }
               }
          }
          /* every item the monster carries, looked up by item number      */
          for (i=0 ; i < NMONITEMS ; i++) {
               if (mon->items[i] != 0L) {
                    itemval=get_item_ability_value(ability,mon->items[i],NULL);
                    if (addup) {
                         value+=itemval;
                    }
                    else if (value < itemval) {
                         value=itemval;
                    }
               }
          }
          /* its weapon                                                    */
          if (mon->weapon != 0L) {
               itemval=get_item_ability_value(ability,mon->weapon,NULL);
               if (addup) {
                    value+=itemval;
               }
               else if (value < itemval) {
                    value=itemval;
               }
          }
          /* and the one item it wears                                     */
          if (mon->wornitem != 0L) {
               itemval=get_item_ability_value(ability,mon->wornitem,NULL);
               if (addup) {
                    value+=itemval;
               }
               else if (value < itemval) {
                    value=itemval;
               }
          }
     }
     /* a best-value total that found nothing is 0                         */
     if (value == NOBEST) {
          value=0;
     }
     return(value);
}

/*
Tells whether anything gives an active monster an ability: the spells
cast on it, its known-monster record (looked up here when known is
NULL), the items it carries, its weapon and its worn item.  The monster
is given by active monster number, or by pointer when monnum is 0; note
that monnum is a 16-bit number here, while get_monster_ability_value()
takes a long one.  Used by spell casting, combat and monster movement
(among them the test whether a monster can see a player).  Returns 1 if
some source has the ability, else 0.

(sic) Before anything else it reads the active number of the monster
that mon points to and returns 0 when that number is 65535.  This happens
before monnum is looked at, so a caller that passes a monster number
with mon NULL makes it read through a NULL pointer, and the pointer's
monster decides the 65535 test even when monnum names another one.
65535 appears to mark an active monster slot that holds no real monster
(inferred; LJNACMB uses 0xFFFF as "no monster" in the same way).
*/
char EXPORT
monster_has_ability(               /* does anything give a monster it?     */
int ability,                       /*   ability number (ABL_)              */
unsigned monnum,                   /*   active monster number, 0 for mon   */
struct actmon *mon,                /*   the active monster (if monnum 0)   */
struct monster *known)             /*   its known monster, or NULL         */
{
     struct spell *spl;
     int i;
     int j;

     /* (sic) reads mon before monnum is looked at (see above)             */
     if (mon->number == 65535L) {
          return(0);
     }
     /* find the active monster when a number was given                    */
     if (monnum > 0) {
          mon=get_monster_data(monnum);
     }
     if (mon != NULL) {
          /* the spells currently cast on the monster                      */
          for (i=0 ; i < NMONSPELLS ; i++) {
               if (mon->spells[i] != 0) {
                    spl=get_spell_data(mon->spells[i]);
                    if (spl != NULL) {
                         for (j=0 ; j < NRECABILS ; j++) {
                              if (spl->abilities[j] == ability) {
                                   return(1);
                              }
                         }
                    }
               }
          }
          /* the known-monster (template) record                           */
          if (known == NULL) {
               known=get_known_monster_data(mon->knownnum);
          }
          if (known != NULL) {
               for (i=0 ; i < NRECABILS ; i++) {
                    if (known->abilities[i] == ability) {
                         return(1);
                    }
               }
          }
          /* the items it carries, its weapon and its worn item            */
          for (i=0 ; i < NMONITEMS ; i++) {
               if (mon->items[i] != 0L
                && item_has_ability(ability,mon->items[i],NULL)) {
                    return(1);
               }
          }
          if (mon->weapon != 0L
           && item_has_ability(ability,mon->weapon,NULL)) {
               return(1);
          }
          if (mon->wornitem != 0L
           && item_has_ability(ability,mon->wornitem,NULL)) {
               return(1);
          }
     }
     return(0);
}

/*
Reads one ability from a single item: the value of the first of the
item's twenty ability slots that holds this ability number.  The item is
given by its record (item), or, when item is NULL, by item number, which
is then looked up.  Returns that value, or 0 when the item has no such
slot, cannot be found, or neither item nor itemnum was given.  If an
item carries the same ability twice, only the first slot counts.
Callers: the character and monster totals above, combat, spell casting
and the nightly cleanup (ljngame_mcurou()), which reads the cleanup
abilities of items.
*/
int EXPORT
get_item_ability_value(            /* value of an ability on an item       */
int ability,                       /*   ability number (ABL_)              */
unsigned long itemnum,             /*   item number (if item is NULL)      */
struct item *item)                 /*   the item record, or NULL           */
{
     struct item *rec;
     int i;

     /* a record passed in wins; otherwise look the number up              */
     if (item != NULL) {
          rec=item;
     }
#ifdef GCWINNT
     else if (itemnum != 0L) {
          rec=get_item_data(itemnum);
#else
     else if (itemnum == 0L) {
          return(0);
#endif
     }
     else {
#ifdef GCWINNT
          return(0);
#else
          rec=get_item_data(itemnum);
#endif
     }
     /* the first slot with this ability gives the value                   */
     if (rec != NULL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               if (rec->abilities[i] == ability) {
                    return(rec->abilvals[i]);
               }
          }
     }
     return(0);
}

/*
Tells whether a single item has an ability in any of its slots.  Note the
order, the opposite of get_item_ability_value(): a non-zero item number
is looked up and wins over the record pointer, which is used only when
itemnum is 0.  Returns 1 if the item has the ability, else 0 (also when
the item cannot be found).  Used wherever an item's own behaviour
depends on an ability: user_can_use(), wearing, wielding, dropping,
giving, selling, stocking and hiding items, the nightly cleanup
(ljngame_mcurou()) and the yes/no tests above.
*/
char EXPORT
item_has_ability(                  /* does an item have an ability?        */
int ability,                       /*   ability number (ABL_)              */
unsigned long itemnum,             /*   item number, 0 to use item         */
struct item *item)                 /*   the item record (if itemnum 0)     */
{
     struct item *rec;
     int i;

     /* a non-zero item number wins over the record passed in              */
     rec=item;
     if (itemnum != 0L) {
          rec=get_item_data(itemnum);
     }
     /* look through the item's ability slots                              */
     if (rec != NULL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               if (rec->abilities[i] == ability) {
                    return(1);
               }
          }
     }
     return(0);
}

/*
Reads one ability from a single spell record: the value of the first of
the spell's ten ability slots that holds this ability number.  The spell
is given by number, or by record when spellnum is 0.  Returns that value,
or 0 when the spell has no such slot or cannot be found.  A value of 0
in a spell slot means "the value rolled when the spell is cast" to the
totals above, so callers that need the actual amount must allow for it.
Used by the spell messages, combat, the status display and the user and
monster descriptions.
*/
int EXPORT
get_spell_ability_value(           /* value of an ability on a spell       */
int ability,                       /*   ability number (ABL_)              */
unsigned spellnum,                 /*   spell number, 0 to use spell       */
struct spell *spell)               /*   the spell record (if spellnum 0)   */
{
     int i;

     /* look the spell up when a number was given                          */
     if (spellnum != 0) {
          spell=get_spell_data(spellnum);
     }
     /* the first slot with this ability gives the value                   */
#ifdef GCWINNT
     if (spell == NULL) {
          return(0);
     }
     for (i=0 ; i < NRECABILS ; i++) {
          if (spell->abilities[i] == ability) {
               return(spell->abilvals[i]);
#else
     if (spell != NULL) {
          for (i=0 ; i < NRECABILS ; i++) {
               if (spell->abilities[i] == ability) {
                    return(spell->abilvals[i]);
               }
#endif
          }
     }
     return(0);
}

/*
Tells whether a single spell has an ability in any of its slots.  The
spell is given by number, or by record when spellnum is 0.  Returns 1 if
it has, else 0.  This one returns an int, unlike the char of the other
yes/no functions (its callers test the whole register).  Used mainly
by user_can_use_spell() and by spell casting and combat.
*/
int EXPORT
spell_has_ability(                 /* does a spell have an ability?        */
int ability,                       /*   ability number (ABL_)              */
unsigned spellnum,                 /*   spell number, 0 to use spell       */
struct spell *spell)               /*   the spell record (if spellnum 0)   */
{
     int i;

     /* look the spell up when a number was given                          */
     if (spellnum != 0) {
          spell=get_spell_data(spellnum);
     }
     /* look through the spell's ability slots                             */
#ifdef GCWINNT
     if (spell == NULL) {
          return(0);
     }
     for (i=0 ; i < NRECABILS ; i++) {
          if (spell->abilities[i] == ability) {
               return(1);
#else
     if (spell != NULL) {
          for (i=0 ; i < NRECABILS ; i++) {
               if (spell->abilities[i] == ability) {
                    return(1);
               }
#endif
          }
     }
     return(0);
}

/*
Applies one ability slot to a character's dynamic (ability-driven) stats.
The function update_dynamic_stats() below calls it for every slot of
every source after clearing those stats.  Most abilities add their
value to a bonus field.  Alter AV (Bless), Alter AV (Curse) and the
third attack value share avbonus and keep the best value.  Alter Energy
Usage is averaged with what earlier sources gave, so with several
sources the result depends on their order.  The status abilities
(Confusion, Mute, Paralyze, Blind User, See Hidden, Slowness, Quickness,
Hold person, Flee) only set their flag bit; their value does not matter
here.  Every other ability (including "Negate
ability", which update_dynamic_stats() handles itself) changes nothing.
*/
void EXPORT
update_dynamic_with_ability(       /* apply an ability to dynamic stats    */
struct player *plr,                /*   the character                      */
int ability,                       /*   ability number (ABL_)              */
int value)                         /*   the slot's value                   */
{
     switch (ability) {
     case ABL_NONE:                /* empty slot                           */
          break;
     case ABL_AVBLESS:             /* the three attack value abilities:    */
     case ABL_AVCURSE:             /*   the best one counts                */
     case ABL_AVTHIRD:
          if (plr->avbonus < value) {
               plr->avbonus=value;
          }
          break;
     case ABL_DEFENCE:             /* armour class (defence) bonus         */
          plr->acbonus+=value;
          break;
     case ABL_DAMAGE:              /* damage bonus when attacking          */
          plr->dmgbonus+=value;
          break;
     case ABL_CRITICAL:            /* critical hit chance                  */
          plr->critbonus+=value;
          break;
     case ABL_DAMAGERESIST:        /* damage resistance                    */
          plr->drbonus+=value;
          break;
     case ABL_DRPERCENT:           /* damage resistance in percent         */
          plr->drpct+=value;
          break;
     case ABL_ENERGYUSE:           /* energy use: averaged with what       */
          if (plr->energyuse != 0) {               /* earlier sources gave */
               plr->energyuse=(plr->energyuse+value)/2;
          }
          else {
               plr->energyuse=value;
          }
          break;
     case ABL_SHIELD:              /* protective shield                    */
          plr->shield+=value;
          break;
     case ABL_DEFENCEMOD:          /* defence modifier                     */
          plr->defmod+=value;
          break;
     case ABL_HEALRATE:            /* hit point regeneration               */
          plr->healrate+=value;
          break;
     case ABL_MANARATE:            /* mana regeneration                    */
          plr->manarate+=value;
          break;
     case ABL_CONFUSION:           /* the status abilities set a flag      */
          plr->status|=ST_CONFUSED;
          break;
     case ABL_MUTE:
          plr->status|=ST_MUTE;
          break;
     case ABL_PARALYZE:
          plr->status|=ST_PARALYSED;
          break;
     case ABL_BLINDUSER:
          plr->status|=ST_BLIND;
          break;
     case ABL_SEEHIDDEN:
          plr->status|=ST_SEEHIDDEN;
          break;
     case ABL_SLOWNESS:
          plr->status2|=ST2_SLOWED;
          break;
     case ABL_QUICKNESS:
          plr->status2|=ST2_QUICKENED;
          break;
     case ABL_HOLDPERSON:
          plr->status2|=ST2_HELD;
          break;
     case ABL_FLEE:                /* too afraid to fight                  */
          plr->status2|=ST2_AFRAID;
          break;
     case ABL_ROOMLIGHT:           /* light the character adds (inferred)  */
          plr->roomlight+=value;
          break;
#ifdef GCWINNT
     default:
          break;
#endif
     }
}

/*
Undoes one ability on a character's dynamic stats: the bonus field the
ability feeds is set back to 0, or its status flag is cleared.  It is
called by update_dynamic_stats() for each "Negate ability" slot of the
spells cast on the character, with the slot's value (the number of the
ability to cancel).  The whole field is cleared, whatever source gave
it: negating Alter Defence Value removes the defence bonus of items and
race as well.  Abilities without a case are left alone.
*/
void EXPORT
negate_dynamic_with_ability(       /* undo an ability on dynamic stats     */
struct player *plr,                /*   the character                      */
int ability)                       /*   ability number (ABL_) to cancel    */
{
     switch (ability) {
     case ABL_NONE:                /* nothing to cancel                    */
          break;
     case ABL_AVBLESS:             /* the three attack value abilities     */
     case ABL_AVCURSE:
     case ABL_AVTHIRD:
          plr->avbonus=0;
          break;
     case ABL_DEFENCE:             /* the bonus fields go back to 0        */
          plr->acbonus=0;
          break;
     case ABL_DAMAGE:
          plr->dmgbonus=0;
          break;
     case ABL_CRITICAL:
          plr->critbonus=0;
          break;
     case ABL_DAMAGERESIST:
          plr->drbonus=0;
          break;
     case ABL_DRPERCENT:
          plr->drpct=0;
          break;
     case ABL_ENERGYUSE:           /* 0: no energy use change              */
          plr->energyuse=0;
          break;
     case ABL_SHIELD:              /* protective shield gone               */
          plr->shield=0;
          break;
     case ABL_DEFENCEMOD:
          plr->defmod=0;
          break;
     case ABL_CONFUSION:           /* the status flags are cleared         */
          plr->status&=~ST_CONFUSED;
          break;
     case ABL_MUTE:
          plr->status&=~ST_MUTE;
          break;
     case ABL_PARALYZE:
          plr->status&=~ST_PARALYSED;
          break;
     case ABL_BLINDUSER:
          plr->status&=~ST_BLIND;
          break;
     case ABL_SEEHIDDEN:
          plr->status&=~ST_SEEHIDDEN;
          break;
     case ABL_SLOWNESS:            /* flags of the second status word      */
          plr->status2&=~ST2_SLOWED;
          break;
     case ABL_QUICKNESS:
          plr->status2&=~ST2_QUICKENED;
          break;
     case ABL_HOLDPERSON:
          plr->status2&=~ST2_HELD;
          break;
     case ABL_FLEE:
          plr->status2&=~ST2_AFRAID;
          break;
     case ABL_HEALRATE:            /* regeneration rates and light         */
          plr->healrate=0;
          break;
     case ABL_MANARATE:
          plr->manarate=0;
          break;
     case ABL_ROOMLIGHT:
          plr->roomlight=0;
          break;
#ifdef GCWINNT
     default:
          break;
#endif
     }
}

/*
Recalculates a character's dynamic (ability-driven) stats from scratch.
It clears the stat fields and the status flags that abilities set, then
applies every ability slot of every source, in the same order as the
totals of get_user_ability_value(): the character's own slots, the spells
cast on it, its race, its class, its worn items, its weapon, and the items it
only carries (not weapons, not wearable).  A spell slot without a fixed
value uses the value rolled when the spell was cast.  Finally each
"Negate ability" slot of those spells cancels the ability its value
names.  Only spells can negate: the ability on a race, class or item is
passed to update_dynamic_with_ability(), which ignores it.  Called when
secondary stats are recalculated, by the slow update of a character, by
the input handler, by the attack command and by the confusion check.
Does nothing when plr is NULL.
*/
void EXPORT
update_dynamic_stats(              /* recalculate ability-driven stats     */
struct player *plr)                /*   character to update                */
{
     struct race *rac;
     struct class *cls;
     struct spell *spl;
     struct item *itm;
     int i;
     int j;
     char negate;
#ifdef GCWINNT
     plr=plr;
     plr=plr;
#else

#endif
     negate=0;                     /* no Negate ability seen yet           */
     if (plr == NULL) {
          return;
     }
     /*
     Clear everything the abilities set: the status flags (Confusion,
     Mute, Paralyze, Blind User, See Hidden; Slowness, Quickness, Hold
     person, Flee) and the bonus fields.  avbonus keeps the best value,
     so it starts at NOBEST.
     */
     plr->status&=~ST_FROMABILS;
     plr->status2&=~ST2_FROMABILS;
     plr->avbonus=NOBEST;
     /* the summed bonus fields start from nothing                         */
     plr->acbonus=0;
     plr->dmgbonus=0;
     plr->critbonus=0;
     plr->drbonus=0;
     plr->drpct=0;
     plr->energyuse=0;
     plr->shield=0;
     plr->defmod=0;
     plr->healrate=0;
     plr->manarate=0;
     plr->roomlight=0;
     /* 1. the character's own ability slots                               */
     for (i=0 ; i < NABILITY ; i++) {
          if (plr->abils[i] != 0) {
               update_dynamic_with_ability(plr,plr->abils[i],plr->abilvals[i]);
          }
     }
     /*
     2. the spells cast on the character.  "Negate ability" slots are only
     noted here and handled at the end, once every source has been applied.
     */
     for (i=0 ; i < NSPELLCAST ; i++) {
          if (plr->spells[i] != 0) {
               spl=get_spell_data(plr->spells[i]);
               if (spl != NULL) {
                    for (j=0 ; j < NRECABILS ; j++) {
                         if (spl->abilities[j] != 0) {      /* slot in use */
                              if (spl->abilities[j] == ABL_NEGATE) {
                                   negate=1;
                              }
                              else if (spl->abilvals[j] != 0) {
                                   update_dynamic_with_ability(plr,
                                        spl->abilities[j],spl->abilvals[j]);
                              }
                              else {     /* no fixed value: the rolled one */
                                   update_dynamic_with_ability(plr,
                                        spl->abilities[j],plr->spellvals[i]);
                              }
                         }
                    }
               }
          }
     }
     /* 3. the character's race                                            */
     rac=get_race_data(plr->race);
     if (rac != NULL) {
          for (i=0 ; i < NRECABILS ; i++) {
               if (rac->abilities[i] != 0) {
                    update_dynamic_with_ability(plr,rac->abilities[i],
                                                rac->abilvals[i]);
               }
          }
     }
     /* 4. the character's class                                           */
     cls=get_class_data(plr->class);
     if (cls != NULL) {
          for (i=0 ; i < NRECABILS ; i++) {
               if (cls->abilities[i] != 0) {
                    update_dynamic_with_ability(plr,cls->abilities[i],
                                                cls->abilvals[i]);
               }
          }
     }
     /* 5. the items worn                                                  */
     for (i=0 ; i < NWORN ; i++) {
          if (plr->worn[i] != 0L) {
               itm=get_item_data(plr->worn[i]);
               if (itm != NULL) {
                    for (j=0 ; j < NITEMABILS ; j++) {
                         if (itm->abilities[j] != 0) {
                              update_dynamic_with_ability(plr,
                                   itm->abilities[j],itm->abilvals[j]);
                         }
                    }
               }
          }
     }
     /* 6. the wielded weapon                                              */
     if (plr->weapon != 0L) {
          itm=get_item_data(plr->weapon);
          if (itm != NULL) {
               for (i=0 ; i < NITEMABILS ; i++) {
                    if (itm->abilities[i] != 0) {
                         update_dynamic_with_ability(plr,itm->abilities[i],
                                                     itm->abilvals[i]);
                    }
               }
          }
     }
     /* 7. the items only carried: not weapons, not wearable               */
     for (i=0 ; i < NINVITEMS ; i++) {
          if (plr->items[i] != 0L) {
               itm=get_item_data(plr->items[i]);
               if (itm != NULL && itm->type != ITEM_WEAPON
                && itm->worn == WORN_NOWHERE) {
                    for (j=0 ; j < NITEMABILS ; j++) {
                         if (itm->abilities[j] != 0) {
                              update_dynamic_with_ability(plr,
                                   itm->abilities[j],itm->abilvals[j]);
                         }
                    }
               }
          }
     }
     /*
     8. "Negate ability": go through the spells again and cancel each
     ability that a negation slot names (its fixed value is the ability
     number; a rolled value is not used here).
     */
     if (negate) {
          for (i=0 ; i < NSPELLCAST ; i++) {
               if (plr->spells[i] != 0) {
                    spl=get_spell_data(plr->spells[i]);
                    if (spl != NULL) {
                         for (j=0 ; j < NRECABILS ; j++) {
                              if (spl->abilities[j] == ABL_NEGATE) {
                                   negate_dynamic_with_ability(plr,
                                        spl->abilvals[j]);
                              }
                         }
                    }
               }
          }
     }
     /* no attack value ability at all: no bonus                           */
     if (plr->avbonus == NOBEST) {
          plr->avbonus=0;
     }
}
