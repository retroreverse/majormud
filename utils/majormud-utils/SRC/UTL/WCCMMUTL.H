/***************************************************************************
 *                                                                         *
 *   WCCMMUTL.H                                                            *
 *                                                                         *
 *   Shared by the parts of WCCMMUTL, MajorMUD's offline utility:          *
 *   WCCMMUTL.C (menu, recovery, contests), LJNMISC2.C (codes, shared with *
 *   the game), LJNUTIL.C (screen and record helpers, gang houses) and     *
 *   LJNAEDIT.C (action editor).                                           *
 *                                                                         *
 **************************************************************************/

#define SCNSIZE  4000              /* bytes of a text screen               */
#define F4KEY    0x3E00            /* F4: clears an input field            */
#define ESCKEY   27

#define CONTEST_ITEM 965L          /* the rune that contests hide          */
#define GANGHOUSES   20            /* gang houses are numbered 1..20       */

#define RT_SHOP       1            /* room.type: a shop                    */
#define RF_LASTKILL   0x0008L      /* room.flags                           */
#define RF_NOCONTEST  0x0010L

#define ABIL_DEED     181          /* item abilities: gang house deed,     */
#define ABIL_HOUSE    183          /*   and item that belongs to a house   */

#define AT_ALONE      0x01         /* action.targets: has texts for use    */
#define AT_USER       0x02         /*   alone, on a user, a monster, an    */
#define AT_MONSTER    0x04         /*   inventory item, an item on the     */
#define AT_ITEM       0x08         /*   floor                              */
#define AT_FLOOR      0x10
#define AT_NOTSELF    0x40         /* the "Yes"/"No " field                */

#ifdef GCWINNT                     /* the screen is not in memory          */
#define save_text(buf)     scn2mem(buf,0,SCNSIZE)
#define show_text(buf)     mem2scn(buf,0,SCNSIZE)
#define load_screen(file)  {iniscn(file,scnbuf); mem2scn(scnbuf,0,SCNSIZE);}
#else
#define save_text(buf)     movmem(frzseg(),buf,SCNSIZE)
#define show_text(buf)     movmem(buf,frzseg(),SCNSIZE)
#define load_screen(file)  iniscn(file,frzseg())
#endif

#ifdef GCWINNT                     /* the console is slow: show a counter  */
#define SHOWN     int shown=0;     /*   only now and then                  */
#define SHOW(n,x)  if (shown++ == n) {shown=0; x;}
#else
#define SHOWN
#define SHOW(n,x)  x;
#endif

#ifdef GCWINNT                     /* data files                           */
#define ACTFILE   "WCCACMS2.DAT"
#define ACTVIRGIN "WCCACMS2.VIR"
#define USERFILE  "WCCUSER2.DAT"
#define BANKFILE  "WCCBANK2.DAT"
#define GANGFILE  "WCCGANG2.DAT"
#define GENFILE   "WGSGEN2.DAT"
#define OWNFILE   "WCCITOW2.DAT"
#define OWNVIRGIN "WCCITOW2.VIR"
#define RACEFILE  "WCCRACE2.DAT"
#define CLASSFILE "WCCCLAS2.DAT"
#define MAPFILE   "WCCMP002.DAT"
#define SHOPFILE  "WCCSHOP2.DAT"
#define ITEMFILE  "WCCITEM2.DAT"
#define SPELLFILE "WCCSPEL2.DAT"
#define KNMFILE   "WCCKNMS2.DAT"
#define MSGFILE   "WCCMSG2.DAT"
#define TEXTFILE  "WCCTEXT2.DAT"
#define SOCFILE   "WCCACTS2.DAT"
#else
#define ACTFILE   "WCCACMSR.DAT"
#define ACTVIRGIN "WCCACMSR.VIR"
#define USERFILE  "WCCUSERS.DAT"
#define BANKFILE  "WCCBANKS.DAT"
#define GANGFILE  "WCCGANGS.DAT"
#define GENFILE   "BBSGEN.DAT"
#define OWNFILE   "WCCITOWN.DAT"
#define OWNVIRGIN "WCCITOWN.VIR"
#define RACEFILE  "WCCRACE.DAT"
#define CLASSFILE "WCCCLASS.DAT"
#define MAPFILE   "WCCMP001.DAT"
#define SHOPFILE  "WCCSHOPS.DAT"
#define ITEMFILE  "WCCITEMS.DAT"
#define SPELLFILE "WCCSPELS.DAT"
#define KNMFILE   "WCCKNMSR.DAT"
#define MSGFILE   "WCCMSG.DAT"
#define TEXTFILE  "WCCTEXT.DAT"
#define SOCFILE   "WCCACTS.DAT"
#endif

#ifdef GCWINNT
#define MUDEXP __export
#else
#define MUDEXP
#endif

                                   /* WCCMMUTL.C                           */
extern DFAFILE *racfile;
extern DFAFILE *clsfile;
extern DFAFILE *usrfile;
extern DFAFILE *mapfile;
extern DFAFILE *shpfile;
extern DFAFILE *itmfile;
extern DFAFILE *ownfile;
extern DFAFILE *splfile;
extern DFAFILE *monfile;
extern DFAFILE *actfile;
extern DFAFILE *bnkfile;
extern DFAFILE *msgfile;
extern DFAFILE *gngfile;
extern DFAFILE *txtfile;
extern DFAFILE *socfile;

struct shop *get_shop(long number);

                                   /* LJNMISC2.C                           */
char *make_palindrome_code_a(char *s);

                                   /* LJNUTIL.C                            */
extern char *scnbuf;
extern int scndepth;
extern char *edbuf1;
extern char *edbuf2;
extern char *edbuf3;

void push_screen(int level);
void pop_screen(int level);
void save_screen(void);
void restore_screen(void);
void spin(void);
GBOOL valid_any(int c,char *s);
GBOOL valid_number(int c,char *s);
int edit_int(int x,int y,int len,USHORT *value,int flags);
int edit_number(int x,int y,int len,SHORT *value,int flags);
int edit_long(int x,int y,int len,unsigned long *value,int flags);
int edit_yesno(int x,int y,int dflt);
int ask_yesno(char *prompt,int dflt);
void read_screen(int x,int y,char *ch,char *attr);
void message_box(char *line1,char *line2,char *line3);
void draw_box(int x1,int y1,int x2,int y2,char *title);
char *ask_filename(char *dflt);
void gang_house_menu(void);
void clean_house_users(SHORT house,char closing);
void clean_house_floors(SHORT house,char closing);
void clean_house_shops(SHORT house);
int item_ability(int ability,long number,struct item *item);
char item_has_ability(int ability,long number,struct item *item);
void open_log(void);
void close_log(void);
void MUDEXP MMULog(char *fmt,...);
struct item *load_item(long number);
struct room *get_room(long roomnum,long mapnum);

                                   /* LJNAEDIT.C                           */
void edit_actions(int plain);
