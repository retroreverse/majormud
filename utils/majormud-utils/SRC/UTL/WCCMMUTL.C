/***************************************************************************
 *                                                                         *
 *   WCCMMUTL.C                                                            *
 *                                                                         *
 *   MajorMUD's offline utility.  Run without arguments it offers a menu;  *
 *   see main() for the command line.  "Recovery" brings the data files    *
 *   back to the state of a fresh start of the game: it deletes the active *
 *   monsters, resets the run-time fields of the rooms and counts the      *
 *   limited items again.                                                  *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#ifdef GCWINNT
#include "excphand.h"
#endif
#include "mudport.h"
#include "mudrecs.h"
#include "wccmmutl.h"

#define NRUNES 17                  /* places where a contest puts runes    */

struct owner {                     /* one more copy of a limited item      */
     struct itemown rec; /* Database record for one owned copy. */
     struct owner *next; /* Next copy of the same item. */
};

struct limited {                   /* a limited item                       */
     long number; /* Item definition number. */
     int limit; /* Maximum number of copies. */
     struct owner *owners; /* Copies found during the scan. */
     struct limited *next; /* Next limited item in the list. */
};

struct genrec {                    /* start of a BBSGEN.DAT record         */
     char userid[30]; /* +0x00 Account key in BBSGEN.DAT. */
     char name[30]; /* +0x1E Account name in the record prefix. */
};

struct contest {                   /* where a contest places its runes     */
     long mapnum; /* Map that receives the runes. */
     long loroom; /* First eligible room number. */
     long hiroom; /* Last eligible room number. */
     int count; /* Number of runes to place in this room range. */
};

DFAFILE *racfile=NULL;             /* the data files                       */
DFAFILE *clsfile=NULL; /* Open handle for the class database. */
DFAFILE *usrfile=NULL; /* Open handle for the character database. */
DFAFILE *mapfile=NULL; /* Open handle for the room database. */
DFAFILE *shpfile=NULL; /* Open handle for the shop database. */
DFAFILE *itmfile=NULL; /* Open handle for the item database. */
DFAFILE *ownfile=NULL; /* Open handle for the limited-item ownership database. */
DFAFILE *splfile=NULL; /* Open handle for the spell database. */
DFAFILE *monfile=NULL; /* Open handle for the known-monster database. */
DFAFILE *actfile=NULL; /* Open handle for the social-action database. */
DFAFILE *bnkfile=NULL; /* Open handle for the bank account database. */
DFAFILE *msgfile=NULL; /* Open handle for the game message database. */
DFAFILE *gngfile=NULL; /* Open handle for the gang database. */
DFAFILE *txtfile=NULL; /* Open handle for the text block database. */
DFAFILE *socfile=NULL; /* Open handle for the social data database. */

unsigned long maxmon=0L;           /* highest monster and item number      */
unsigned long maxitm=0L; /* Highest item number in the database. */
char release=FALSE;                /* preparing the files of a release?    */
struct monster *curmon=NULL;       /* the record that is in memory         */
struct item *curitm=NULL; /* Item definition currently in memory. */
struct shop *curshp=NULL; /* Shop record currently in memory. */
struct limited *limhead=NULL;      /* list of the limited items            */
long nextid=1L;                    /* id for the next owner record         */

struct contest runes[]={ /* Room ranges and quantities for the contests. */
     {  1L, 547L, 815L,1},
     {  1L, 869L,1009L,1},
     {  1L,1451L,1633L,1},
     {  1L,1640L,1794L,1},
     {  1L,1833L,2117L,1},
     {  2L,  41L,1122L,4},
     {  2L,1124L,2514L,6},
     {  3L,   1L, 785L,3},
     {  6L, 134L, 548L,2},
     {  6L, 751L, 832L,1},
     {  6L, 836L, 994L,1},
     {  6L, 996L,1243L,1},
     {  6L,1407L,1566L,1},
     {  6L,1626L,3107L,4},
     {  7L,   1L,1358L,6},
     {  8L,   1L, 955L,5},
     { 10L,   1L, 274L,1},
     {  0L,   0L,   0L,0}
};

char datapath[62];                 /* spr() format for a data file's path  */
struct room room;                  /* room record of recover_files()       */

long random_between(long lo,long hi);
long last_monster(void);
long last_item(void);
struct monster *get_monster(long number);
struct item *get_item(long number);
void add_limited(long number,int limit);
void add_user_item(long number,char *userid);
char add_room_item(long number,struct room *room);
char is_limited(long number);
void save_limited(void);
void do_nothing(int unused);
char copy_file(char *from,char *to);
void recover_files(void);
void recover(int ifneeded);
void fix_user(char *userid);
void clear_rooms(int all);
void merge_files(char *todir,char *fromdir);
void restore_user(char *name,char *userid);
void clear_plus_data(void);
char place_rune(long mapnum,long roomnum,char hidden);
void start_contest(char hidden);
void finish_contest(void);
void contest_status(void);
void contest_menu(void);
void make_files(void);
void sweep_coins(void);

/* Return a random number from the lower bound up to the exclusive upper bound. */
long
random_between(                    /* random number, lo <= n < hi          */
long lo,
long hi)
{
     long n;

     if (hi == 0L) {
          return(0L);
     }
     if (lo >= hi) {
          return(lo);
     }
     n=rand()%hi;
     while (n < lo) {
          n+=rand()%(hi-n);
     }
     return(n);
}

/* Return the highest known-monster record number. */
long
last_monster(void)                 /* highest known monster number         */
{
     long number=0L;
     struct monster mon;

     dfaSetBlk(monfile);
     if (dfaAcqHI(&mon,0)) {
          dfaAbsRec(&mon,0);
          number=mon.number;
     }
     dfaRstBlk();
     return(number);
}

/* Return the highest item record number. */
long
last_item(void)                    /* highest item number                  */
{
     long number=0L;
     struct item itm;

     dfaSetBlk(itmfile);
     if (dfaAcqHI(&itm,0)) {
          dfaAbsRec(&itm,0);
          number=itm.number;
     }
     dfaRstBlk();
     return(number);
}

struct monster *
get_monster(                       /* save the known monster in memory and */
long number)                       /*   read another                       */
{
     int found;

     spin();
     if (curmon == NULL) {
          curmon=(struct monster *)galmalloc(sizeof(struct monster));
          if (curmon == NULL) {
               return(curmon);
          }
          curmon->dirty=FALSE;
     }
     else if (curmon->dirty) {
          curmon->dirty=FALSE;
          dfaSetBlk(monfile);
          if (dfaQueryEQ(curmon,0)) {
               dfaAbsRec(NULL,0);
               if (!dfaUpdateDup(curmon)) {
               }
          }
          else if (!dfaInsertDup(curmon)) {
          }
          dfaRstBlk();
     }
     dfaSetBlk(monfile);
     found=dfaAcqEQ(curmon,&number,0);
     if (found) {
          dfaRstBlk();
          return(curmon);
     }
     else {
          setmem(curmon,sizeof(struct monster),0);
          dfaRstBlk();
          return(NULL);
     }
}

struct item *
get_item(                          /* the same for an item                 */
long number)
{
     int found;

     spin();
     if (curitm == NULL) {
          curitm=(struct item *)galmalloc(sizeof(struct item));
          if (curitm == NULL) {
               return(curitm);
          }
          curitm->dirty=FALSE;
     }
     else if (curitm->dirty) {
          curitm->dirty=FALSE;
          dfaSetBlk(itmfile);
          if (dfaQueryEQ(curitm,0)) {
               dfaAbsRec(NULL,0);
               if (!dfaUpdateDup(curitm)) {
               }
          }
          else if (!dfaInsertDup(curitm)) {
          }
          dfaRstBlk();
     }
     dfaSetBlk(itmfile);
     found=dfaAcqEQ(curitm,&number,0);
     if (found) {
          dfaRstBlk();
          return(curitm);
     }
     else {
          setmem(curitm,sizeof(struct item),0);
          dfaRstBlk();
          return(NULL);
     }
}

struct shop *
get_shop(                          /* the same for a shop                  */
long number)
{
     spin();
     if (curshp == NULL) {
          curshp=(struct shop *)galmalloc(sizeof(struct shop));
          if (curshp == NULL) {
               return(curshp);
          }
          curshp->dirty=FALSE;
     }
     else if (curshp->dirty) {
          dfaSetBlk(shpfile);
          curshp->dirty=FALSE;
          if (dfaQueryEQ(curshp,0)) {
               dfaAbsRec(NULL,0);
               if (!dfaUpdateDup(curshp)) {
               }
          }
          else if (!dfaInsertDup(curshp)) {
          }
          dfaRstBlk();
     }
     dfaSetBlk(shpfile);
     if (dfaAcqEQ(curshp,&number,0)) {
          dfaRstBlk();
          return(curshp);
     }
     else {
          setmem(curshp,sizeof(struct shop),0);
          dfaRstBlk();
          return(NULL);
     }
}

/* Track an item definition and its allowed number of copies. */
void
add_limited(                       /* add an item to the limited list      */
long number,
int limit)
{
     struct limited *lim;

     lim=(struct limited *)galmalloc(sizeof(struct limited));
     if (lim != NULL) {
          setmem(lim,sizeof(struct limited),0);
          lim->number=number;
          lim->limit=limit;
          lim->owners=NULL;
          lim->next=limhead;
          limhead=lim;
     }
     else {
          prat(5,5,"NO MEMORY - restart!");
     }
}

/* Record a character as the owner of a limited item. */
void
add_user_item(                     /* a character has a limited item       */
long number,
char *userid)
{
     struct limited *lim;
     struct owner *own;

     lim=limhead;
     own=(struct owner *)galmalloc(sizeof(struct owner));
     if (own != NULL && userid != NULL) {
          setmem(own,sizeof(struct owner),0);
          own->rec.id=nextid++;
          own->rec.itemnum=number;
          own->rec.owntype=1;
          own->rec.mapnum=0L;
          own->rec.roomnum=0L;
          strcpy(own->rec.userid,userid);
          own->rec.monnum=0L;
          while (lim != NULL) {
               if (lim->number == number) {
                    own->next=lim->owners;
                    lim->owners=own;
               }
               lim=lim->next;
          }
     }
     else {
          prat(5,5,"NO MEMORY - restart!");
     }
}

/* Record a limited item found in a room. */
char
add_room_item(                     /* a room has an item; FALSE if that is */
long number,                       /*   one more than its limit allows     */
struct room *room)
{
     struct limited *lim;
     struct owner *own;
     struct owner *new;
     int count;

     for (lim=limhead ; lim != NULL ; lim=lim->next) {
          if (lim->number == number) {
               for (own=lim->owners,count=0 ; own != NULL ; count++,own=own->next) {
               }
               if (lim->limit <= count) {
                    return(FALSE);
               }
               new=(struct owner *)galmalloc(sizeof(struct owner));
               if (new != NULL && room != NULL) {
                    setmem(new,sizeof(struct owner),0);
                    new->rec.id=nextid++;
                    new->rec.itemnum=number;
                    new->rec.owntype=0;
                    new->rec.mapnum=room->mapnum;
                    new->rec.roomnum=room->roomnum;
                    new->rec.userid[0]='\0';
                    new->rec.monnum=0L;
                    new->next=lim->owners;
                    lim->owners=new;
                    return(TRUE);
               }
          }
     }
     return(TRUE);
}

/* Check whether the item is in the limited-item list. */
char
is_limited(                        /* is it a limited item?                */
long number)
{
     struct limited *lim;

     for (lim=limhead ; lim != NULL ; lim=lim->next) {
          if (lim->number == number) {
               return(TRUE);
          }
     }
     return(FALSE);
}

/* Write the limited-item ownership records to WCCITOWN.DAT. */
void
save_limited(void)                 /* write the list to WCCITOWN.DAT       */
{
     struct limited *lim;
     struct owner *own;
     struct item *itm;
     unsigned long id;
     FILE *fp;
     int count;

     lim=limhead;
     id=1L;
     fp=fopen("WCCERRS.TXT","at");
     while (lim != NULL) {
          for (own=lim->owners,count=0 ; own != NULL ; own=own->next) {
               count++;
               dfaSetBlk(ownfile);
               own->rec.id=id;
               id++;
               if (!dfaInsertDup(own)) {
                    if (fp != NULL) {
                         prat(5,6,"Limited item error (see wccerrs.txt)!");
                         fprintf(fp,"Item error: %d %d %d %d %d %s %d\r\n",
                                 (int)own->rec.id,(int)own->rec.itemnum,own->rec.owntype,
                                 (int)own->rec.mapnum,(int)own->rec.roomnum,
                                 own->rec.userid,(int)own->rec.monnum);
                    }
                    else {
                         prat(5,6,"Limited item error!");
                    }
               }
               dfaRstBlk();
          }
          if (count != 0) {
               itm=get_item(lim->number);
               itm->dirty=TRUE;
               itm->active=count;
               get_item(0L);
          }
          lim=lim->next;
     }
     if (fp != NULL) {
          fclose(fp);
     }
}

/* Provide a callback for an operation that needs no work. */
void
do_nothing(int unused)
{
}

/* Copy a file and report whether the copy succeeded. */
char
copy_file(                         /* copy a file; FALSE if it cannot      */
char *from,
char *to)
{
     FILE *in;
     FILE *out;
     int c='\r';

     in=fopen(from,"rb");
     out=fopen(to,"wb");
     if (in == NULL || out == NULL) {
          return(FALSE);
     }
     while (!feof(in) && c != EOF) {
          c=fgetc(in);
          if (c != EOF) {
               fputc(c,out);
          }
     }
     fclose(in);
     fclose(out);
     return(TRUE);
}

/* Rebuild the data files used by the recovery operation. */
void
recover_files(void)                /* the recovery itself                  */
{
     unsigned long n;
     unsigned long count;
     struct item *itm;
     struct monster *mon;
     struct shop *shop;
     int left;
     char changed;
     SHOWN
     int i;
     int more;
     struct player user;

     if (release) {
          prat(15,10,"Preparing release");
     }
     prat(22,20,"Deleting Active          ");
     if (actfile != NULL) {
          dfaClose(actfile);
     }
#ifdef GCWINNT
     if (access(spr("gcvirdat\\%s",ACTVIRGIN),0) == 0) {
          unlink(spr(datapath,ACTFILE));
          copy_file(spr("gcvirdat\\%s",ACTVIRGIN),spr(datapath,ACTFILE));
     }
     else
#endif
     if (access(ACTVIRGIN,0) == 0) {
          unlink(spr(datapath,ACTFILE));
          copy_file(ACTVIRGIN,spr(datapath,ACTFILE));
     }
     else if (access(spr(datapath,ACTVIRGIN),0) == 0) {
          unlink(spr(datapath,ACTFILE));
          copy_file(spr(datapath,ACTVIRGIN),spr(datapath,ACTFILE));
     }
     actfile=dfaOpen(spr(datapath,ACTFILE),sizeof(struct actmon),NULL);
     dfaSetBlk(actfile);
     n=0L;
     while (dfaStepLO(NULL)) {
          spin();
          if (n == 0L) {
               prat(38,19,"Unusual error - please re-upgrade to latest version");
          }
          if (++n == 100L) {
               prat(38,20,"%d    ",((struct actmon *)actfile->data)->number);
               n=1L;
          }
          dfaDelete();
     }
     dfaRstBlk();
     prat(22,20,"Known Monsters           ");
     maxmon=last_monster();
     dfaSetBlk(monfile);
     for (n=0L ; n <= maxmon ; n++) {
          mon=get_monster(n);
          if (mon != NULL) {
               SHOW(25,prat(38,20,"%d    ",mon->number))
               if (mon->curalive != 0) {
                    mon->curalive=0;
                    mon->dirty=TRUE;
               }
               if (release) {
                    if (mon->killdate != 0) {
                         mon->killdate=0;
                         mon->dirty=TRUE;
                    }
                    if (mon->killtime != 0) {
                         mon->killtime=0;
                         mon->dirty=TRUE;
                    }
               }
          }
     }
     get_monster(0L);
     dfaRstBlk();
     prat(22,20,"Reading items            ");
     dfaSetBlk(itmfile);
     maxitm=last_item();
     for (n=0L ; n <= maxitm ; n++) {
          itm=get_item(n);
          if (itm != NULL) {
               SHOW(25,prat(38,20,"%d    ",itm->number))
               if (itm->limit != 0) {
                    if (itm->active != 0) {
                         itm->active=0;
                         itm->dirty=TRUE;
                    }
                    add_limited(itm->number,itm->limit);
               }
               else if (itm->active != 0) {
                    itm->active=0;
                    itm->dirty=TRUE;
               }
          }
     }
     get_item(0L);
     dfaRstBlk();
     prat(22,20,"Updating Users           ");
     dfaSetBlk(usrfile);
     more=dfaStepLO(&user);
     count=0L;
     while (more && count < 10000L) {
          spin();
          count++;
          changed=FALSE;
          for (i=0 ; i < NINVITEMS ; i++) {
               if (user.items[i] != 0L) {
                    itm=get_item(user.items[i]);
                    if (itm != NULL) {
                         if (itm->limit != 0) {
                              if (release) {
                                   user.items[i]=0L;
                                   user.itemuses[i]=-1;
                                   changed=TRUE;
                              }
                              else {
                                   prat(38,20,"%s %d    ",user.firstname,itm->number);
                                   add_user_item(user.items[i],user.userid);
                              }
                         }
                    }
                    else {
                         user.items[i]=0L;
                         user.itemuses[i]=-1;
                         changed=TRUE;
                    }
               }
          }
          for (i=0 ; i < NKEYS ; i++) {
               if (user.keys[i] != 0L) {
                    itm=get_item(user.keys[i]);
                    if (itm != NULL) {
                         if (itm->limit != 0) {
                              if (release) {
                                   user.keys[i]=0L;
                                   user.keyuses[i]=-1;
                                   changed=TRUE;
                              }
                              else {
                                   prat(38,20,"%s %d    ",user.firstname,itm->number);
                                   add_user_item(user.keys[i],user.userid);
                              }
                         }
                    }
                    else {
                         user.keys[i]=0L;
                         user.keyuses[i]=-1;
                         changed=TRUE;
                    }
               }
          }
          if (user.autoengage == 0) {
               user.autoengage=1;
               changed=TRUE;
          }
          for (i=0 ; i < NABILITY ; i++) {
               if (user.abils[i] > 190) {
                    user.abils[i]=0;
                    user.abilvals[i]=0;
                    changed=TRUE;
               }
          }
          for (i=0 ; i < NSPELLBOOK ; i++) {
               if (user.spellbook[i] == 0xFFFF) {
                    user.spellbook[i]=0;
                    changed=TRUE;
               }
          }
          if (changed) {
               dfaUpdateDup(&user);
          }
          more=dfaStepNX(&user);
     }
     dfaRstBlk();
     prat(38,20,"                               ");
     prat(22,20,"Updating Rooms      ");
     dfaSetBlk(mapfile);
     more=dfaStepLO(&room);
     count=0L;
     while (more && count < 100000L) {
          count++;
          SHOW(50,prat(38,20,"M %d R %d     ",(int)room.mapnum,(int)room.roomnum))
          if (strlen(room.mapfile) == 0) {
               strcpy(room.mapfile,"WCCMAP01.ANS");
               room.changed=TRUE;
          }
          for (i=0 ; i < NROOMMONS ; i++) {
               if (room.monsters[i] != 0L) {
                    room.monsters[i]=0L;
                    room.changed=TRUE;
               }
          }
          if (release) {
               if (room.runic > 0L) {
                    room.runic=0L;
                    room.changed=TRUE;
               }
               if (room.gold > 0L) {
                    room.gold=0L;
                    room.changed=TRUE;
               }
               if (room.platinum > 0L) {
                    room.platinum=0L;
                    room.changed=TRUE;
               }
               if (room.silver > 0L) {
                    room.silver=0L;
                    room.changed=TRUE;
               }
               if (room.copper > 0L) {
                    room.copper=0L;
                    room.changed=TRUE;
               }
               if (room.hidrunic > 0L) {
                    room.hidrunic=0L;
                    room.changed=TRUE;
               }
               if (room.hidgold > 0L) {
                    room.hidgold=0L;
                    room.changed=TRUE;
               }
               if (room.hidplatinum > 0L) {
                    room.hidplatinum=0L;
                    room.changed=TRUE;
               }
               if (room.hidsilver > 0L) {
                    room.hidsilver=0L;
                    room.changed=TRUE;
               }
               if (room.hidcopper > 0L) {
                    room.hidcopper=0L;
                    room.changed=TRUE;
               }
               for (i=0 ; i < NROOMITEMS ; i++) {
                    if (room.items[i] != 0L) {
                         itm=get_item(room.items[i]);
                         if (itm != NULL) {
                              if (itm->gettable) {
                                   room.changed=TRUE;
                                   room.items[i]=0L;
                                   room.itemuses[i]=-2;
                                   room.itemcounts[i]=0;
                              }
                         }
                    }
               }
               for (i=0 ; i < NHIDITEMS ; i++) {
                    if (room.hiditems[i] != 0L) {
                         itm=get_item(room.hiditems[i]);
                         if (itm != NULL) {
                              if (itm->gettable) {
                                   room.changed=TRUE;
                                   room.hiditems[i]=0L;
                                   room.hiduses[i]=-2;
                                   room.hidcounts[i]=0;
                              }
                         }
                    }
               }
          }
          else {
               for (i=0 ; i < NROOMITEMS ; i++) {
                    if (room.items[i] != 0L) {
                         if (!add_room_item(room.items[i],&room)) {
                              room.changed=TRUE;
                              room.items[i]=0L;
                              room.itemuses[i]=0;
                         }
                    }
               }
               for (i=0 ; i < NHIDITEMS ; i++) {
                    if (room.hiditems[i] != 0L) {
                         if (!add_room_item(room.hiditems[i],&room)) {
                              room.changed=TRUE;
                              room.hiditems[i]=0L;
                              room.hiduses[i]=0;
                         }
                    }
               }
          }
          if (room.type == RT_SHOP) {
               shop=get_shop(room.shopnum);
               if (shop != NULL) {
                    for (i=0 ; i < NSHOPITEMS ; i++) {
                         if (shop->items[i] != 0L) {
                              if (shop->qty[i] != 0) {
                                   if (release) {
                                        if (is_limited(shop->items[i])) {
                                             shop->qty[i]=0;
                                             shop->dirty=TRUE;
                                        }
                                   }
                                   else {
                                        for (left=shop->qty[i] ; left > 0 ; left--) {
                                             if (!add_room_item(shop->items[i],&room)) {
                                                  shop->qty[i]--;
                                                  shop->dirty=TRUE;
                                             }
                                        }
                                   }
                              }
                         }
                    }
               }
          }
          if (room.nummonsters != 0) {
               room.changed=TRUE;
               room.nummonsters=0;
          }
          if (room.areacount != 0) {
               room.changed=TRUE;
               room.areacount=0;
          }
          if (room.flags&RF_LASTKILL) {
               room.changed=TRUE;
               room.flags&=~RF_LASTKILL;
          }
          if (room.lastkill != 0) {
               room.changed=TRUE;
               room.lastkill=0;
          }
          if (room.maxmonsters == 0) {
               room.changed=TRUE;
               room.maxmonsters=5;
          }
          if (room.foundmask != 0L || room.searchers != 0) {
               room.changed=TRUE;
               room.foundmask=0L;
               room.searchers=0;
          }
          if (room.changed) {
               room.changed=FALSE;
               if (!dfaUpdateDup(&room)) {
                    prat(5,7,"Update room error!");
               }
          }
          more=dfaStepNX(&room);
     }
     dfaRstBlk();
     get_shop(0L);
     dfaSetBlk(ownfile);
     prat(22,20,"Clearing Limited List      ");
     dfaSetBlk(ownfile);
     while (dfaStepLO(NULL)) {
          dfaDelete();
     }
     prat(22,20,"Saving Limited List      ");
     save_limited();
     dfaRstBlk();
}

/* Invoke database recovery when requested or required. */
void
recover(                           /* recover the data files               */
int ifneeded)                      /*   only if the last run was cut off?  */
{
     FILE *fp;

     if (ifneeded && access("WCCRECOV.FLG",0) != 0) {
          return;
     }
     fp=fopen("WCCRECOV.FLG","w");
     if (fp != NULL) {
          fprintf(fp,"MajorMUD Recovery required\n");
          fclose(fp);
     }
     recover_files();
     get_monster(0L);
     get_room(0L,0L);
     get_item(0L);
     if (access("WCCRECOV.FLG",0) == 0) {
          unlink("WCCRECOV.FLG");
     }
}

/* Restore the spell slots in one character record. */
void
fix_user(                          /* give a character all spell slots     */
char *userid)
{
     struct player user;

     if (userid == NULL) {
          return;
     }
     printf("Fixing user %s.\n",userid);
     dfaSetBlk(usrfile);
     if (dfaAcqEQ(&user,userid,0)) {
          if (user.nkeyslots < NKEYS) {
               user.nkeyslots=NKEYS;
          }
          if (dfaUpdateDup(&user)) {
               printf("Fixed user %s.\n",userid);
          }
     }
     else {
          printf("No user fixed - please try again.\n");
     }
     dfaRstBlk();
}

/* Remove coins and items from the selected rooms. */
void
clear_rooms(                       /* remove coins and items from rooms    */
int all)                           /*   of gang houses, too?               */
{
     unsigned long roomnum;
     unsigned long mapnum;
     unsigned long nomap;
     unsigned long misses;
     struct room *room;
     struct item *itm;
     char found;
     char counted;
     SHOWN
     int i;

     nomap=0L;
     for (mapnum=1L ; nomap < 100L && mapnum <= 0x7FFFFFFFL ; mapnum++) {
          misses=0L;
          found=FALSE;
          counted=FALSE;
          for (roomnum=1L ; misses < 50L && roomnum <= 0x7FFFFFFFL ; roomnum++) {
               SHOW(75,prat(22,20,"Map %d Room %d     ",(int)mapnum,(int)roomnum))
               room=get_room(roomnum,mapnum);
               if (room != NULL) {
                    if (room->runic != 0L) {
                         room->runic=0L;
                         room->changed=TRUE;
                    }
                    if (room->platinum != 0L) {
                         room->platinum=0L;
                         room->changed=TRUE;
                    }
                    if (room->gold != 0L) {
                         room->gold=0L;
                         room->changed=TRUE;
                    }
                    if (room->silver != 0L) {
                         room->silver=0L;
                         room->changed=TRUE;
                    }
                    if (room->copper != 0L) {
                         room->copper=0L;
                         room->changed=TRUE;
                    }
                    if (room->hidrunic != 0L) {
                         room->hidrunic=0L;
                         room->changed=TRUE;
                    }
                    if (room->hidplatinum != 0L) {
                         room->hidplatinum=0L;
                         room->changed=TRUE;
                    }
                    if (room->hidgold != 0L) {
                         room->hidgold=0L;
                         room->changed=TRUE;
                    }
                    if (room->hidsilver != 0L) {
                         room->hidsilver=0L;
                         room->changed=TRUE;
                    }
                    if (room->hidcopper != 0L) {
                         room->hidcopper=0L;
                         room->changed=TRUE;
                    }
                    found=TRUE;
                    if (all == 1) {
                         for (i=0 ; i < NROOMITEMS ; i++) {
                              if (room->items[i] != 0L) {
                                   itm=get_item(room->items[i]);
                                   if (itm != NULL && itm->gettable) {
                                        room->items[i]=0L;
                                        room->itemuses[i]=-1;
                                        room->itemcounts[i]=0;
                                        room->changed=TRUE;
                                   }
                              }
                         }
                         for (i=0 ; i < NHIDITEMS ; i++) {
                              if (room->hiditems[i] != 0L) {
                                   itm=get_item(room->hiditems[i]);
                                   if (itm != NULL && itm->gettable) {
                                        room->hiditems[i]=0L;
                                        room->hiduses[i]=-1;
                                        room->hidcounts[i]=0;
                                        room->changed=TRUE;
                                   }
                              }
                         }
                    }
                    else if (!(room->flags&RF_GANGHOUSE)) {
                         for (i=0 ; i < NROOMITEMS ; i++) {
                              if (room->items[i] != 0L) {
                                   itm=get_item(room->items[i]);
                                   if (itm != NULL && itm->gettable) {
                                        room->items[i]=0L;
                                        room->itemuses[i]=-1;
                                        room->itemcounts[i]=0;
                                        room->changed=TRUE;
                                   }
                              }
                         }
                         for (i=0 ; i < NHIDITEMS ; i++) {
                              if (room->hiditems[i] != 0L) {
                                   itm=get_item(room->hiditems[i]);
                                   if (itm != NULL && itm->gettable) {
                                        room->hiditems[i]=0L;
                                        room->hiduses[i]=-1;
                                        room->hidcounts[i]=0;
                                        room->changed=TRUE;
                                   }
                              }
                         }
                    }
               }
               else {
                    misses++;
                    if (!found && !counted) {
                         nomap++;
                         counted=TRUE;
                    }
               }
          }
     }
     get_monster(0L);
     get_room(0L,0L);
     get_item(0L);
}

/* Merge characters, bank accounts and gangs from another database directory. */
void
merge_files(                       /* add the characters, bank accounts    */
char *todir,                       /*   and gangs of one directory to      */
char *fromdir)                     /*   those of another                   */
{
     DFAFILE *fromusr;
     DFAFILE *frombnk;
     DFAFILE *fromgng;
     FILE *fp;
     long count;
     int more;
     struct player user;
     struct bankbook bank;
     struct gang gang;

     usrfile=dfaOpen(spr("%s\\%s",todir,USERFILE),sizeof(struct player),NULL);
     bnkfile=dfaOpen(spr("%s\\%s",todir,BANKFILE),sizeof(struct bankbook),NULL);
     gngfile=dfaOpen(spr("%s\\%s",todir,GANGFILE),sizeof(struct gang),NULL);
     fromusr=dfaOpen(spr("%s\\%s",fromdir,USERFILE),sizeof(struct player),NULL);
     frombnk=dfaOpen(spr("%s\\%s",fromdir,BANKFILE),sizeof(struct bankbook),NULL);
     fromgng=dfaOpen(spr("%s\\%s",fromdir,GANGFILE),sizeof(struct gang),NULL);
     fp=fopen("wccmerge.err","at");
     if (fp != NULL) {
          prat(22,19,"Errors appended to wccmerge.err");
     }
     prat(22,20,"Updating Users           ");
     dfaSetBlk(fromusr);
     more=dfaStepLO(&user);
     count=0L;
     while (more && count < 10000L) {
          spin();
          count++;
          dfaSetBlk(usrfile);
          if (!dfaInsertDup(&user)) {
               if (fp != NULL) {
                    fprintf(fp,"%s is a duplicate user.\n",user.userid);
               }
          }
          dfaRstBlk();
          more=dfaStepNX(&user);
     }
     dfaRstBlk();
     prat(22,20,"Updating Banks           ");
     dfaSetBlk(frombnk);
     more=dfaStepLO(&bank);
     count=0L;
     while (more && count < 10000L) {
          spin();
          count++;
          dfaSetBlk(bnkfile);
          if (!dfaInsertDup(&bank)) {
               if (fp != NULL) {
                    fprintf(fp,"%s is a duplicate bank account.\n",bank.userid);
               }
          }
          dfaRstBlk();
          more=dfaStepNX(&bank);
     }
     dfaRstBlk();
     prat(22,20,"Updating Gangs           ");
     dfaSetBlk(fromgng);
     more=dfaStepLO(&gang);
     count=0L;
     while (more && count < 10000L) {
          spin();
          count++;
          dfaSetBlk(gngfile);
          if (!dfaInsertDup(&gang)) {
               if (fp != NULL) {
                    fprintf(fp,"%s is a duplicate gang.\n",gang.key);
               }
          }
          dfaRstBlk();
          more=dfaStepNX(&gang);
     }
     dfaRstBlk();
     prat(38,20,"                               ");
     if (fp != NULL) {
          fclose(fp);
     }
     if (usrfile != NULL) {
          dfaClose(usrfile);
     }
     if (gngfile != NULL) {
          dfaClose(gngfile);
     }
     if (bnkfile != NULL) {
          dfaClose(bnkfile);
     }
     if (fromusr != NULL) {
          dfaClose(fromusr);
     }
     if (fromgng != NULL) {
          dfaClose(fromgng);
     }
     if (frombnk != NULL) {
          dfaClose(frombnk);
     }
}

/* Restore a single character record from another data file. */
void
restore_user(                      /* copy one character from another file */
char *name,
char *userid)
{
     DFAFILE *from;
     FILE *fp;
     int more;
     struct player user;

     usrfile=dfaOpen(spr("%s\\%s",".",USERFILE),sizeof(struct player),NULL);
     from=dfaOpen(spr("%s\\%s",".",name),sizeof(struct player),NULL);
     fp=fopen("wccmerge.err","at");
     if (fp != NULL) {
          prat(22,19,"Errors appended to wccmerge.err");
     }
     prat(22,18,"UNSUPPORTED FEATURE");
     prat(22,20,"Updating Users           ");
     dfaSetBlk(from);
     more=dfaAcqEQ(&user,userid,0);
     if (more) {
          dfaSetBlk(usrfile);
          more=dfaAcqEQ(NULL,userid,0);
          if (more) {
               if (fp != NULL) {
                    fprintf(fp,"%s was a duplicate user.\n",user.userid);
               }
               dfaDelete();
          }
          if (!dfaInsertDup(&user)) {
               if (fp != NULL) {
                    fprintf(fp,"%s could not be inserted!.\n",user.userid);
               }
          }
          else {
               if (fp != NULL) {
                    fprintf(fp,"%s has been inserted.\n",user.userid);
               }
          }
          dfaRstBlk();
     }
     else {
          if (fp != NULL) {
               fprintf(fp,"%s was not found in source database.\n",user.userid);
          }
     }
     dfaRstBlk();
     prat(38,20,"                               ");
     if (fp != NULL) {
          fclose(fp);
     }
     if (usrfile != NULL) {
          dfaClose(usrfile);
     }
     if (from != NULL) {
          dfaClose(from);
     }
}

/* Remove MajorMUD Plus descriptions and registries. */
void
clear_plus_data(void)              /* remove the descriptions and registry */
{                                  /*   entries of MajorMUD Plus           */
     DFAFILE *genfile;
     long count;
     struct genrec *rec;
     int more;

     if (!ask_yesno("Are you sure you want to do this? (THERE IS NO UNDO) ",0)) {
          return;
     }
     genfile=dfaOpen(GENFILE,8192,NULL);
     dfaSetBlk(genfile);
     more=dfaStepLO(NULL);
     count=0L;
     while (more && count < 30000L) {
          rec=(struct genrec *)genfile->data;
          spin();
          if (strcmp(rec->name,"WCCMMPLS_DESC") == 0
           || strcmp(rec->name,"WCCMMPLS_REG") == 0) {
               dfaDelete();
               more=dfaStepLO(NULL);
               count=0L;
               continue;
          }
          count++;
          more=dfaStepNX(NULL);
     }
     dfaRstBlk();
     dfaClose(genfile);
}

/* Place a contest rune inside the selected range of rooms. */
char
place_rune(                        /* put a rune into a room               */
long mapnum,
long roomnum,
char hidden)
{
     struct room *room;
     int i;

     spin();
     room=get_room(roomnum,mapnum);
     if (room != NULL) {
          if (!(room->flags&RF_NOCONTEST)) {
               if (hidden) {
                    for (i=0 ; i < NHIDITEMS ; i++) {
                         if (room->hiditems[i] == 0L) {
                              room->changed=TRUE;
                              room->hiditems[i]=CONTEST_ITEM;
                              room->hiduses[i]=0;
                              room->hidcounts[i]=0;
                              return(TRUE);
                         }
                    }
               }
               else {
                    for (i=0 ; i < NROOMITEMS ; i++) {
                         if (room->items[i] == 0L) {
                              room->changed=TRUE;
                              room->items[i]=CONTEST_ITEM;
                              room->itemuses[i]=0;
                              room->itemcounts[i]=0;
                              return(TRUE);
                         }
                    }
               }
          }
     }
     printf("Failed\n");
     return(FALSE);
}

/* Distribute the runes used by the contest. */
void
start_contest(                     /* place the runes of a contest         */
char hidden)                       /*   hidden or visible, 2 = ask         */
{
     FILE *fp;
     int choice=0;
     char *styles[]={
          "Visible Items",
          "Hidden Items",
          NULL
     };
     long lo;
     long hi;
     long roomnum;
     int tries;
     char placed;
     int left;
     FILE *res;
     int i;

     if (access("wcccntst.flg",0) == 0) {
          prat(16,19,"You must finish the last contest first");
          return;
     }
     fp=fopen("wcccntst.flg","wt");
     res=fopen("wcccntst.res","at");
     if (res == NULL) {
          printf("Failed to open contest file %s!  Contest not started yet.\n","wcccntst.res");
          if (fp != NULL) {
               fclose(fp);
          }
          return;
     }
     if (fp != NULL) {
          fprintf(fp,"Contest in progress\r\n");
          fclose(fp);
     }
     fprintf(res,"Contest starting\n");
     if (hidden == 2) {
          draw_box(19,7,58,14,"  Style  ");
          choice=choowd(styles,choice,21,9,56,13,1);
          switch (choice) {
          default:
          case 0:
               hidden=FALSE;
               break;
          case 1:
               hidden=TRUE;
               break;
          }
     }
     prat(16,17,"Working\n");
     for (i=0 ; runes[i].mapnum != 0L ; i++) {
          lo=runes[i].loroom;
          hi=runes[i].hiroom;
          if (lo > hi) {
               lo=hi;
               hi=runes[i].loroom;
          }
          tries=0;
          left=runes[i].count;
          do {
               do {
                    roomnum=random_between(lo,hi+1L);
                    placed=place_rune(runes[i].mapnum,roomnum,hidden);
                    if (placed) {
                         fprintf(res,"Placed a %s rune in map %d room %d.\n",
                                 hidden ? "hidden" : "visible",
                                 (int)runes[i].mapnum,(int)roomnum);
                    }
                    tries++;
               } while (!placed && tries < 50);
               left--;
          } while (left != 0);
     }
     get_room(0L,0L);
     fprintf(res,"Contest started\n");
     fclose(res);
}

/* Remove the contest runes from the map. */
void
finish_contest(void)               /* collect the runes again              */
{
     FILE *fp;
     char changed;
     long count;
     int roomnum;
     int mapnum;
     int i;
     int more;
     static struct room room;
     static struct player user;

     if (access("wcccntst.flg",0) != 0) {
          prat(16,19,"You must start a contest before finishing one");
          return;
     }
     fp=fopen("wcccntst.res","at");
     if (fp == NULL) {
          printf("Failed to open results file %s!  Contest not finished yet.\n","wcccntst.res");
          return;
     }
     fprintf(fp,"Finishing contest....\n");
     dfaSetBlk(mapfile);
     more=dfaStepLO(&room);
     count=0L;
     while (more && count < 60000L) {
          count++;
          roomnum=(int)room.roomnum;
          mapnum=(int)room.mapnum;
          spin();
          for (i=0 ; i < NHIDITEMS ; i++) {
               if (room.hiditems[i] == CONTEST_ITEM) {
                    fprintf(fp,"Found hidden in room %d on map %d.\n",roomnum,mapnum);
                    room.changed=TRUE;
                    room.hiditems[i]=0L;
                    room.hiduses[i]=-2;
                    room.hidcounts[i]=0;
               }
          }
          for (i=0 ; i < NROOMITEMS ; i++) {
               if (room.items[i] == CONTEST_ITEM) {
                    fprintf(fp,"Found hidden in room %d on map %d.\n",roomnum,mapnum);
                    room.changed=TRUE;
                    room.items[i]=0L;
                    room.itemuses[i]=-2;
                    room.itemcounts[i]=0;
               }
          }
          if (room.changed) {
               room.changed=FALSE;
               dfaSetBlk(mapfile);
               if (!dfaUpdateDup(&room)) {
                    prat(5,7,"Update room error!");
               }
          }
          dfaSetBlk(mapfile);
          more=dfaStepNX(&room);
     }
     dfaRstBlk();
     dfaSetBlk(usrfile);
     more=dfaStepLO(&user);
     count=0L;
     while (more && count < 10000L) {
          spin();
          count++;
          changed=FALSE;
          for (i=0 ; i < NINVITEMS ; i++) {
               if (user.items[i] == CONTEST_ITEM) {
                    fprintf(fp,"Found on user %s (Real userid: %s).\n",user.firstname,user.userid);
                    user.items[i]=0L;
                    user.itemuses[i]=-1;
                    changed=TRUE;
               }
          }
          if (changed) {
               dfaUpdateDup(&user);
          }
          more=dfaStepNX(&user);
     }
     dfaRstBlk();
     fprintf(fp,"Contest Finished.\n");
     fclose(fp);
     unlink("wcccntst.flg");
}

/* List the rooms that currently contain contest runes. */
void
contest_status(void)               /* list where the runes are             */
{
     FILE *fp;
     long count;
     int roomnum;
     int mapnum;
     int i;
     int more;
     static struct room room;
     static struct player user;

     if (access("wcccntst.flg",0) != 0) {
          prat(16,19,"You must start a contest before getting the status of one");
          return;
     }
     fp=fopen("wcccntst.res","at");
     if (fp == NULL) {
          printf("Failed to open results file %s!  Could not generate status.\n","wcccntst.res");
          return;
     }
     fprintf(fp,"Status of contest....\n");
     dfaSetBlk(mapfile);
     more=dfaStepLO(&room);
     count=0L;
     while (more && count < 60000L) {
          count++;
          roomnum=(int)room.roomnum;
          mapnum=(int)room.mapnum;
          spin();
          for (i=0 ; i < NHIDITEMS ; i++) {
               if (room.hiditems[i] == CONTEST_ITEM) {
                    fprintf(fp,"Found hidden in room %d on map %d.\n",roomnum,mapnum);
               }
          }
          for (i=0 ; i < NROOMITEMS ; i++) {
               if (room.items[i] == CONTEST_ITEM) {
                    fprintf(fp,"Found visible in room %d on map %d.\n",roomnum,mapnum);
               }
          }
          dfaSetBlk(mapfile);
          more=dfaStepNX(&room);
     }
     dfaRstBlk();
     dfaSetBlk(usrfile);
     more=dfaStepLO(&user);
     count=0L;
     while (more && count < 10000L) {
          spin();
          count++;
          for (i=0 ; i < NINVITEMS ; i++) {
               if (user.items[i] == CONTEST_ITEM) {
                    fprintf(fp,"Found on user %s (Real userid: %s).\n",user.firstname,user.userid);
               }
          }
          dfaSetBlk(usrfile);
          more=dfaStepNX(&user);
     }
     dfaRstBlk();
     fprintf(fp,"Contest Status Finished.\n");
     fclose(fp);
}

/* Run the menu for configuring and inspecting rune contests. */
void
contest_menu(void)                 /* menu for the contests                */
{
     int choice=0;
     char *options[]={
          "Start New Contest",
          "Finish Old Contest",
          "Get status of Contest",
          "Exit",
          NULL
     };
     char done=FALSE;

     while (!done) {
          draw_box(19,6,58,14,"  Options  ");
          choice=choowd(options,choice,21,8,56,13,1);
          prat(16,19,"                                             ");
          switch (choice) {
          default:
          case 3:
               done=TRUE;
               break;
          case 2:
               if (access("wcccntst.flg",0) == 0) {
                    push_screen(0);
                    contest_status();
                    pop_screen(0);
               }
               else {
                    prat(16,19,"You must start a contest before getting the status of one");
               }
               break;
          case 1:
               if (access("wcccntst.flg",0) == 0) {
                    push_screen(0);
                    finish_contest();
                    pop_screen(0);
               }
               else {
                    prat(16,19,"You must start a contest before finishing one");
               }
               break;
          case 0:
               if (access("wcccntst.flg",0) == 0) {
                    prat(16,19,"You must finish the last contest first");
               }
               else {
                    push_screen(0);
                    start_contest(2);
                    pop_screen(0);
               }
               break;
          }
     }
}

/* Create missing data files from the empty database templates. */
void
make_files(void)                   /* make missing files from the empty    */
{                                  /*   .VIR ones                          */
     if (access(spr(datapath,ACTFILE),0) != 0) {
#ifdef GCWINNT
          if (access(spr("gcvirdat\\%s",ACTVIRGIN),0) == 0) {
               copy_file(spr("gcvirdat\\%s",ACTVIRGIN),spr(datapath,ACTFILE));
          }
          else
#endif
          if (access(ACTVIRGIN,0) == 0) {
               copy_file(ACTVIRGIN,spr(datapath,ACTFILE));
          }
          else if (access(spr(datapath,ACTVIRGIN),0) == 0) {
               copy_file(spr(datapath,ACTVIRGIN),spr(datapath,ACTFILE));
          }
     }
     if (access(spr(datapath,OWNFILE),0) != 0) {
#ifdef GCWINNT
          if (access(spr("gcvirdat\\%s",OWNVIRGIN),0) == 0) {
               copy_file(spr("gcvirdat\\%s",OWNVIRGIN),spr(datapath,OWNFILE));
          }
          else
#endif
          if (access(OWNVIRGIN,0) == 0) {
               copy_file(OWNVIRGIN,spr(datapath,OWNFILE));
          }
          else if (access(spr(datapath,OWNVIRGIN),0) == 0) {
               copy_file(spr(datapath,OWNVIRGIN),spr(datapath,OWNFILE));
          }
     }
}

/* Remove small quantities of coins left in rooms. */
void
sweep_coins(void)                  /* remove small change from the rooms   */
{                                  /*   as WCCMMUD.MSG's options say       */
     HMCVFILE mb;
     int houses;
     int changed=0;
     int level;
     SHOWN
     struct room room;

     mb=opnmsg("WCCMMUD.MCV");
     if (mb == NULL) {
          catastro("Cannot open WCCMMUD.MCV!");
     }
     houses=ynopt(73);
     level=tokopt(72,"NONE","COPPER","SILVER","GOLD","PLATINUM","USER_DEFINED",NULL);
     prat(22,20,"Sweeping Rooms      ");
     if (level > 1) {
          dfaSetBlk(mapfile);
          while (dfaStepNX(&room)) {
               SHOW(50,prat(38,20,"M %lu R %lu     ",room.mapnum,room.roomnum))
               if (houses || (!houses && room.ganghouse == 0)) {
                    if (level >= 2
                     && (room.copper != 0L || room.hidcopper != 0L)) {
                         room.copper=0L;
                         room.hidcopper=0L;
                         changed++;
                    }
                    if (level >= 3
                     && (room.silver != 0L || room.hidsilver != 0L)) {
                         room.silver=0L;
                         room.hidsilver=0L;
                         changed++;
                    }
                    if (level >= 4
                     && (room.gold != 0L || room.hidgold != 0L)) {
                         room.gold=0L;
                         room.hidgold=0L;
                         changed++;
                    }
                    if (level >= 5
                     && (room.platinum != 0L || room.hidplatinum != 0L)) {
                         room.platinum=0L;
                         room.hidplatinum=0L;
                         changed++;
                    }
                    if (level >= 6
                     && (room.runic != 0L || room.hidrunic != 0L)) {
                         room.runic=0L;
                         room.hidcopper=0L;
                         changed++;
                    }
                    if (changed) {
                         changed=0;
                         dfaUpdate(&room);
                    }
               }
          }
          dfaRstBlk();
     }
     clsmsg(mb);
}

/* Initialize the utility and dispatch the requested maintenance operation. */
int
main(
int argc,
char *argv[])
{
     FILE *fp;
     char done=FALSE;
     char recovery;
     char ifneeded=FALSE;
     HMCVFILE mb;
     char *dir;
     char *src;
     char *dst;
     char plus=FALSE;
#ifndef GCWINNT
     char userid[30];
#endif
     char *options[]={
          "Database Recovery",
          "Coin Sweep (based on CNF options)",
          "Remove Items from all rooms",
          "Ganghouse Cleanup Options",
          "Remove items from non-ganghouses",
          "Action Editor (MajorMUD Plus - EE)",
          "Clear Plus data (MajorMUD Plus - EE)",
          "Contests (MajorMUD Plus - EE)",
          "Exit",
          NULL
     };
     char *code;
     char contest=FALSE;
     char start=FALSE;
     char finish=FALSE;
     char hidden=2;
     char status=FALSE;
#ifdef GCWINNT
     char userid[30];
#endif
     int i;

     TRY
#ifdef GCWINNT
     if (!canRunUtil()) {
          MessageBox(NULL,"\nUnable to proceed, another Worldgroup process is active.",
                     argv[0],MB_ICONSTOP|MB_SETFOREGROUND|MB_TASKMODAL);
          return(1);
     }
#endif
     srand((unsigned)time(NULL));
     initvid();
     release=FALSE;
     recovery=FALSE;
     inimsg(8192);
     if (access("WCCMMPLS.MCV",0) == 0) {
          mb=opnmsg("WCCMMPLS.MCV");
          code=stgopt(3);
          rstmbk();
          clsmsg(mb);
#ifdef GCWINNT
          if (strlen(code) == 10) {
#else
          if (sameas(code,make_palindrome_code_a(getrno()))) {
#endif
               plus=TRUE;
          }
     }
     else {
          plus=FALSE;
     }
     if (argc == 3) {
          if (stricmp(argv[1],"-fix") == 0) {
               usrfile=dfaOpen(USERFILE,sizeof(struct player),NULL);
               if (usrfile != NULL) {
                    setmem(userid,sizeof(userid),0);
                    strcpy(userid,argv[2]);
                    userid[sizeof(userid)-1]='\0';
                    fix_user(userid);
                    dfaClose(usrfile);
                    clsvid();
                    exit(0);
               }
          }
     }
     else if (argc == 4) {
          if (stricmp(argv[1],"-merge") == 0) {
               if (plus) {
                    merge_files(argv[2],argv[3]);
               }
               else {
                    printf("You need MajorMUD Plus - Entertainment Edition to merge databases.\r");
               }
               clsvid();
               exit(0);
          }
          else if (stricmp(argv[1],"-restoreuser") == 0) {
               if (plus) {
                    restore_user(argv[2],argv[3]);
               }
               else {
                    printf("You need MajorMUD Plus - Entertainment Edition to restore users.\r");
               }
               clsvid();
               exit(0);
          }
     }
     for (i=1 ; i < argc ; i++) {
          if (stricmp(argv[i],"-recover") == 0) {
               recovery=TRUE;
               ifneeded=FALSE;
          }
          else if (stricmp(argv[i],"-needed") == 0) {
               recovery=TRUE;
               ifneeded=TRUE;
          }
          else if (stricmp(argv[i],"-wccrelease") == 0) {
               release=TRUE;
          }
          else if (stricmp(argv[i],"-hidden") == 0) {
               hidden=TRUE;
          }
          else if (stricmp(argv[i],"-visible") == 0) {
               hidden=FALSE;
          }
          else if (stricmp(argv[i],"-start") == 0) {
               start=TRUE;
          }
          else if (stricmp(argv[i],"-status") == 0) {
               status=TRUE;
          }
          else if (stricmp(argv[i],"-finish") == 0) {
               finish=TRUE;
          }
          else if (stricmp(argv[i],"-fast") == 0) {
          }
          else if (stricmp(argv[i],"-contest") == 0) {
               if (plus) {
                    contest=TRUE;
               }
               else {
                    printf("You must have MajorMUD Plus - Entertainment Edition to use contest mode.\r");
                    clsvid();
                    exit(1);
               }
          }
          else {
               printf("No arguments -- Menu driven\n");
               printf("-recover     -- Just Recover\n");
               printf("-needed      -- Just Recover, but only if needed\n");
               printf("-fast        -- Perform a 'fast' recovery (obsoleted option)\n");
               printf("                (used in conjunction with -recover or -needed)\n");
               printf("-?           -- This display\n");
               printf("\n");
               printf("-contest                  -- Contest Menu\n");
               printf("-contest -start           -- Start contest with menu choice\n");
               printf("-contest -start -hidden   -- Start contest with hidden items\n");
               printf("-contest -start -visible  -- Start contest with hidden items\n");
               printf("-contest -finish          -- Finish contest\n");
               printf("-contest -status          -- Get status of contest\n");
               clsvid();
               exit(1);
          }
     }
     mb=opnmsg("WCCMMUD.MCV");
     dir=stgopt(62);
     rstmbk();
     clsmsg(mb);
     if (dir != NULL) {
          if (*dir == '\0') {
               sprintf(datapath,".\\%%s");
          }
          else {
               for (src=dir,dst=datapath ; *src != '\0' ; dst++,src++) {
                    *dst=*src;
               }
               if (dir[strlen(dir)-1] == '\\') {
                    *dst++='%';
                    *dst++='s';
                    *dst='\0';
               }
               else {
                    *dst++='\\';
                    *dst++='%';
                    *dst++='s';
                    *dst='\0';
               }
          }
          galfree(dir);
     }
     else {
          sprintf(datapath,".\\%%s");
     }
     make_files();
     actfile=dfaOpen(spr(datapath,ACTFILE),sizeof(struct actmon),NULL);
     racfile=dfaOpen(spr(datapath,RACEFILE),sizeof(struct race),NULL);
     clsfile=dfaOpen(spr(datapath,CLASSFILE),sizeof(struct class),NULL);
     usrfile=dfaOpen(spr(datapath,USERFILE),sizeof(struct player),NULL);
     mapfile=dfaOpen(spr(datapath,MAPFILE),sizeof(struct room),NULL);
     shpfile=dfaOpen(spr(datapath,SHOPFILE),sizeof(struct shop),NULL);
     itmfile=dfaOpen(spr(datapath,ITEMFILE),sizeof(struct item),NULL);
     ownfile=dfaOpen(spr(datapath,OWNFILE),sizeof(struct itemown),NULL);
     splfile=dfaOpen(spr(datapath,SPELLFILE),sizeof(struct spell),NULL);
     monfile=dfaOpen(spr(datapath,KNMFILE),sizeof(struct monster),NULL);
     bnkfile=dfaOpen(spr(datapath,BANKFILE),sizeof(struct bankbook),NULL);
     msgfile=dfaOpen(spr(datapath,MSGFILE),sizeof(struct mudmsg),NULL);
     txtfile=dfaOpen(spr(datapath,TEXTFILE),sizeof(struct textblk),NULL);
     gngfile=dfaOpen(spr(datapath,GANGFILE),sizeof(struct gang),NULL);
     socfile=dfaOpen(spr(datapath,SOCFILE),sizeof(struct action),NULL);
     scnbuf=galmalloc(SCNSIZE);
     save_screen();
     load_screen("wccmmutl.bin");
     if (access("WCCRECOV.FLG",0) == 0) {
          prat(20,5,"Recovery Required");
     }
     i=0;
     if (recovery || contest) {
          done=TRUE;
     }
     while (!done) {
          draw_box(19,5,58,14,"  Options  ");
          i=choowd(options,i,21,7,56,13,1);
          switch (i) {
          case 0:
               push_screen(0);
               recover(0);
               pop_screen(0);
               break;
          case 1:
               push_screen(0);
               sweep_coins();
               pop_screen(0);
               break;
          case 2:
               fp=fopen("wccrecov.flg","a");
               fprintf(fp,"Cleanup needed on board startup");
               fclose(fp);
               push_screen(0);
               clear_rooms(1);
               pop_screen(0);
               break;
          case 3:
               push_screen(0);
               gang_house_menu();
               pop_screen(0);
               break;
          case 4:
               fp=fopen("wccrecov.flg","a");
               fprintf(fp,"Cleanup needed on board startup");
               fclose(fp);
               push_screen(0);
               clear_rooms(0);
               pop_screen(0);
               break;
          case 5:
               if (plus) {
                    push_screen(0);
                    edit_actions(0);
                    pop_screen(0);
               }
               else {
                    message_box("The MajorMUD Action Editor is only available with MajorMUD Plus",
                                "Please contact Metropolis to purchase MajorMUD Plus",
                                "at 913-661-0601 or www.majormud.com");
               }
               break;
          case 6:
               if (plus) {
                    push_screen(0);
                    clear_plus_data();
                    pop_screen(0);
               }
               else {
                    message_box("You need MajorMUD Plus to be able to clear registries and descriptions",
                                "Please contact Metropolis to purchase MajorMUD Plus at",
                                "913-661-0601 or www.majormud.com");
               }
               break;
          case 7:
               if (plus) {
                    push_screen(0);
                    contest_menu();
                    pop_screen(0);
               }
               else {
                    message_box("You need MajorMUD Plus to be able to run contests",
                                "Please contact Metropolis to purchase",
                                "MajorMUD Plus at 913-661-0601 or www.majormud.com");
               }
               break;
          default:
          case 8:
               done=TRUE;
               break;
          }
     }
     if (recovery) {
          recover(ifneeded);
     }
     if (contest) {
          if (start) {
               start_contest(hidden);
          }
          else if (finish) {
               finish_contest();
          }
          else if (status) {
               contest_status();
          }
          else {
               contest_menu();
          }
     }
     if (racfile != NULL) {
          dfaClose(racfile);
     }
     if (clsfile != NULL) {
          dfaClose(clsfile);
     }
     if (usrfile != NULL) {
          dfaClose(usrfile);
     }
     if (mapfile != NULL) {
          dfaClose(mapfile);
     }
     if (shpfile != NULL) {
          dfaClose(shpfile);
     }
     if (itmfile != NULL) {
          dfaClose(itmfile);
     }
     if (ownfile != NULL) {
          dfaClose(ownfile);
     }
     if (splfile != NULL) {
          dfaClose(splfile);
     }
     if (monfile != NULL) {
          dfaClose(monfile);
     }
     if (actfile != NULL) {
          dfaClose(actfile);
     }
     if (bnkfile != NULL) {
          dfaClose(bnkfile);
     }
     if (msgfile != NULL) {
          dfaClose(msgfile);
     }
     if (gngfile != NULL) {
          dfaClose(gngfile);
     }
     if (txtfile != NULL) {
          dfaClose(txtfile);
     }
     if (socfile != NULL) {
          dfaClose(socfile);
     }
     restore_screen();
     clsvid();
     return(0);
#ifdef GCWINNT
     EXCEPT
     return(1);
#endif
}
