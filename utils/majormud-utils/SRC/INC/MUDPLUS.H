/***************************************************************************
 *                                                                         *
 *   MUDPLUS.H                                                             *
 *                                                                         *
 *   Records of MajorMUD Plus, and the part of MajorMUD's add-on interface *
 *   that MajorMUD Plus uses.  The structures have natural alignment.      *
 *                                                                         *
 **************************************************************************/

#define DESCSIZ     801            /* description text, 10 lines of 80     */
#define REGLINSIZ   61             /* one line of a registry               */
#define NREGLINES   10             /* lines in a registry                  */

#define DESCAPPROVED 1             /* plusdesc.flags: sysop has approved   */

struct plusdesc {                  /* genbb record "WCCMMPLS_DESC", 960    */
     char userid[30];                   /* +0x000 Character name used as the key */
     char type[25];                     /* +0x01E Description record type */
     char text[DESCSIZ];                /* +0x037 Submitted description text */
     long flags;                        /* +0x358 Approval flags */
     char spare[100];                   /* +0x35C Reserved bytes */
};

struct plusreg {                   /* genbb record "WCCMMPLS_REG"          */
     char userid[30];              /* +0x000 first name of the character */
     char type[25];                     /* +0x01E Registry record type */
     SHORT age;                    /* DOS +0x037, NT +0x038 0=worked out from the time played */
     char entry[NREGLINES][REGLINSIZ];  /* DOS +0x039, NT +0x03A Saved lines of the registry */
     long spare;                        /* DOS +0x29B, NT +0x29C Reserved field */
};

struct mudaddon {                  /* register_mud_addon() block           */
     int version;                  /*   interface version, must be 3       */
     char name[30];                /*   add-on title                       */
     void (EXPORT *menudisplay)(void);     /* adds menu lines              */
     int (EXPORT *menucommand)(void);      /* menu input, !=0 = handled    */
     int (EXPORT *userdesc)(int unum);     /* somebody looks at a player   */
     void (EXPORT *reloadini)(void);       /* INI settings reloaded        */
};

struct pubuser {                   /* retrieve_public_userinfo() result    */
     char userid[30];              /*   user-id                            */
     char name[11];                /*   first name                         */
     char lastname[19];            /*   last name                          */
     char title[20];               /*   title                              */
     char gang[20];                /*   gang name                          */
     char race[30];                /*   race name                          */
     char classname[30];           /*   class name                         */
     int level;                    /*   level                              */
     char *hairlen;                /*   hair length text                   */
     char *haircolor;              /*   hair colour text                   */
     char sparelook1;
     char *eyecolor;               /*   eye colour text                    */
     char sparelook2;
     char sex;                     /*   'M' = male                         */
     char *reputation;             /*   legal-level name                   */
     int sesstime;
     unsigned long playtime;       /*   minutes played                     */
     int lastdate;
     int lives;                    /*   lives                              */
     long wealth;                  /*   carried wealth in copper           */
};

/* exports of WCCMMUD.DLL */
void EXPORT majormud_send_mail(char *to,char *subject,char *text);
int EXPORT register_mud_addon(struct mudaddon *addon);
int EXPORT retrieve_public_userinfo(char *name,struct pubuser *info);
int EXPORT retrieve_public_usrnum_userinfo(int unum,struct pubuser *info);
int EXPORT addon_adding_life_to_user(int unum);
int EXPORT addon_adjust_user_wealth(int unum,long amount);
char * EXPORT get_mud_ini_value(char *name);

char *make_palindrome_code_a(char *s);  /* LJNMISC2: the activation code   */
