/***************************************************************************
 *                                                                         *
 *   LJNMMPLS.C                                                            *
 *                                                                         *
 *   MajorMUD Plus - Entertainment Edition: the companion module that      *
 *   plugs into MajorMUD with register_mud_addon().  It gives players a    *
 *   description of their character, a registry of personal details and    *
 *   the option to buy a life, and gives the sysop the lists to look       *
 *   after them.                                                           *
 *                                                                         *
 *   Descriptions and registries are kept in the generic database (genbb)  *
 *   under the user-id and a record type.                                  *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "mudport.h"
#include "mudplus.h"
#include "wccmmpls.h"

#define PLUSVER "1.0e-" MUDPLAT    /* version of this module               */

/* usrptr->substt */
#define SUBMAIN     1              /* main menu                            */
#define SUBDESC     2              /* description menu                     */
#define SUBDESCOK   3              /* agree to pay for a description?      */
#define SUBSYSOP    4              /* sysop's description menu             */
#define SUBVIEW     5              /* view whose description?              */
#define SUBDELETE   6              /* delete whose description?            */
#define SUBREG      7              /* registry menu                        */
#define SUBLOOKUP   8              /* look up whose registry?              */
#define SUBEDIT     9              /* which registry line?                 */
#define SUBEDLINE   10             /* new text for the line                */
#define SUBLETTER   11             /* list registries from which letter?   */
#define SUBLISTREG  12             /* listing registries                   */
#define SUBLIFEOK   13             /* agree to pay for a life?             */
#define SUBREMOVE   14             /* remove whose registry?               */
#define SUBAPPROVE  15             /* approve whose description?           */
#define SUBLISTDSC  16             /* listing descriptions                 */

/* plususr.listing */
#define LISTREGS    0              /* all registries                       */
#define LISTDESCS   1              /* descriptions waiting for approval    */

#define LINEWID     80             /* characters per description line      */
#define MAXLIVES    9              /* most lives a character can have      */
#define AGELINE     11             /* registry line that holds the age     */
#define DEMOEXPIRES dtoday(6,1,1996)
#define dtoday(m,d,y) ((((y)-1980)<<9)|((m)<<5)|(d))

struct plususr {                   /* per-channel state                    */
     long abs;                     /*   next record to list, 0=none        */
     int line;                     /*   registry line being edited         */
     int listing;                  /*   which list is running              */
     int count;                    /*   records listed so far              */
};

void EXPORT init__wccmmpls(void);
void EXPORT reload__wccmmpls(void);
void EXPORT reload_ini_settings(void);
int EXPORT majormud_plus_globals(void);
void EXPORT begin_listing_outstanding_descriptions(void);
char EXPORT charge_user_to_buy_life(int unum,struct pubuser *info);
void EXPORT add_life_to_user(int unum);
GBOOL EXPORT ljnmmpls_sttrou(void);
void EXPORT ljnmmpls_stsrou(void);
GBOOL EXPORT ljnmmpls_injrou(void);
void EXPORT plus_menu_display(void);
int EXPORT plus_menu_command(void);
int EXPORT plus_user_description(int unum);

static int plus_lonrou(void);
static GBOOL plus_lofrou(void);
static void plus_huprou(void);
static void plus_mcurou(void);
static void plus_dlarou(char *userid);
static void plus_finrou(void);
static GBOOL end_edit_description(GBOOL quit);
static char is_activated(char *code);
static void show_user_registry(char *name);

static char insubbbs=FALSE;        /* running on a sub-BBS (TCPLIB)        */
static struct plususr *plususr=NULL;    /* per-channel state               */
static int savstate=-1;            /* state to go back to on exit          */
static int savsubstt=0;            /* substate to go back to on exit       */
char demomode=FALSE;               /* demo version                         */
char sparemode=FALSE;              /* never used                           */
char plusactive=FALSE;             /* activated and accepted by the game   */
static int minyear=1000;           /* options, see WCCMMPLS.H              */
static HMCVFILE plusmb=NULL; /* MajorMUD Plus message catalog. */
static long descchrg=0L; /* BBS credits charged for a description. */
static long desccopp=0L; /* Copper charged for a description. */
static int descdays=0; /* Account days charged for a description. */
static long buylife=-1L; /* BBS credits charged for an extra life, or -1 to disable purchases. */
static long copplife=0L; /* Copper charged for an extra life. */
static int dayslife=0; /* Account days charged for an extra life. */
static char emailbuy=FALSE;        /* e-mail purchases, do not charge      */
static char *emailuser=NULL;       /* user-id that gets the e-mail         */
static int startage=0; /* Starting age used when deriving a character age. */
static int desclen=10; /* Maximum lines in a submitted description. */
static char noapproval=TRUE;       /* descriptions need no approval        */
static char approved=FALSE;        /* last description read is approved    */
static char *appruser=NULL; /* Account notified of descriptions awaiting approval. */
static char *regcolr=NULL; /* Configured color sequence for registry text. */
static char *regglob=NULL; /* Global command used to look up a registry. */
char *plusstamp=PLUSVER " (" __DATE__ " " __TIME__ ")"; /* Version and build timestamp displayed on the menu. */
char *plusver=PLUSVER; /* Plain version string for the module. */

static struct module plusmod={     /* module interface block               */
     "",
     plus_lonrou,
     ljnmmpls_sttrou,
     ljnmmpls_stsrou,
     ljnmmpls_injrou,
     plus_lofrou,
     plus_huprou,
     plus_mcurou,
     plus_dlarou,
     plus_finrou
};

static struct mudaddon plusaddon={ /* what the game is told about us       */
     3,
     "MajorMUD Plus - Entertainment",
     plus_menu_display,
     plus_menu_command,
     plus_user_description,
     reload_ini_settings
};

static struct plusdesc descrec;    /* description record                   */
static struct plusdesc *descptr;   /* description being listed             */
static struct pubuser userpub;     /* character of a user                  */
static struct plusreg regrec;      /* registry record                      */
static struct plusreg *regptr;     /* registry being listed                */
static int plusstt;                /* our module number                    */
static int addonnum;               /* our add-on number in the game        */

#define show_main_menu()                                                    \
     prfmsg(MAINMENU,plusstamp);                                            \
     if (buylife != -1L) {                                                  \
          prfmsg(LIFEOPT);                                                  \
     }                                                                      \
     if (hasmkey(SYSOPKEY)) {                                               \
          prfmsg(SYSMENU);                                                  \
     }                                                                      \
     prfmsg(MENUPMPT);                                                      \
     outprf(usrnum)

#define show_registry_menu()                                                \
     prfmsg(REGMENU);                                                       \
     if (hasmkey(SYSOPKEY)) {                                               \
          prfmsg(REGSMENU);                                                 \
     }                                                                      \
     prfmsg(REGPMPT);                                                       \
     outprf(usrnum)

/* Detect a TCPLIB sub-BBS from its configured SUBBBS setting. */
static void
check_subbbs(void)                 /* are we on a TCPLIB sub-BBS?          */
{
     char *opt;

     if (access("tcplibm.msg",0) == 0) {
          opt=msgscan("tcplibm.msg","SUBBBS");
          if (opt != NULL && !sameas(opt,"NO")) {
               insubbbs=TRUE;
          }
     }
}

/* Pause line handling on the TCPLIB sub-BBS while Plus owns the input. */
static void
pause_subbbs(int unum)             /* hold the sub-BBS's line handling     */
{
     if (insubbbs) {
          prf("\x91");
          outprf(unum);
     }
}

/* Return line handling to the TCPLIB sub-BBS. */
static void
resume_subbbs(int unum)            /* give the line back to the sub-BBS    */
{
     if (insubbbs) {
          prf("\x90");
          outprf(unum);
     }
}

/* Mark a submitted character description as approved. */
static char
approve_description(char *userid,int unum)
{
     strcpy(vdaoff(unum),"");
     setmem(&descrec,sizeof(struct plusdesc),0);
     strcpy(descrec.userid,userid);
     strcpy(descrec.type,"WCCMMPLS_DESC");
     dfaSetBlk(genbb);
     if (dfaAcqEQ(NULL,&descrec,0) == 1) {
          strcpy(vdaoff(unum),((struct plusdesc *)genbb->data)->text);
          if (!(((struct plusdesc *)genbb->data)->flags&DESCAPPROVED)) {
               ((struct plusdesc *)genbb->data)->flags|=DESCAPPROVED;
               dfaUpdateV(NULL,sizeof(struct plusdesc));
          }
     }
     dfaRstBlk();
     return(TRUE);
}

static char *
load_description(char *userid,int unum) /* read into the user's VDA        */
{
     approved=FALSE;
     strcpy(vdaoff(unum),"");
     setmem(&descrec,sizeof(struct plusdesc),0);
     strcpy(descrec.userid,userid);
     strcpy(descrec.type,"WCCMMPLS_DESC");
     dfaSetBlk(genbb);
     if (dfaAcqEQ(NULL,&descrec,0) == 1) {
          strcpy(vdaoff(unum),((struct plusdesc *)genbb->data)->text);
          if (((struct plusdesc *)genbb->data)->flags&DESCAPPROVED) {
               approved=TRUE;
          }
     }
     dfaRstBlk();
     if (strlen(vdaoff(unum)) == 0) {
          return(NULL);
     }
     return(vdaoff(unum));
}

static char *
user_description(int unum)         /* description of the user on a channel */
{
     struct usracc *acc;

     acc=uacoff(unum);
     if (acc == NULL) {
          return(NULL);
     }
     return(load_description(acc->userid,unum));
}

/* Remove a submitted character description. */
static void
delete_description(char *userid,int unum)
{
     strcpy(vdaoff(unum),"");
     setmem(&descrec,sizeof(struct plusdesc),0);
     strcpy(descrec.userid,userid);
     strcpy(descrec.type,"WCCMMPLS_DESC");
     dfaSetBlk(genbb);
     if (dfaAcqEQ(NULL,&descrec,0) == 1) {
          dfaDelete();
     }
     dfaRstBlk();
}

/* Charge the configured price for editing a character description. */
static char
charge_for_description(int unum,struct pubuser *info)
{
     struct usracc *acc;
     int nodays=FALSE;             /* class never expires: no days to take */
     struct acclass *cls;

     acc=uacoff(unum);
     if (acc == NULL) {
          return(FALSE);
     }
     if (emailbuy) {
          majormud_send_mail(emailuser,
                             spr("%s bought mud description",acc->userid),
                             "\nTime to charge him/her!");
          return(TRUE);
     }
     if (descchrg != 0L && !otstcrd(unum,descchrg,1)) {
          return(FALSE);
     }
     if (desccopp != 0L && info->wealth < desccopp) {
          return(FALSE);
     }
     if (descdays != 0) {
          dfaSetBlk(clsbb);
          if (dfaAcqEQ(NULL,acc->curcls,0)) {
               cls=(struct acclass *)clsbb->data;
               if (cls != NULL) {
                    if (cls->dftday != -1) {
                         if (acc->daystt <= descdays) {
                              dfaRstBlk();
                              return(FALSE);
                         }
                    }
                    else {
                         nodays=TRUE;
                    }
               }
          }
          else {
               dfaRstBlk();
               return(FALSE);
          }
          dfaRstBlk();
     }
     if (descchrg != 0L && !odedcrd(unum,descchrg,1,1)) {
          return(FALSE);
     }
     if (desccopp != 0L && !addon_adjust_user_wealth(unum,desccopp)) {
          return(FALSE);
     }
     if (descdays != 0 && !nodays) {
          acc->daystt-=descdays;
     }
     return(TRUE);
}

/* Handle the completion of a description editing session. */
static GBOOL
end_edit_description(GBOOL quit)   /* editor is done with a description    */
{
     char *text;
     char paid;                    /* replaces one not approved yet: free  */

     text=vdaoff(usrnum);
     paid=FALSE;
     resume_subbbs(usrnum);
     userpub.wealth=0L;
     retrieve_public_usrnum_userinfo(usrnum,&userpub);
     approved=FALSE;
     usrptr->state=plusstt;
     usrptr->substt=SUBDESC;
     if (quit == 0 && text != NULL) {
          dfaSetBlk(genbb);
          if (!noapproval) {
               if (dfaAcqEQ(&descrec,&descrec,0) == 1 && !(descrec.flags&DESCAPPROVED)) {
                    paid=TRUE;
               }
          }
          if (paid || charge_for_description(usrnum,&userpub)) {
               setmem(&descrec,sizeof(struct plusdesc),0);
               strcpy(descrec.userid,usaptr->userid);
               strcpy(descrec.type,"WCCMMPLS_DESC");
               depad(text);
               if (dfaAcqEQ(&descrec,&descrec,0) == 1) {
                    strcpy(descrec.text,text);
                    dfaDelete();
               }
               else {
                    setmem(&descrec,sizeof(struct plusdesc),0);
                    strcpy(descrec.userid,usaptr->userid);
                    strcpy(descrec.type,"WCCMMPLS_DESC");
                    strcpy(descrec.text,text);
               }
               if (noapproval) {
                    descrec.flags|=DESCAPPROVED;
                    approved=TRUE;
               }
               else {
                    descrec.flags&=~DESCAPPROVED;
                    if (appruser != NULL) {
                         majormud_send_mail(appruser,"Description needs approval",
                                            usaptr->userid);
                    }
               }
               if (strlen(text) > 0) {
                    dfaInsertV(&descrec,sizeof(struct plusdesc));
               }
               else {
                    text=NULL;
               }
          }
          else {
               setmbk(plusmb);
               prfmsg(DSCNOCRD);
               rstmbk();
          }
          dfaRstBlk();
     }
     else {
          text=user_description(usrnum);
     }
     setmbk(plusmb);
     prfmsg(CHARDESC,text != NULL ? text : "<None>");
     if (!approved) {
          prfmsg(NOTAPPRV);
     }
     prfmsg(MENUPMPT);
     outprf(usrnum);
     rstmbk();
     return(1);
}

/* Start the editor for the current character's description. */
static void
edit_description(int unum)         /* start the editor                     */
{
     int size;

     size=desclen*LINEWID+1;
     if (size > DESCSIZ) {
          size=DESCSIZ;
     }
     pause_subbbs(unum);
     user_description(unum);
     (*bgnedt)(size,vdaoff(unum),0,NULL,end_edit_description,ED_FIXTOP);
}

/* Reload the MajorMUD Plus module options. */
void EXPORT
reload__wccmmpls(void)             /* read the options                     */
{
     setmbk(plusmb);
     descchrg=lngopt(DESCCHRG,0L,1000000L);
     desccopp=lngopt(DESCCOPP,0L,1000000L);
     descdays=numopt(DESCDAYS,0,60);
     buylife=lngopt(BUYLIFE,-1L,90000000L);
     copplife=lngopt(COPPLIFE,0L,99999999L);
     dayslife=numopt(DAYSLIFE,0,60);
     minyear=numopt(MINYEAR,1,32767);
     desclen=numopt(DESCLEN,1,10);
     if (ynopt(NEEDAPPR)) {
          noapproval=FALSE;
     }
     else {
          noapproval=TRUE;
     }
     if (appruser != NULL) {
          free(appruser);
     }
     appruser=stgopt(APPRUSER);
     if (appruser != NULL && strlen(appruser) == 0) {
          free(appruser);
     }
     if (regcolr != NULL) {
          free(regcolr);
     }
     regcolr=stgopt(REGCOLR);
     startage=numopt(STARTAGE,0,500);
     if (regglob != NULL) {
          free(regglob);
     }
     regglob=stgopt(REGGLOB);
     rstmbk();
     reload_ini_settings();
}

/* Read Plus settings from the MajorMUD INI file. */
void EXPORT
reload_ini_settings(void)          /* settings in the game's INI file      */
{
     char *value;

     if (emailuser != NULL) {
          free(emailuser);
          emailuser=NULL;
     }
     emailbuy=FALSE;
     value=get_mud_ini_value("PLUS_PURCHASE_EMAIL_USERID");
     if (value != NULL) {
          emailuser=alczer(strlen(value)+1);
          strcpy(emailuser,value);
     }
     value=get_mud_ini_value("SEND_EMAIL_FOR_PURCHASES");
     if (value != NULL && emailuser != NULL && atol(value) != 0L) {
          emailbuy=TRUE;
     }
}

/* Handle the global command for looking up a character registry. */
int EXPORT
majormud_plus_globals(void)        /* global command: look up a registry   */
{
     if (margc > 1 && regglob != NULL && sameas(margv[0],regglob)) {
          rstrin();
          show_user_registry(margv[1]);
          return(1);
     }
     return(0);
}

/* Initialize the Plus module, its data files and its BBS callbacks. */
void EXPORT
init__wccmmpls(void)               /* module start-up                      */
{
     int i;
     char *code;

     stzcpy(plusmod.descrp,gmdnam("WCCMMPLS.MDF"),MNMSIZ);
     plusstt=register_module(&plusmod);
     plusmb=opnmsg("WCCMMPLS.MCV");
     if (plusmb == NULL) {
          catastro("Cannot open WCCMMPLS.MCV!");
     }
     code=stgopt(ACTIVATE);
     if (is_activated(code)) {
          addonnum=register_mud_addon(&plusaddon);
          if (addonnum != 0) {
               plusactive=TRUE;
          }
     }
     if (demomode) {
          shocst("MajorMUD Plus - Demo Mode","Expires on %s",ncedat(DEMOEXPIRES));
     }
     plususr=(struct plususr *)alczer(nterms*sizeof(struct plususr));
     for (i=0 ; i < nterms ; i++) {
          plususr[i].abs=0L;
          plususr[i].line=0;
          plususr[i].count=0;
          plususr[i].listing=LISTREGS;
     }
     rstmbk();
     reload__wccmmpls();
     dclvda(DESCSIZ);
     dclvda(sizeof(struct plusreg));
     if (plusactive) {
          globalcmd(majormud_plus_globals);
     }
     check_subbbs();
}

/* Initialize Plus session state for a caller at logon. */
static int
plus_lonrou(void)                  /* user logs on                         */
{
     return(0);
}

/* Remove the saved registry record for a character. */
static void
delete_registry(char *userid)
{
     setmem(&regrec,sizeof(struct plusreg),0);
     strcpy(regrec.userid,userid);
     strcpy(regrec.type,"WCCMMPLS_REG");
     dfaSetBlk(genbb);
     if (dfaAcqEQ(&regrec,&regrec,0) == 1) {
          dfaDelete();
     }
     dfaRstBlk();
}

static struct plusreg *
find_registry(char *userid)
{
     setmem(&regrec,sizeof(struct plusreg),0);
     strcpy(regrec.userid,userid);
     strcpy(regrec.type,"WCCMMPLS_REG");
     dfaSetBlk(genbb);
     if (dfaAcqEQ(&regrec,&regrec,0) == 1) {
          dfaRstBlk();
          return(&regrec);
     }
     dfaRstBlk();
     return(NULL);
}

static struct plusreg *
load_registry(int unum)            /* read into the user's VDA             */
{
     struct plusreg *reg;

     setmem(vdaoff(unum),sizeof(struct plusreg),0);
     if (retrieve_public_usrnum_userinfo(unum,&userpub)) {
          reg=find_registry(userpub.name);
          if (reg != NULL) {
               memcpy(vdaoff(unum),reg,sizeof(struct plusreg));
               return((struct plusreg *)vdaoff(unum));
          }
     }
     return(NULL);
}

/* Write the registry currently held in the channel's volatile data. */
static void
save_registry(int unum)            /* write what is in the user's VDA      */
{
     dfaSetBlk(genbb);
     if (retrieve_public_usrnum_userinfo(unum,&userpub)) {
          strcpy(((struct plusreg *)vdaoff(unum))->userid,userpub.name);
          strcpy(((struct plusreg *)vdaoff(unum))->type,"WCCMMPLS_REG");
          if (dfaAcqEQ(NULL,vdaoff(unum),0) == 1) {
               dfaUpdateV(vdaoff(unum),sizeof(struct plusreg));
          }
          else {
               dfaInsertV(vdaoff(unum),sizeof(struct plusreg));
          }
     }
     dfaRstBlk();
}

/* Print the lines of a character's registry. */
static void
show_registry(struct plusreg *reg,int numbered) /* lines of a registry     */
{
     setmbk(plusmb);
     if (reg != NULL) {
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 1->");
          }
          if (numbered || strlen(reg->entry[0])) {
               prfmsg(REGDISP0);
               prf("%s%s\r",regcolr,reg->entry[0]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 2->");
          }
          if (numbered || strlen(reg->entry[1])) {
               prfmsg(REGDISP1);
               prf("%s%s\r",regcolr,reg->entry[1]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 3->");
          }
          if (numbered || strlen(reg->entry[2])) {
               prfmsg(REGDISP2);
               prf("%s%s\r",regcolr,reg->entry[2]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 4->");
          }
          if (numbered || strlen(reg->entry[3])) {
               prfmsg(REGDISP3);
               prf("%s%s\r",regcolr,reg->entry[3]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 5->");
          }
          if (numbered || strlen(reg->entry[4])) {
               prfmsg(REGDISP4);
               prf("%s%s\r",regcolr,reg->entry[4]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 6->");
          }
          if (numbered || strlen(reg->entry[5])) {
               prfmsg(REGDISP5);
               prf("%s%s\r",regcolr,reg->entry[5]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 7->");
          }
          if (numbered || strlen(reg->entry[6])) {
               prfmsg(REGDISP6);
               prf("%s%s\r",regcolr,reg->entry[6]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 8->");
          }
          if (numbered || strlen(reg->entry[7])) {
               prfmsg(REGDISP7);
               prf("%s%s\r",regcolr,reg->entry[7]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b] 9->");
          }
          if (numbered || strlen(reg->entry[8])) {
               prfmsg(REGDISP8);
               prf("%s%s\r",regcolr,reg->entry[8]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b]10->");
          }
          if (numbered || strlen(reg->entry[9])) {
               prfmsg(REGDISP9);
               prf("%s%s\r",regcolr,reg->entry[9]);
               outprf(usrnum);
          }
          if (numbered) {
               prf("\x1b[[\x1b[0;37m| \b \b \b \b]11->");
               prfmsg(REGAGE);
               if (reg->age == 0) {
                    prf("Default based on time played\r");
               }
               else {
                    prf("%s%d\r",regcolr,reg->age);
               }
               outprf(usrnum);
          }
     }
     rstmbk();
}

/* Display a character's details and registry together. */
static void
show_user_registry(char *name)     /* details and registry of a character  */
{
     struct plusreg *reg;

     setmbk(plusmb);
     if (retrieve_public_userinfo(name,&userpub)) {
          reg=find_registry(name);
          prfmsg(REGDISP,userpub.name,userpub.lastname,userpub.race,
                 userpub.title,userpub.sex == 'M' ? "Male" : "Female",
                 reg != NULL && reg->age != 0 ? reg->age
                 : (int)(userpub.playtime/minyear)+startage,
                 userpub.haircolor,userpub.reputation,userpub.hairlen,
                 userpub.gang[0] ? userpub.gang : "None",userpub.eyecolor);
          outprf(usrnum);
          show_registry(reg,FALSE);
     }
     else {
          prfmsg(USRNOTFD);
          outprf(usrnum);
     }
     rstmbk();
}

/* Prompt the caller to choose a line of the registry to edit. */
static void
start_registry_edit(void)
{
     setmbk(plusmb);
     load_registry(usrnum);
     prf("Current registry settings:\r");
     outprf(usrnum);
     show_registry((struct plusreg *)vdaoff(usrnum),TRUE);
     prfmsg(REGEDPMT);
     outprf(usrnum);
     usrptr->substt=SUBEDIT;
     rstmbk();
}

/* Handle the selection of a registry line to edit. */
static void
choose_registry_line(void)         /* answer to "which line?"              */
{
     int line;

     setmbk(plusmb);
     if (margc == 0) {
          show_registry((struct plusreg *)vdaoff(usrnum),TRUE);
          prfmsg(REGEDPMT);
          outprf(usrnum);
     }
     else {
          switch (toupper(margv[0][0])) {
          case 'X':
               save_registry(usrnum);
          case 'Q':
               show_registry_menu();
               usrptr->substt=SUBREG;
               break;
          default:
               line=atoi(margv[0]);
               if (line < 1 || line > AGELINE) {
                    prfmsg(INVENTRY);
               }
               else {
                    prfmsg(REGPMPT0-1+line);
                    prf("%s",regcolr);
                    outprf(usrnum);
                    plususr[usrnum].line=line;
                    usrptr->substt=SUBEDLINE;
               }
          }
     }
     rstmbk();
}

/* Accept the replacement text for the selected registry line. */
static void
set_registry_line(void)            /* new text for a line has been entered */
{
     setmbk(plusmb);
     usrptr->substt=SUBEDIT;
     if (margc > 0) {
          rstrin();
          if (strlen(input) > REGLINSIZ-1) {
               input[REGLINSIZ-1]='\0';
          }
          if (strlen(input) == 1 && input[0] == '.') {
               input[0]='\0';
          }
          switch (plususr[usrnum].line) {
          case 1:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[0],input);
               break;
          case 2:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[1],input);
               break;
          case 3:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[2],input);
               break;
          case 4:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[3],input);
               break;
          case 5:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[4],input);
               break;
          case 6:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[5],input);
               break;
          case 7:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[6],input);
               break;
          case 8:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[7],input);
               break;
          case 9:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[8],input);
               break;
          case 10:
               strcpy(((struct plusreg *)vdaoff(usrnum))->entry[9],input);
               break;
          case AGELINE:
               ((struct plusreg *)vdaoff(usrnum))->age=atoi(input);
               break;
          default:
               break;
          }
     }
     show_registry((struct plusreg *)vdaoff(usrnum),TRUE);
     prfmsg(REGEDPMT);
     outprf(usrnum);
     rstmbk();
}

/* Initialize the listing of saved registries. */
static void
begin_listing_registries(char letter)
{
     setmem(&regrec,sizeof(struct plusreg),0);
     regrec.userid[0]=letter;
     strcpy(regrec.type,"WCCMMPLS_REG");
     plususr[usrnum].abs=0L;
     plususr[usrnum].count=0;
     plususr[usrnum].listing=LISTREGS;
     dfaSetBlk(genbb);
     if (dfaAcqGE(NULL,&regrec,0) == 1) {
          prf("Press <enter> to stop the listing.\r");
          outprf(usrnum);
          plususr[usrnum].abs=dfaAbs();
          btuinj(usrnum,CYCLE);
     }
     else {
          usrptr->substt=SUBREG;
          setmbk(plusmb);
          prfmsg(NOREGFND);
          prfmsg(REGPMPT);
          outprf(usrnum);
          rstmbk();
     }
     dfaRstBlk();
}

/* Begin listing descriptions awaiting approval. */
void EXPORT
begin_listing_outstanding_descriptions(void) /* those not approved yet     */
{
     setmem(&descrec,sizeof(struct plusdesc),0);
     descrec.userid[0]='a';
     strcpy(descrec.type,"WCCMMPLS_DESC");
     plususr[usrnum].abs=0L;
     plususr[usrnum].count=0;
     plususr[usrnum].listing=LISTDESCS;
     dfaSetBlk(genbb);
     if (dfaAcqGE(NULL,&descrec,0) == 1) {
          prf("Press <enter> to stop the listing.\r");
          usrptr->substt=SUBLISTDSC;
          outprf(usrnum);
          plususr[usrnum].abs=dfaAbs();
          btuinj(usrnum,CYCLE);
     }
     else {
          usrptr->substt=SUBREG;
          setmbk(plusmb);
          prf("No descriptions found!\r");
          prfmsg(MENUPMPT);
          outprf(usrnum);
          rstmbk();
     }
     dfaRstBlk();
}

/* Deduct the charge for an extra life. */
char EXPORT
charge_user_to_buy_life(int unum,struct pubuser *info)
{
     struct usracc *acc;
     int nodays=FALSE;             /* class never expires: no days to take */
     struct acclass *cls;

     acc=uacoff(unum);
     if (acc == NULL) {
          return(FALSE);
     }
     if (emailbuy) {
          majormud_send_mail(emailuser,spr("%s bought mud life",acc->userid),
                             "\nTime to charge him/her!");
          return(TRUE);
     }
     if (buylife > 0L && !otstcrd(unum,buylife,1)) {
          return(FALSE);
     }
     if (copplife != 0L && info->wealth < copplife) {
          return(FALSE);
     }
     if (dayslife != 0) {
          dfaSetBlk(clsbb);
          if (dfaAcqEQ(NULL,acc->curcls,0)) {
               cls=(struct acclass *)clsbb->data;
               if (cls != NULL) {
                    if (cls->dftday != -1) {
                         if (acc->daystt <= dayslife) {
                              dfaRstBlk();
                              return(FALSE);
                         }
                    }
                    else {
                         nodays=TRUE;
                    }
               }
          }
          else {
               dfaRstBlk();
               return(FALSE);
          }
          dfaRstBlk();
     }
     if (buylife > 0L && !odedcrd(unum,buylife,1,0)) {
          return(FALSE);
     }
     if (copplife != 0L && !addon_adjust_user_wealth(unum,copplife)) {
          return(FALSE);
     }
     if (dayslife != 0 && !nodays) {
          acc->daystt-=dayslife;
     }
     return(TRUE);
}

/* Apply the purchase of an extra life to the character. */
void EXPORT
add_life_to_user(int unum)         /* sell a life                          */
{
     setmbk(plusmb);
     if (retrieve_public_usrnum_userinfo(unum,&userpub)) {
          if (userpub.lives >= MAXLIVES) {
               prfmsg(LIFNOLIF);
               outprf(unum);
          }
          else if (charge_user_to_buy_life(unum,&userpub)) {
               if (addon_adding_life_to_user(unum)) {
                    prfmsg(LIFSUCES);
                    outprf(unum);
               }
          }
          else {
               prfmsg(LIFNOCRD);
               outprf(unum);
          }
     }
     else {
          prfmsg(LIFNOCHR);
          outprf(unum);
     }
     rstmbk();
}

/* Dispatch a line of input for the current Plus state. */
GBOOL EXPORT
ljnmmpls_sttrou(void)              /* a line of input                      */
{
     char *text;

     if (savstate == -1 || !plusactive) {
          return(0);
     }
     setmbk(plusmb);
     switch (usrptr->substt) {
     case SUBLIFEOK:
          usrptr->substt=SUBMAIN;
          if (margc == 0 || !sameto(margv[0],"Yes")) {
               show_main_menu();
          }
          else {
               add_life_to_user(usrnum);
               prfmsg(MENUPMPT);
               outprf(usrnum);
          }
          break;
     case SUBREMOVE:
          if (margc == 0) {
               show_registry_menu();
               usrptr->substt=SUBREG;
          }
          else if (margc == 1 && sameas(margv[0],"x")) {
               show_registry_menu();
               usrptr->substt=SUBREG;
          }
          else {
               rstrin();
               delete_registry(margv[0]);
               prf("Removed custom registry for %s\n",margv[0]);
               prfmsg(REGPMPT);
               outprf(usrnum);
               usrptr->substt=SUBREG;
          }
          break;
     case SUBLOOKUP:
          if (margc == 0) {
               show_registry_menu();
               usrptr->substt=SUBREG;
          }
          else if (margc == 1 && sameas(margv[0],"x")) {
               show_registry_menu();
               usrptr->substt=SUBREG;
          }
          else {
               rstrin();
               show_user_registry(margv[0]);
               prfmsg(REGUNAME);
               outprf(usrnum);
          }
          break;
     case SUBEDIT:
          choose_registry_line();
          break;
     case SUBEDLINE:
          set_registry_line();
          break;
     case SUBLETTER:
          begin_listing_registries(margc == 0 ? 'A' : toupper(margv[0][0]));
          usrptr->substt=SUBLISTREG;
          break;
     case SUBLISTREG:
          usrptr->substt=SUBREG;
          plususr[usrnum].abs=0L;
          if (plususr[usrnum].count == 0) {
               prfmsg(NOREGFND);
          }
          else {
               prfmsg(REGFOUND,plususr[usrnum].count);
          }
          prfmsg(REGPMPT);
          outprf(usrnum);
          break;
     case SUBLISTDSC:
          usrptr->substt=SUBSYSOP;
          plususr[usrnum].abs=0L;
          if (plususr[usrnum].count == 0) {
               prf("No descriptions found!\r");
          }
          else {
               prf("%d descriptions found.\r",plususr[usrnum].count);
          }
          prfmsg(MENUPMPT);
          outprf(usrnum);
          break;
     case SUBREG:
          if (margc == 0) {
               show_registry_menu();
          }
          else {
               switch (toupper(margv[0][0])) {
               case 'E':
                    start_registry_edit();
                    break;
               case 'S':
                    prf("Start listing at what letter (enter='a'):");
                    outprf(usrnum);
                    usrptr->substt=SUBLETTER;
                    break;
               case 'L':
                    prfmsg(REGUNAME);
                    outprf(usrnum);
                    usrptr->substt=SUBLOOKUP;
                    break;
               case 'X':
                    show_main_menu();
                    usrptr->substt=SUBMAIN;
                    break;
               case 'R':
                    if (hasmkey(SYSOPKEY)) {
                         prfmsg(REMUNAME);
                         outprf(usrnum);
                         usrptr->substt=SUBREMOVE;
                         break;
                    }
               default:
                    prfmsg(INVENTRY);
                    prfmsg(REGPMPT);
                    outprf(usrnum);
                    break;
               }
          }
          break;
     case SUBDELETE:
          if (margc == 0) {
               prf("Delete which user's description? ");
               outprf(usrnum);
          }
          else {
               rstrin();
               text=load_description(margv[0],usrnum);
               if (text != NULL) {
                    prf("Deleting the description for %s:\r",margv[0]);
                    prf("%s\r",text);
                    delete_description(margv[0],usrnum);
               }
               else {
                    prf("No description found for that user.\r");
               }
               prfmsg(MENUPMPT);
               outprf(usrnum);
               usrptr->substt=SUBSYSOP;
          }
          break;
     case SUBVIEW:
          if (margc == 0) {
               prf("View which user's description? ");
               outprf(usrnum);
          }
          else {
               rstrin();
               text=load_description(margv[0],usrnum);
               if (text != NULL) {
                    prf("%s\r",text);
                    if (!approved) {
                         prf("\x1b[[\x1b[1;31m| \b \b \b \b]This description has"
                             " not been validated yet.\r");
                    }
               }
               else {
                    prf("No description found.\r");
               }
               prfmsg(MENUPMPT);
               outprf(usrnum);
               usrptr->substt=SUBSYSOP;
          }
          break;
     case SUBAPPROVE:
          if (margc == 0) {
               prf(" which user's description? ");
               outprf(usrnum);
          }
          else {
               rstrin();
               if (approve_description(margv[0],usrnum)) {
                    prf("Done.\r");
               }
               else {
                    prf("No description found.\r");
               }
               prfmsg(MENUPMPT);
               outprf(usrnum);
               usrptr->substt=SUBSYSOP;
          }
          break;
     case SUBSYSOP:
          if (margc == 0) {
               prfmsg(SYSMMENU);
               prfmsg(MENUPMPT);
               outprf(usrnum);
          }
          else {
               switch (toupper(margv[0][0])) {
               case 'X':
                    show_main_menu();
                    usrptr->substt=SUBMAIN;
                    break;
               case 'A':
                    prf("Approve which user's description? ");
                    outprf(usrnum);
                    usrptr->substt=SUBAPPROVE;
                    break;
               case 'V':
                    prf("View which user's description? ");
                    outprf(usrnum);
                    usrptr->substt=SUBVIEW;
                    break;
               case 'D':
                    prf("Delete which user's description? ");
                    outprf(usrnum);
                    usrptr->substt=SUBDELETE;
                    break;
               case 'L':
                    begin_listing_outstanding_descriptions();
                    break;
               default:
                    prfmsg(SYSMMENU);
                    prfmsg(MENUPMPT);
                    outprf(usrnum);
                    break;
               }
          }
          break;
     case SUBDESCOK:
          if (margc == 0 || !sameto(margv[0],"Yes")) {
               text=user_description(usrnum);
               prfmsg(CHARDESC,text != NULL ? text : "<None>");
               if (!approved) {
                    prfmsg(NOTAPPRV);
               }
               prfmsg(MENUPMPT);
               outprf(usrnum);
               usrptr->substt=SUBDESC;
          }
          else {
               edit_description(usrnum);
          }
          break;
     case SUBDESC:
          if (margc == 0) {
               text=user_description(usrnum);
               prfmsg(CHARDESC,text != NULL ? text : "<None>");
               if (!approved) {
                    prfmsg(NOTAPPRV);
               }
               prfmsg(MENUPMPT);
               outprf(usrnum);
          }
          else {
               switch (toupper(margv[0][0])) {
               case 'X':
                    show_main_menu();
                    usrptr->substt=SUBMAIN;
                    break;
               case 'D':
                    if (descchrg == 0L && desccopp == 0L && descdays == 0) {
                         edit_description(usrnum);
                    }
                    else {
                         text=user_description(usrnum);
                         if (text == NULL || approved) {
                              prf("This will cost you %s credits, %s copper, and %s"
                                  " days off your membership.\r",
                                  spr("%ld",descchrg),spr("%ld",desccopp),
                                  spr("%d",descdays));
                              prf("Do you wish to continue? ");
                              outprf(usrnum);
                              usrptr->substt=SUBDESCOK;
                         }
                         else {
                              edit_description(usrnum);
                         }
                    }
                    break;
               case 'A':
                    prfmsg(ABOUDESC);
                    prfmsg(MENUPMPT);
                    outprf(usrnum);
                    break;
               default:
                    text=user_description(usrnum);
                    prfmsg(CHARDESC,text != NULL ? text : "<None>");
                    if (text != NULL && !approved) {
                         prfmsg(NOTAPPRV);
                    }
                    prfmsg(MENUPMPT);
                    outprf(usrnum);
                    break;
               }
          }
          break;
     case SUBMAIN:
          if (margc == 0) {
               show_main_menu();
          }
          else {
               switch (toupper(margv[0][0])) {
               case 'X':
                    usrptr->state=savstate;
                    usrptr->substt=savsubstt;
                    btuinj(usrnum,CRSTG);
                    break;
               case 'D':
                    usrptr->substt=SUBDESC;
                    text=user_description(usrnum);
                    prfmsg(CHARDESC,text != NULL ? text : "<None>");
                    if (!approved) {
                         prfmsg(NOTAPPRV);
                    }
                    prfmsg(MENUPMPT);
                    outprf(usrnum);
                    break;
               case 'S':
                    if (hasmkey(SYSOPKEY)) {
                         prfmsg(SYSMMENU);
                         prfmsg(MENUPMPT);
                         outprf(usrnum);
                         usrptr->substt=SUBSYSOP;
                    }
                    else {
                         show_main_menu();
                    }
                    break;
               case 'R':
                    show_registry_menu();
                    usrptr->substt=SUBREG;
                    break;
               case 'I':
                    prfmsg(INFOTEXT);
                    prfmsg(MENUPMPT);
                    outprf(usrnum);
                    break;
               case 'L':
                    if (buylife != -1L) {
                         prfmsg(CONFLIFE,spr("%ld",buylife),spr("%ld",copplife),
                                spr("%d",dayslife));
                         outprf(usrnum);
                         usrptr->substt=SUBLIFEOK;
                    }
                    else {
                         prfmsg(INVENTRY);
                         prfmsg(MENUPMPT);
                         outprf(usrnum);
                    }
                    break;
               case 'A':
                    if (hasmkey(SYSOPKEY)) {
                         prf("Not implemented yet.\r");
                         outprf(usrnum);
                    }
                    else {
                         show_main_menu();
                    }
                    break;
               default:
                    prfmsg(INVENTRY);
                    prfmsg(MENUPMPT);
                    outprf(usrnum);
                    break;
               }
          }
          break;
     default:
          usrptr->state=savstate;
          usrptr->substt=savsubstt;
          btuinj(usrnum,CRSTG);
     }
     rstmbk();
     return(1);
}

/* Send the next line of a listing when the channel is ready. */
void EXPORT
ljnmmpls_stsrou(void)              /* status input: next line of a list    */
{
     if (status == CYCLE) {
          switch (plususr[usrnum].listing) {
          case LISTREGS:
               if (plususr[usrnum].abs != 0L) {
                    dfaSetBlk(genbb);
                    if (dfaAcqAbs(NULL,plususr[usrnum].abs,0) == 1) {
                         regptr=(struct plusreg *)genbb->data;
                         if (sameas(regptr->type,"WCCMMPLS_REG")) {
                              plususr[usrnum].count++;
                              prf("%s\n",regptr->userid);
                              outprf(usrnum);
                         }
                         plususr[usrnum].abs=0L;
                         if (dfaAcqGT(NULL,regptr->userid,0) == 1) {
                              plususr[usrnum].abs=dfaAbs();
                              btuinj(usrnum,CYCLE);
                         }
                         else {
                              setmbk(plusmb);
                              if (plususr[usrnum].count == 0) {
                                   prfmsg(NOREGFND);
                              }
                              else {
                                   prfmsg(REGFOUND,plususr[usrnum].count);
                              }
                              usrptr->substt=SUBREG;
                              plususr[usrnum].abs=0L;
                              prfmsg(REGPMPT);
                              outprf(usrnum);
                              rstmbk();
                         }
                    }
                    else {
                         setmbk(plusmb);
                         if (plususr[usrnum].count == 0) {
                              prfmsg(NOREGFND);
                         }
                         else {
                              prfmsg(REGFOUND,plususr[usrnum].count);
                         }
                         usrptr->substt=SUBREG;
                         plususr[usrnum].abs=0L;
                         prfmsg(REGPMPT);
                         outprf(usrnum);
                         rstmbk();
                    }
                    dfaRstBlk();
               }
               break;
          case LISTDESCS:
               if (plususr[usrnum].abs != 0L) {
                    dfaSetBlk(genbb);
                    if (dfaAcqAbs(NULL,plususr[usrnum].abs,0) == 1) {
                         descptr=(struct plusdesc *)genbb->data;
                         if (sameas(descptr->type,"WCCMMPLS_DESC")
                          && !(descptr->flags&DESCAPPROVED)) {
                              plususr[usrnum].count++;
                              prf("%s\n",descptr->userid);
                              outprf(usrnum);
                         }
                         plususr[usrnum].abs=0L;
                         if (dfaAcqGT(NULL,descptr->userid,0) == 1) {
                              plususr[usrnum].abs=dfaAbs();
                              btuinj(usrnum,CYCLE);
                         }
                         else {
                              setmbk(plusmb);
                              if (plususr[usrnum].count == 0) {
                                   prf("No descriptions found!\r");
                              }
                              else {
                                   prf("%d descriptions found.\r",plususr[usrnum].count);
                              }
                              usrptr->substt=SUBSYSOP;
                              plususr[usrnum].abs=0L;
                              prfmsg(MENUPMPT);
                              outprf(usrnum);
                              rstmbk();
                         }
                    }
                    else {
                         setmbk(plusmb);
                         if (plususr[usrnum].count == 0) {
                              prf("No descriptions found!\r");
                         }
                         else {
                              prf("%d descriptions found.\r",plususr[usrnum].count);
                         }
                         usrptr->substt=SUBSYSOP;
                         plususr[usrnum].abs=0L;
                         prfmsg(MENUPMPT);
                         outprf(usrnum);
                         rstmbk();
                    }
                    dfaRstBlk();
               }
               break;
          }
     }
     else {
          dfsthn();
     }
}

/* Handle an injected message during a Plus session. */
GBOOL EXPORT
ljnmmpls_injrou(void)              /* message from somebody else           */
{
     btuxmn(othusn,prfbuf);
     btuoes(othusn,1);
     usroff(othusn)->flags|=INJOIP;
     return(1);
}

/* Allow normal logoff through the Plus callback. */
static GBOOL
plus_lofrou(void)                  /* user logs off                        */
{
     return(0);
}

/* Provide the empty Plus callback for a lost connection. */
static void
plus_huprou(void)                  /* user has hung up                     */
{
}

/* Provide the empty Plus callback for midnight cleanup. */
static void
plus_mcurou(void)                  /* midnight cleanup                     */
{
}

/* Clean up Plus records when the BBS deletes an account. */
static void
plus_dlarou(char *userid)          /* account is deleted                   */
{
     delete_description(userid,0);
}

/* Check the module's registration status for this BBS. */
static char
is_activated(char *code)           /* is this the code for this BBS?       */
{
     if (code == NULL) {
          return(FALSE);
     }
     if (sameas(code,make_palindrome_code_a(bturno))) {
          return(TRUE);
     }
     return(FALSE);
}

/* Close Plus resources when the BBS stops. */
static void
plus_finrou(void)                  /* shutdown                             */
{
     if (plusmb != NULL) {
          clsmsg(plusmb);
     }
}

/* Add the Plus menu option to the main game menu. */
void EXPORT
plus_menu_display(void)            /* hook: our line of the game's menu    */
{
     prf("\x1b[1;30m[\x1b[37m*\x1b[30m] . \x1b[0mMajorMUD Plus Extensions\r\r");
}

/* Handle the Plus selection from the main game menu. */
int EXPORT
plus_menu_command(void)            /* hook: input at the game's menu       */
{
     if (margv[0][0] == '*') {
          setmbk(plusmb);
          show_main_menu();
          savstate=usrptr->state;
          savsubstt=usrptr->substt;
          usrptr->state=plusstt;
          usrptr->substt=SUBMAIN;
          rstmbk();
          return(1);
     }
     return(0);
}

/* Supply the saved description when another player looks at the character. */
int EXPORT
plus_user_description(int unum)    /* hook: somebody looks at a player     */
{
     char *text;

     text=user_description(unum);
     if (text != NULL && approved) {
          prf("%s\n",text);
          return(1);
     }
     return(0);
}
