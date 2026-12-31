/***************************************************************************
 *                                                                         *
 *   DBCON.C                                                               *
 *                                                                         *
 *   Major Mud Conversion: converts MajorMUD's Btrieve data files from an  *
 *   older record layout to the current one.  The command line offers the  *
 *   two conversions of the map file that the last version was made for:   *
 *                                                                         *
 *        dbcon -r     convert WCCMP002.DAT to newmp001.dat                *
 *        dbcon -e     compare WCCMP002.DAT with newmap_o.dat              *
 *                                                                         *
 *   The other conversions, and the routines that check them or show the   *
 *   contents of a file, belong to earlier versions.  Nothing calls them   *
 *   any more.                                                             *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "mudport.h"
#include "mudrecs.h"
#include "oldrecs.h"

#define PROGNAME "dbcon"
#define VERSION  "1.2"

                                   /* names of MajorMUD's data files       */
#ifdef GCWINNT
#define MAPFILE  "WCCMP002.DAT"
#define ACTFILE  "WCCACMS2.DAT"
#define ITEMFILE "WCCITEM2.DAT"
#define KNMFILE  "WCCKNMS2.DAT"
#define USERFILE "WCCUSER2.DAT"
#else
#define MAPFILE  "WCCMP001.DAT"
#define ACTFILE  "WCCACMSR.DAT"
#define ITEMFILE "WCCITEMS.DAT"
#define KNMFILE  "WCCKNMSR.DAT"
#define USERFILE "WCCUSERS.DAT"
#endif

#define ONEBILLION 1000000000L     /* experience is kept in two parts      */
#define NLIMITED   193             /* limited items in WCCITEMS.DAT        */

int check_room(int recno);
int check_actmon(int recno);
int check_item(int recno);
int check_monster(int total);
int check_player(int recno);
void show_sizes(void);
void list_items(void);
void restructure_exp(void);
void update_rooms(void);
void show_new_players(void);
void show_edited_players(void);
void check_textblks(void);
void show_room(void);
void show_monster(void);
void count_limited_items(void);
void convert_textblks(void);
void convert_rooms(void);
void convert_actmons(void);
void convert_items(void);
void convert_monsters(void);
void convert_monsters_level_1(void);
void convert_players(void);
void zero_fill(char *s,int len);
void convert_map(void);
int convert_room(struct oldroom *old);
int fix_map(void);
int fix_room(struct oldroom *old);
void compare_map(void);

/* Compare fields from a converted room with their legacy values. */
int
check_room(int recno)              /* compare a converted room              */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     int same=FALSE;
     struct room old;
     struct tstroom new;
     int total;
     int i;

     oldfile=dfaOpen(MAPFILE,sizeof(struct room),NULL);
     if (oldfile == NULL) {
          fprintf(stderr,"Error opening %s\n",MAPFILE);
     }
     newfile=dfaOpen("newmp001.dat",sizeof(struct tstroom),NULL);
     if (oldfile == NULL) {
          fprintf(stderr,"Error opening %s\n","newmp001.dat");
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          if (recno > total) {
               recno=total;
          }
          if (dfaQueryLO(0)) {
               for (i=0 ; i < recno ; i++) {
                    dfaQueryNX();
               }
               dfaAbsRec(&old,0);
               dfaSetBlk(newfile);
               if (newfile == NULL) {
                    fprintf(stderr,"Error\n");
                    exit(0);
               }
               else if (dfaQueryLO(0)) {
                    for (i=0 ; i < recno ; i++) {
                         dfaQueryNX();
                    }
                    dfaAbsRec(&new,0);
               }
          }
          if (old.mapnum == new.mapnum) {
               same=TRUE;
          }
          if (old.roomnum != new.roomnum) {
               same=FALSE;
          }
          else if (strcmp(old.name,new.name) != 0) {
               same=FALSE;
          }
          else if (strcmp(old.mapfile,old.mapfile) != 0) {
               same=FALSE;
          }
          else if (old.type != new.type) {
               same=FALSE;
          }
     }
     dfaClose(oldfile);
     dfaClose(newfile);
     return(same);
}

/* Compare an active monster record before and after conversion. */
int
check_actmon(int recno)            /* compare a converted active monster    */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     int same=FALSE;
     struct oldactmon old;
     struct actmon new;
     int total;
     int i;

     oldfile=dfaOpen(ACTFILE,sizeof(struct oldactmon),NULL);
     if (oldfile != NULL) {
          fprintf(stderr,"%s is opened\n",ACTFILE);
     }
     newfile=dfaOpen("newacms.dat",sizeof(struct actmon),NULL);
     if (newfile != NULL) {
          fprintf(stderr,"%s is opened\n","newacms.dat");
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          fprintf(stderr,"Querying the database\nTotal records = %d\n%d %d\n",
                  total,sizeof(struct oldactmon),sizeof(struct actmon));
          if (dfaQueryLO(0)) {
               for (i=0 ; i < recno ; i++) {
                    dfaQueryNX();
               }
               dfaAbsRec(&old,0);
               dfaSetBlk(newfile);
               if (newfile == NULL) {
                    fprintf(stderr,"Error\n");
                    exit(0);
               }
               else if (dfaQueryLO(0)) {
                    for (i=0 ; i < recno ; i++) {
                         dfaQueryNX();
                    }
                    dfaAbsRec(&new,0);
               }
          }
          fprintf(stderr,"mon number %lu should be %lu\n",new.number,old.number);
          fprintf(stderr,"mon name %s should be %s\n",new.name,old.name);
          fprintf(stderr,"mon gold %lu should be %lu\n",new.cash[2],old.cash[2]);
          fprintf(stderr,"mon exp_per_level %lu = %d\n",new.exp,old.exp);
          getch();
          if (old.number == new.number) {
               fprintf(stderr,"Good mon number %lu should be %lu\n",new.number,old.number);
               getch();
               same=TRUE;
          }
          if (strcmp(old.name,new.name) != 0) {
               fprintf(stderr,"Bad mon name %s should be %s\n",new.name,old.name);
               getch();
               same=FALSE;
          }
          else if (old.cash[2] != new.cash[2]) {
               fprintf(stderr,"Bad mon gold %lu should be %lu\n",new.cash[2],old.cash[2]);
               getch();
               same=FALSE;
          }
          else if (old.exp != new.exp) {
               fprintf(stderr,"Bad mon exp_per_level %lu = %d\n",new.exp,old.exp);
               getch();
               same=FALSE;
          }
     }
     return(same);
}

/* Compare a converted item record with the old record. */
int
check_item(int recno)              /* compare a converted item              */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct olditem old;
     struct item new;
     int same=FALSE;
     int i;

     oldfile=dfaOpen(ITEMFILE,sizeof(struct olditem),NULL);
     if (oldfile != NULL) {
          fprintf(stderr,"%s is opended\n",ITEMFILE);
          getch();
     }
     newfile=dfaOpen("newitem.dat",sizeof(struct item),NULL);
     if (newfile != NULL) {
          fprintf(stderr,"newitem2.dat is opended\n");
          getch();
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          if (dfaQueryLO(0)) {
               for (i=0 ; i < recno ; i++) {
                    dfaQueryNX();
               }
               dfaAbsRec(&old,0);
               dfaSetBlk(newfile);
               if (newfile == NULL) {
                    fprintf(stderr,"Error\n");
                    exit(0);
               }
               else if (dfaQueryLO(0)) {
                    for (i=0 ; i < recno ; i++) {
                         dfaQueryNX();
                    }
                    dfaAbsRec(&new,0);
               }
          }
          if (strcmp(old.name,new.name) == 0) {
               same=TRUE;
          }
          if (old.number != new.number) {
               fprintf(stderr,"%d - %d item number\n",new.number,old.number);
               if (i%100 == 0) {
                    getch();
               }
               same=FALSE;
          }
          else if (strcmp(old.desc[0],new.desc[0]) != 0) {
               fprintf(stderr,"%s - %s item desc one\n",new.desc[0],old.desc[0]);
               if (i%100 == 0) {
                    getch();
               }
               same=FALSE;
          }
          else if (strcmp(old.desc[1],new.desc[1]) != 0) {
               fprintf(stderr,"%s - %s item desc two\n",new.desc[1],old.desc[1]);
               if (i%100 == 0) {
                    getch();
               }
               same=FALSE;
          }
          else if (strcmp(old.hiddesc[0],new.hiddesc[0]) != 0) {
               fprintf(stderr,"%s - %s item hidden\n",new.hiddesc[0],old.hiddesc[0]);
               if (i%100 == 0) {
                    getch();
               }
               same=FALSE;
          }
     }
     return(same);
}

/* Compare the cave bear record before and after conversion. */
int
check_monster(int total)           /* compare the converted cave bear       */
{
     struct oldmonster old;
     struct monster new;
     DFAFILE *oldfile;
     DFAFILE *newfile;
     int same=FALSE;
     int count;

     oldfile=dfaOpen(KNMFILE,sizeof(struct oldmonster),NULL);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newknms.dat",sizeof(struct monster),NULL);
     if (newfile != NULL) {
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
     }
     else {
          count=dfaCountRec();
          if (total > count) {
          }
          fprintf(stderr,"Querying the database\nTotal records = %d\n",count);
          if (dfaQueryLO(0)) {
               dfaAbsRec(&old,0);
               while (strcmp(old.name,"cave bear") != 0) {
                    dfaQueryNX();
                    dfaAbsRec(&old,0);
               }
               dfaSetBlk(newfile);
               if (newfile == NULL) {
                    fprintf(stderr,"Error\n");
               }
               if (dfaQueryLO(0)) {
                    dfaAbsRec(&new,0);
                    while (strcmp(new.name,"cave bear") != 0) {
                         dfaQueryNX();
                         dfaAbsRec(&new,0);
                    }
               }
               if (old.number == new.number) {
                    same=TRUE;
               }
               if (strcmp(old.name,new.name) != 0) {
                    same=FALSE;
                    fprintf(stderr,"Bad mon name knms %s - %s\n",new.name,old.name);
                    getch();
               }
               else if (old.dirty != new.dirty) {
                    same=FALSE;
                    fprintf(stderr,"Bad mon modified knms %c - %c\n",new.dirty,old.dirty);
                    getch();
               }
               else if (old.maxalive != new.maxalive) {
                    same=FALSE;
                    fprintf(stderr,"Bad mon max_in_game knms %d - %d\n",new.maxalive,
                            old.maxalive);
                    getch();
               }
               else if (old.exp != old.exp) {
                    same=FALSE;
                    fprintf(stderr,"Bad mon exp knms %lu - %d\n",new.exp,new.exp);
                    getch();
               }
          }
     }
     dfaClose(oldfile);
     dfaClose(newfile);
     return(same);
}

/* Compare a converted character with the legacy record. */
int
check_player(int recno)            /* compare a converted character         */
{
     DFAFILE *newfile;
     DFAFILE *oldfile;
     struct oldplayer old;
     struct player new;
     int same=FALSE;
     int i;

     fprintf(stderr,"Entered testing\n");
     oldfile=dfaOpen(USERFILE,sizeof(struct oldplayer),NULL);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newuser.dat",sizeof(struct player),NULL);
     if (newfile != NULL) {
     }
     dfaSetBlk(newfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error");
          same=FALSE;
     }
     else {
          if (dfaQueryLO(0)) {
               for (i=0 ; i < recno ; i++) {
                    dfaQueryNX();
               }
               dfaAbsRec(&new,0);
               dfaSetBlk(oldfile);
               if (dfaQueryLO(0)) {
                    for (i=0 ; i < recno ; i++) {
                         dfaQueryNX();
                    }
                    dfaAbsRec(&old,0);
               }
               if (strcmp(old.userid,new.userid) == 0) {
                    same=TRUE;
               }
               if (strcmp(old.firstname,new.firstname) != 0) {
                    fprintf(stderr,"%s - %s user name\n",old.firstname,new.firstname);
                    same=FALSE;
               }
               else if (strcmp(old.lastname,new.lastname) != 0) {
                    fprintf(stderr,"%s - %s user name\n",old.lastname,new.lastname);
                    same=FALSE;
               }
               else if (old.expbil != new.expbil) {
                    fprintf(stderr,"%lu - %lu user name\n",old.expbil,new.expbil);
                    same=FALSE;
               }
               else if (old.exprem != new.exprem) {
                    fprintf(stderr,"%lu - %lu user name\n",old.exprem,new.exprem);
                    same=FALSE;
               }
               else if (old.level != new.level) {
                    fprintf(stderr,"%d - %d user name\n",old.level,new.level);
                    same=FALSE;
               }
          }
     }
     dfaClose(oldfile);
     dfaClose(newfile);
     return(same);
}

/* Dispatch the requested MajorMUD database conversion or inspection. */
void
main(int argc,char *argv[])
{
     fprintf(stderr,"Major Mud Conversion\n");
     fprintf(stderr,"Version:\t%s %s\n\n ",PROGNAME,VERSION);
     if (argc > 1 && argv[1][0] == '-') {
          switch (argv[1][1]) {
          case 'r':
               fprintf(stderr,"This program converts the room dat to fix the NT regen\n");
               fprintf(stderr,"problem with monsters.\n\n");
               convert_map();
               break;
          case 'e':
               fprintf(stderr,"This program converts rooms to fix the regen problem"
                              " with monsters.\n\n");
               compare_map();
               break;
          }
     }
     else {
          fprintf(stderr,"Error in program usage.  Email Metro for help.\n");
     }
}

/* Print old and new record sizes for the conversion tools. */
void
show_sizes(void)                   /* record sizes                          */
{
     fprintf(stderr,"User: %d\n",sizeof(struct player));
     fprintf(stderr,"Room: %d\n",sizeof(struct room));
     fprintf(stderr,"Known: %d\n",sizeof(struct monster));
     fprintf(stderr,"Active: %d\n",sizeof(struct actmon));
     fprintf(stderr,"Spell: %d\n",sizeof(struct spell));
     fprintf(stderr,"Item: %d\n",sizeof(struct item));
     fprintf(stderr,"Item Owner: %d\n",sizeof(struct itemown));
     fprintf(stderr,"Update: %d\n",sizeof(struct updrec));
}

/* Write the item catalog to a text file. */
void
list_items(void)                   /* write the items to a text file        */
{
     DFAFILE *file;
     int total;
     FILE *fp;
     int i;
     struct item *rec;

     rec=(struct item *)galmalloc(sizeof(struct item));
     file=dfaOpen("WCCITEMS.dat",sizeof(struct item),NULL);
     if ((fp=fopen("itemacc.txt","w")) == NULL) {
          fprintf(stderr,"Can't open output file.");
     }
     dfaSetBlk(file);
     if (file == NULL) {
          fprintf(stderr,"Error\n");
     }
     else {
          total=dfaCountRec();
          total=total;
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(rec,0);
                    fprintf(fp,"%s\t%d\t%d\n",rec->name,rec->number,rec->accuracy);
                    dfaQueryNX();
               }
          }
     }
     galfree(file);
     dfaClose(file);
}

/* Recalculate and split the experience fields of the character records. */
void
restructure_exp(void)              /* split up experience of all characters */
{
     DFAFILE *file;
     struct player *rec;
     int total;
     int ticks;
     int i;
     unsigned long billion=ONEBILLION;

     fprintf(stderr,"Majormud User experience Restructuring Program\n\n");
     fprintf(stderr,"This program will force a restructuring of experience on the user"
                    " file,\n");
     fprintf(stderr,"in the event that something has happened to cause this process to"
                    " fail in\n");
     fprintf(stderr,"the game.\n\n");
     fprintf(stderr,"0%       100%\n");
     ticks=1;
     rec=(struct player *)galmalloc(sizeof(struct player));
     file=dfaOpen(USERFILE,sizeof(struct player),NULL);
     dfaSetBlk(file);
     total=dfaCountRec();
     if (dfaQueryLO(0)) {
          for (i=0 ; i < total ; i++) {
               dfaAbsRec(rec,0);
               rec->exprem=rec->exp;
               while (rec->exprem >= billion) {
                    rec->expbil++;
                    rec->exprem-=billion;
               }
               rec->flags|=0x2000;
               dfaUpdateDup(rec);
               if (i > total/10*ticks) {
                    ticks++;
                    fprintf(stderr,"\xb2");
               }
               dfaQueryNX();
               dfaSetBlk(file);
          }
     }
}

/* Apply gang-house room updates from the test database. */
void
update_rooms(void)                 /* gang houses from the test version     */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct tstroom *old;
     struct room *new;
     int total;
     int i;
     char cmd[100];
     int j;

     new=(struct room *)galmalloc(sizeof(struct room));
     old=(struct tstroom *)galmalloc(sizeof(struct tstroom));
     system(cmd);
     oldfile=dfaOpen(MAPFILE,sizeof(struct tstroom),NULL);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newmp001.dat",sizeof(struct room),NULL);
     if (newfile != NULL) {
     }
     dfaSetBlk(newfile);
     if (newfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaSetBlk(newfile);
                    dfaAbsRec(new,0);
                    dfaSetBlk(oldfile);
                    dfaAbsRec(old,0);
                    if (new->flags&RF_GANGHOUSE && new->mapnum == old->mapnum
                     && new->roomnum == old->roomnum) {
                         new->mapnum=old->mapnum;
                         new->roomnum=old->roomnum;
                         sprintf(new->name,"%s",old->name);
                         zero_fill(new->name,sizeof(new->name));
                         sprintf(new->desc[0],"%s",old->desc[0]);
                         zero_fill(new->desc[0],sizeof(new->desc[0]));
                         sprintf(new->desc[1],"%s",old->desc[1]);
                         zero_fill(new->desc[1],sizeof(new->desc[1]));
                         sprintf(new->desc[2],"%s",old->desc[2]);
                         zero_fill(new->desc[2],sizeof(new->desc[2]));
                         sprintf(new->desc[3],"%s",old->desc[3]);
                         zero_fill(new->desc[3],sizeof(new->desc[3]));
                         sprintf(new->desc[4],"%s",old->desc[4]);
                         zero_fill(new->desc[4],sizeof(new->desc[4]));
                         sprintf(new->desc[5],"%s",old->desc[5]);
                         zero_fill(new->desc[5],sizeof(new->desc[5]));
                         sprintf(new->desc[6],"%s",old->desc[6]);
                         zero_fill(new->desc[6],sizeof(new->desc[6]));
                         sprintf(new->mapfile,"%s",old->mapfile);
                         zero_fill(new->mapfile,sizeof(new->mapfile));
                         for (j=0 ; j < NDIRS ; j++) {
                              new->exits[j]=old->exits[j];
                              new->exittypes[j]=old->exittypes[j];
                              new->exitpar1s[j]=old->exitpar1s[j];
                              new->exitpar2s[j]=old->exitpar2s[j];
                              new->exitpar3s[j]=old->exitpar3s[j];
                              new->exitpar4s[j]=old->exitpar4s[j];
                         }
                         for (j=0 ; j < NROOMMONS ; j++) {
                              new->monsters[j]=old->monsters[j];
                         }
                         new->type=old->type;
                         new->shopnum=old->shopnum;
                         sprintf(new->owner,"%s",old->owner);
                         zero_fill(new->owner,sizeof(new->owner));
                         new->minlevel=old->minlevel;
                         new->maxlevel=old->maxlevel;
                         new->genmonster=old->genmonster;
                         new->light=old->light;
                         new->ganghouse=old->ganghouse;
                         for (j=0 ; j < NROOMITEMS ; j++) {
                              new->items[j]=old->items[j];
                              new->itemuses[j]=old->itemuses[j];
                              new->itemcounts[j]=old->itemcounts[j];
                         }
                         for (j=0 ; j < NHIDITEMS ; j++) {
                              new->hiditems[j]=old->hiditems[j];
                              new->hiduses[j]=old->hiduses[j];
                              new->hidcounts[j]=old->hidcounts[j];
                         }
                         new->runic=old->runic;
                         new->platinum=old->platinum;
                         new->gold=old->gold;
                         new->silver=old->silver;
                         new->copper=old->copper;
                         new->hidrunic=old->hidrunic;
                         new->hidplatinum=old->hidplatinum;
                         new->hidgold=old->hidgold;
                         new->hidsilver=old->hidsilver;
                         new->hidcopper=old->hidcopper;
                         new->maxmonsters=old->maxmonsters;
                         new->sparegen=old->sparegen;
                         new->mongroup=old->mongroup;
                         new->lastkill=old->lastkill;
                         new->flags=old->flags;
                         new->foundmask=old->foundmask;
                         new->deathroom=old->deathroom;
                         new->huproom=old->huproom;
                         new->cmdtext=old->cmdtext;
                         new->searchers=old->searchers;
                         new->nummonsters=old->nummonsters;
                         new->sparetext=old->sparetext;
                         new->regendelay=old->regendelay;
                         new->areamax=old->areamax;
                         new->areacount=old->areacount;
                         new->ctlroom=old->ctlroom;
                         new->specmon=old->specmon;
                         for (j=0 ; j < NPLACED ; j++) {
                              new->placed[j]=old->placed[j];
                         }
                         new->protmsg=old->protmsg;
                         new->changed=old->changed;
                         new->picktrap=old->picktrap;
                         new->sparechar1=10;
                         new->roomspell=old->roomspell;
                         sprintf(new->spareblk,"%s",old->spareblk);
                         zero_fill(new->spareblk,sizeof(new->spareblk));
                         new->sparechar2=0;
                         dfaSetBlk(newfile);
                         if (newfile == NULL) {
                              fprintf(stderr,"Error\n");
                              exit(0);
                         }
                         else if (!dfaUpdateDup(new)) {
                              fprintf(stderr,"Error inserting room %lu\n",new->mapnum);
                         }
                         fprintf(stderr,".");
                    }
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
                    dfaSetBlk(newfile);
                    dfaQueryNX();
               }
          }
     }
     galfree(old);
     galfree(new);
     dfaClose(oldfile);
     dfaClose(newfile);
     fprintf(stderr,"\n");
}

/* Print the characters in the converted database. */
void
show_new_players(void)             /* show the converted characters         */
{
     DFAFILE *file;
     struct player *rec;
     int i;
     int total;

     rec=(struct player *)galmalloc(sizeof(struct textblk));
     file=dfaOpen("newuser.dat",sizeof(struct player),NULL);
     dfaSetBlk(file);
     total=dfaCountRec();
     if (dfaQueryLO(0)) {
          for (i=0 ; i < total ; i++) {
               system("cls");
               dfaAbsRec(rec,0);
               printf("User ID: %-30s\tName: %s %s\n",rec->userid,rec->firstname,
                      rec->lastname);
               printf("Exp: %10u\tTitle: %s\n",rec->exp,rec->title);
               printf("Race:  %u\tClass:  %u\t%ulevel",rec->race,rec->class,rec->level);
               getch();
               dfaQueryNX();
          }
     }
}

/* Print the character records from the edited database. */
void
show_edited_players(void)          /* show the edited characters            */
{
     DFAFILE *file;
     struct player *rec;
     int i;
     int total;

     rec=(struct player *)galmalloc(sizeof(struct textblk));
     file=dfaOpen("EDuser.dat",sizeof(struct player),NULL);
     dfaSetBlk(file);
     total=dfaCountRec();
     if (dfaQueryLO(0)) {
          for (i=0 ; i < total ; i++) {
               system("cls");
               dfaAbsRec(rec,0);
               printf("User ID: %-30s\tName: %s %s\n",rec->userid,rec->firstname,
                      rec->lastname);
               printf("Exp: %10u\tTitle: %s\n",rec->exp,rec->title);
               printf("Race:  %u\tClass:  %u\t%ulevel",rec->race,rec->class,rec->level);
               getch();
               dfaQueryNX();
          }
     }
}

/* Scan the text database for duplicate blocks. */
void
check_textblks(void)               /* look for duplicate text blocks        */
{
     DFAFILE *file;
     struct textblk *rec;
     int total;
     long last;
     long lastpart;
     int i;

     rec=(struct textblk *)galmalloc(sizeof(struct textblk));
     file=dfaOpen("wcctext.dat",sizeof(struct textblk),NULL);
     if (file != NULL) {
     }
     dfaSetBlk(file);
     if (file == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          fprintf(stderr,"Querying the database\nTotal records = %d\n",total);
          last=-1L;
          lastpart=-1L;
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(rec,0);
                    if (last == rec->number) {
                         fprintf(stderr,"Number:  %lu\n",rec->number);
                         fprintf(stderr,"Section: %d\n",rec->part);
                         fprintf(stderr,"Extra:   %lu\n\n",rec->link);
                         fprintf(stderr,"Previous: %lu %lu\n\n",last,lastpart);
                         getch();
                    }
                    last=rec->number;
                    lastpart=rec->part;
                    dfaQueryNX();
               }
          }
     }
     galfree(rec);
}

/* Print the monsters associated with one room. */
void
show_room(void)                    /* show the monsters of one room         */
{
     DFAFILE *file;
     struct room *rec;
     int total;
     int i;
     int j;

     rec=(struct room *)galmalloc(sizeof(struct room));
     file=dfaOpen("newmp001.dat",sizeof(struct room),NULL);
     dfaSetBlk(file);
     if (file == NULL) {
          fprintf(stderr,"Error\n");
     }
     else {
          total=dfaCountRec();
          fprintf(stderr,"Querying the database\n");
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(rec,0);
                    if (rec->mapnum == 1 && rec->roomnum == 525) {
                         fprintf(stderr,"%s",rec->name);
                         for (j=0 ; j < NROOMMONS ; j++) {
                              fprintf(stderr,"%i\n",rec->monsters[j]);
                              getch();
                         }
                    }
                    dfaQueryNX();
               }
          }
          dfaClose(file);
     }
}

/* Print the record of one known monster. */
void
show_monster(void)                 /* show one known monster                */
{
     DFAFILE *file;
     struct monster *rec;
     int total;
     int i;

     rec=(struct monster *)galmalloc(sizeof(struct monster));
     file=dfaOpen("wccknmsr.dat",sizeof(struct monster),NULL);
     if (file != NULL) {
          fprintf(stderr,"%s is opened\n","newknms.dat");
     }
     dfaSetBlk(file);
     if (file == NULL) {
          fprintf(stderr,"Error\n");
     }
     else {
          total=dfaCountRec();
          fprintf(stderr,"Count: %i\n",total);
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(rec,0);
                    if (rec->number == 921) {
                         fprintf(stderr,"Number: %lu Name: %s\n\n",rec->number,rec->name);
                         fprintf(stderr,"Desc: %s",rec->desc[0]);
                         fprintf(stderr,"Desc: %s",rec->desc[1]);
                         fprintf(stderr,"Desc: %s",rec->desc[2]);
                         fprintf(stderr,"Desc: %s",rec->desc[3]);
                    }
                    dfaQueryNX();
               }
          }
          dfaClose(file);
     }
}

/* Count the limited items held by the characters. */
void
count_limited_items(void)          /* limited items the characters have     */
{
     DFAFILE *itmfile;
     DFAFILE *usrfile;
     struct item *rec;
     int total;
     int i;
     int count=0;
     int j;
     int k;
     struct player user;
     long limited[NLIMITED];
     char buf[200];

     rec=(struct item *)galmalloc(sizeof(struct item));
     itmfile=dfaOpen("WCCITEMS.dat",sizeof(struct item),NULL);
     dfaSetBlk(itmfile);
     if (itmfile == NULL) {
          fprintf(stderr,"Error\n");
     }
     else {
          total=dfaCountRec();
          total=total;
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(rec,0);
                    if (rec->limit != 0) {
                         limited[count]=rec->number;
                         count++;
                    }
                    dfaQueryNX();
               }
               fprintf(stderr,"Item total: %i\n\n",count);
          }
     }
     galfree(itmfile);
     dfaClose(itmfile);
     count=0;
     usrfile=dfaOpen("wccusers.dat",sizeof(struct player),NULL);
     dfaSetBlk(usrfile);
     total=dfaCountRec();
     if (dfaQueryLO(0)) {
          for (i=0 ; i < total ; i++) {
               dfaAbsRec(&user,0);
               for (j=0 ; j < NINVITEMS ; j++) {
                    sprintf(buf,"Total: %i",count);
                    prat(20,5,buf);
                    sprintf(buf,"Inv Num: %lu",user.items[j]);
                    prat(20,6,buf);
                    if (user.items[j] != 0L) {
                         for (k=0 ; k < NLIMITED ; k++) {
                              if (limited[k] == user.items[j]) {
                                   count++;
                              }
                         }
                    }
               }
               for (j=0 ; j < NKEYS ; j++) {
                    sprintf(buf,"Total: %i",count);
                    prat(20,5,buf);
                    sprintf(buf,"Inv Num: %lu",user.keys[j]);
                    prat(20,6,buf);
                    if (user.keys[j] != 0L) {
                         for (k=0 ; k < NLIMITED ; k++) {
                              if (limited[k] == user.keys[j]) {
                                   count++;
                              }
                         }
                    }
               }
          }
     }
     fprintf(stderr,"\n\nUser total: %i",count);
     dfaClose(usrfile);
}

/* Convert the records in WCCTEXT.DAT to the new text format. */
void
convert_textblks(void)             /* WCCTEXT.DAT                           */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct oldtextblk *old;
     struct textblk *new;
     int ticks=1;
     int total;
     char cmd[100];
     char msg[50];
     int i;

     new=(struct textblk *)galmalloc(sizeof(struct textblk));
     old=(struct oldtextblk *)galmalloc(sizeof(struct oldtextblk));
     sprintf(cmd,"copy %s %s","newtext.vir","newtext.dat");
     system(cmd);
     oldfile=dfaOpen("wcctext.dat",sizeof(struct oldtextblk),NULL);
     newfile=dfaOpen("newtext.dat",sizeof(struct textblk),NULL);
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          fprintf(stderr,"Querying the database\nTotal records = %d\n",total);
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(old,0);
                    new->number=old->number;
                    zero_fill(new->keyrest,sizeof(new->keyrest));
                    new->part=old->part;
                    sprintf(new->text,"%s",old->text);
                    zero_fill(new->text,sizeof(new->text));
                    new->link=old->link;
                    dfaSetBlk(newfile);
                    if (newfile == NULL) {
                         fprintf(stderr,"Error\n");
                         exit(0);
                    }
                    else if (!dfaInsertDup(new)) {
                         fprintf(stderr,"Error inserting text %lu\n",new->number);
                    }
                    sprintf(msg,"Text %i of %i",i+1,total);
                    if (i > total/10*ticks) {
                         ticks++;
                         fprintf(stderr,"\xae");
                    }
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
               }
          }
     }
     galfree(old);
     galfree(new);
}

/* Convert the room records from WCCMP001.DAT. */
void
convert_rooms(void)                /* WCCMP001.DAT                          */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct oldroom *old;
     struct room *new;
     int total;
     int i;
     int ticks;
     char cmd[100];
     int j;

     new=(struct room *)galmalloc(sizeof(struct room));
     old=(struct oldroom *)galmalloc(sizeof(struct oldroom));
     sprintf(cmd,"copy %s %s","newmp001.vir","newmp001.dat");
     system(cmd);
     oldfile=dfaOpen(MAPFILE,sizeof(struct oldroom),NULL);
     if (oldfile != NULL) {
     }
     fprintf(stderr,"\n\n0                   100%\n");
     newfile=dfaOpen("newmp001.dat",sizeof(struct room),NULL);
     if (newfile != NULL) {
     }
     ticks=0;
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(old,0);
                    new->mapnum=old->mapnum;
                    new->roomnum=old->roomnum;
                    sprintf(new->name,"%s",old->name);
                    zero_fill(new->name,sizeof(new->name));
                    sprintf(new->desc[0],"%s",old->desc[0]);
                    zero_fill(new->desc[0],sizeof(new->desc[0]));
                    sprintf(new->desc[1],"%s",old->desc[1]);
                    zero_fill(new->desc[1],sizeof(new->desc[1]));
                    sprintf(new->desc[2],"%s",old->desc[2]);
                    zero_fill(new->desc[2],sizeof(new->desc[2]));
                    sprintf(new->desc[3],"%s",old->desc[3]);
                    zero_fill(new->desc[3],sizeof(new->desc[3]));
                    sprintf(new->desc[4],"%s",old->desc[4]);
                    zero_fill(new->desc[4],sizeof(new->desc[4]));
                    sprintf(new->desc[5],"%s",old->desc[5]);
                    zero_fill(new->desc[5],sizeof(new->desc[5]));
                    sprintf(new->desc[6],"%s",old->desc[6]);
                    zero_fill(new->desc[6],sizeof(new->desc[6]));
                    sprintf(new->mapfile,"%s",old->mapfile);
                    zero_fill(new->mapfile,sizeof(new->mapfile));
                    for (j=0 ; j < NDIRS ; j++) {
                         new->exits[j]=old->exits[j];
                         new->exittypes[j]=old->exittypes[j];
                         new->exitpar1s[j]=old->exitpar1s[j];
                         new->exitpar2s[j]=old->exitpar2s[j];
                         new->exitpar3s[j]=old->exitpar3s[j];
                         new->exitpar4s[j]=old->exitpar4s[j];
                    }
                    for (j=0 ; j < NROOMMONS ; j++) {
                         new->monsters[j]=0;
                    }
                    new->type=old->type;
                    new->shopnum=old->shopnum;
                    sprintf(new->owner,"%s",old->owner);
                    zero_fill(new->owner,sizeof(new->owner));
                    new->minlevel=old->minlevel;
                    new->maxlevel=old->maxlevel;
                    new->genmonster=old->genmonster;
                    new->light=old->light;
                    new->ganghouse=old->ganghouse;
                    for (j=0 ; j < NROOMITEMS ; j++) {
                         new->items[j]=old->items[j];
                         new->itemuses[j]=old->itemuses[j];
                         new->itemcounts[j]=old->itemcounts[j];
                    }
                    for (j=0 ; j < NHIDITEMS ; j++) {
                         new->hiditems[j]=old->hiditems[j];
                         new->hiduses[j]=old->hiduses[j];
                         new->hidcounts[j]=old->hidcounts[j];
                    }
                    new->runic=old->runic;
                    new->platinum=old->platinum;
                    new->gold=old->gold;
                    new->silver=old->silver;
                    new->copper=old->copper;
                    new->hidrunic=old->hidrunic;
                    new->hidplatinum=old->hidplatinum;
                    new->hidgold=old->hidgold;
                    new->hidsilver=old->hidsilver;
                    new->hidcopper=old->hidcopper;
                    new->maxmonsters=old->maxmonsters;
                    new->sparegen=old->sparegen;
                    new->mongroup=old->mongroup;
                    new->lastkill=old->lastkill;
                    new->flags=old->flags;
                    new->foundmask=old->foundmask;
                    new->deathroom=old->deathroom;
                    new->huproom=old->huproom;
                    new->cmdtext=old->cmdtext;
                    new->searchers=old->searchers;
                    new->nummonsters=old->nummonsters;
                    new->sparetext=old->sparetext;
                    new->regendelay=old->regendelay;
                    new->areamax=old->areamax;
                    new->areacount=old->areacount;
                    new->ctlroom=old->ctlroom;
                    new->specmon=old->specmon;
                    for (j=0 ; j < NPLACED ; j++) {
                         new->placed[j]=old->placed[j];
                    }
                    new->protmsg=old->protmsg;
                    new->changed=old->changed;
                    new->picktrap=old->picktrap;
                    new->sparechar1=10;
                    new->roomspell=old->roomspell;
                    sprintf(new->spareblk,"%s","\n");
                    zero_fill(new->spareblk,sizeof(new->spareblk));
                    new->sparechar2=0;
                    dfaSetBlk(newfile);
                    if (newfile == NULL) {
                         fprintf(stderr,"Error\n");
                         exit(0);
                    }
                    else if (!dfaInsertDup(new)) {
                         fprintf(stderr,"Error inserting room %lu\n",new->mapnum);
                    }
                    if (i > total/20*ticks) {
                         ticks++;
                         fprintf(stderr,"\xb2");
                    }
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
               }
          }
     }
     galfree(old);
     galfree(new);
     dfaClose(oldfile);
     dfaClose(newfile);
     fprintf(stderr,"\n");
}

/* Leave the active-monster database outside the conversion. */
void
convert_actmons(void)              /* WCCACMSR.DAT is not converted         */
{
}

/* Convert the item definitions from WCCITEMS.DAT. */
void
convert_items(void)                /* WCCITEMS.DAT                          */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct olditem *old;
     struct item *new;
     int total;
     int i;
     char cmd[100];
     char msg[50];
     int j;

     new=(struct item *)galmalloc(sizeof(struct item));
     old=(struct olditem *)galmalloc(sizeof(struct olditem));
     sprintf(cmd,"copy %s %s","newitem.vir","newitem.dat");
     system(cmd);
     oldfile=dfaOpen("wccitems.dat",sizeof(struct olditem),NULL);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newitem.dat",sizeof(struct item),NULL);
     if (newfile != NULL) {
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
     }
     else {
          total=dfaCountRec();
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(old,0);
                    new->number=old->number;
                    sprintf(new->name,"%s",old->name);
                    zero_fill(new->name,sizeof(new->name));
                    sprintf(new->desc[0],"%s",old->desc[0]);
                    zero_fill(new->desc[0],sizeof(new->desc[0]));
                    sprintf(new->desc[1],"%s",old->desc[1]);
                    zero_fill(new->desc[1],sizeof(new->desc[1]));
                    sprintf(new->desc[2],"%s",old->desc[2]);
                    zero_fill(new->desc[2],sizeof(new->desc[2]));
                    sprintf(new->desc[3],"%s",old->desc[3]);
                    zero_fill(new->desc[3],sizeof(new->desc[3]));
                    sprintf(new->desc[4],"%s",old->desc[4]);
                    zero_fill(new->desc[4],sizeof(new->desc[4]));
                    sprintf(new->desc[5],"%s",old->desc[5]);
                    zero_fill(new->desc[5],sizeof(new->desc[5]));
                    sprintf(new->hiddesc[0],"%s",old->hiddesc[0]);
                    zero_fill(new->hiddesc[0],sizeof(new->hiddesc[0]));
                    sprintf(new->hiddesc[1],"%s",old->hiddesc[1]);
                    zero_fill(new->desc[1],sizeof(new->desc[1]));
                    sprintf(new->hiddesc[2],"%s",old->hiddesc[2]);
                    zero_fill(new->hiddesc[2],sizeof(new->hiddesc[2]));
                    new->level=old->level;
                    new->limit=old->limit;
                    new->active=old->active;
                    new->weight=old->weight;
                    new->type=old->type;
                    for (j=0 ; j < OLDINVABIL ; j++) {
                         new->abilities[j]=old->abilities[j];
                         new->abilvals[j]=old->abilvals[j];
                    }
                    for (j=OLDINVABIL ; j < NITEMABILS ; j++) {
                         new->abilities[j]=0;
                         new->abilvals[j]=0;
                    }
                    new->charges=old->charges;
                    new->energy=old->energy;
                    new->cost=old->cost;
                    new->currency=old->currency;
                    new->retain=old->retain;
                    new->robable=old->robable;
                    new->destroy=old->destroy;
                    for (j=0 ; j < 10 ; j++) {
                         new->classes[j]=old->classes[j];
                    }
                    new->spareattr1=old->spareattr1;
                    new->spareattr2=old->spareattr2;
                    new->spareattr3=old->spareattr3;
                    new->mindmg=old->mindmg;
                    new->maxdmg=old->maxdmg;
                    new->ac=old->ac;
                    for (j=0 ; j < 10 ; j++) {
                         new->races[j]=old->races[j];
                    }
                    for (j=0 ; j < 10 ; j++) {
                         new->negates[j]=old->negates[j];
                    }
                    new->wpntype=old->wpntype;
                    new->armtype=old->armtype;
                    new->worn=old->worn;
                    new->accuracy=old->accuracy;
                    new->dr=old->dr;
                    new->gettable=old->gettable;
                    new->strreq=old->strreq;
                    new->sparelong1=old->sparelong1;
                    new->sparelong2=old->sparelong2;
                    new->spareattr4=old->spareattr4;
                    new->cash[0]=old->cash[0];
                    new->cash[1]=old->cash[1];
                    new->cash[2]=old->cash[2];
                    new->cash[3]=old->cash[3];
                    new->cash[4]=old->cash[4];
                    for (j=0 ; j < 4 ; j++) {
                         new->spareitems[j]=old->spareitems[j];
                         new->spareuses[j]=old->spareuses[j];
                    }
                    new->spareattr5=old->spareattr5;
                    new->speed=old->speed;
                    new->dirty=old->dirty;
                    new->hitmsg=old->hitmsg;
                    new->missmsg=old->missmsg;
                    new->textnum=old->textnum;
                    new->destroymsg=old->destroymsg;
                    new->sparemsg1=old->sparemsg1;
                    new->sparemsg2=old->sparemsg2;
                    new->sparemsg3=old->sparemsg3;
                    new->nodrop=old->nodrop;
                    sprintf(new->spareblk1,"%s",old->spareblk1);
                    zero_fill(new->spareblk1,sizeof(new->spareblk1));
                    dfaSetBlk(newfile);
                    if (!dfaInsertDup(new)) {
                         fprintf(stderr,"Error inserting %s\n",new->name);
                    }
                    dfaRstBlk();
                    sprintf(msg,"Item %i of %i",i+1,total);
                    prat(0,11,"%s",msg);
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
               }
          }
     }
     dfaClose(oldfile);
     dfaClose(newfile);
     fprintf(stderr,"\n");
}

/* Convert the known-monster records from WCCKNMSR.DAT. */
void
convert_monsters(void)             /* WCCKNMSR.DAT                          */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct oldmonster *old;
     struct monster *new;
     int total;
     int i;
     char cmd[100];
     char msg[50];
     int j;

     old=(struct oldmonster *)galmalloc(sizeof(struct oldmonster));
     new=(struct monster *)galmalloc(sizeof(struct monster));
     sprintf(cmd,"copy %s %s","newknms.vir","newknms.dat");
     system(cmd);
     oldfile=dfaOpen(KNMFILE,sizeof(struct oldmonster),NULL);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newknms.dat",sizeof(struct monster),NULL);
     if (newfile != NULL) {
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          fprintf(stderr,"Querying the database\n Total records = %d\n",total);
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(old,0);
                    new->number=old->number;
                    sprintf(new->name,"%s",old->name);
                    zero_fill(new->name,sizeof(new->name));
                    new->montype=old->montype;
                    new->level=old->level;
                    new->genindex=old->genindex;
                    new->wornitem=old->wornitem;
                    new->weapon=old->weapon;
                    new->dr=old->dr;
                    new->ac=old->ac;
                    new->group=old->group;
                    new->followpct=old->followpct;
                    new->magicres=old->magicres;
                    new->bsdefense=old->bsdefense;
                    new->exp=old->exp;
                    new->maxhp=old->maxhp;
                    new->energy=old->energy;
                    new->hpregen=old->hpregen;
                    for (j=0 ; j < OLDMONABILS ; j++) {
                         new->abilities[j]=old->abilities[j];
                         new->abilvals[j]=old->abilvals[j];
                    }
                    for (j=OLDMONABILS ; j < NRECABILS ; j++) {
                         new->abilities[j]=0;
                         new->abilvals[j]=0;
                    }
                    new->maxalive=old->maxalive;
                    new->curalive=old->curalive;
                    new->grouprole=old->grouprole;
                    new->maxfollow=old->maxfollow;
                    new->undead=old->undead;
                    new->alignment=old->alignment;
                    new->sparekind=old->sparekind;
                    new->regenhrs=old->regenhrs;
                    new->killdate=old->killdate;
                    new->killtime=old->killtime;
                    new->arrivemsg=old->arrivemsg;
                    new->deathmsg=old->deathmsg;
                    for (j=0 ; j < OLDMONITEMS ; j++) {
                         new->items[j]=old->items[j];
                         new->itemuses[j]=old->itemuses[j];
                         new->itempcts[j]=old->itempcts[j];
                    }
                    for (j=OLDMONITEMS ; j < NMONITEMS ; j++) {
                         new->items[j]=0;
                         new->itemuses[j]=0;
                         new->itempcts[j]=0;
                    }
                    new->cash[0]=old->cash[0];
                    new->cash[1]=old->cash[1];
                    new->cash[2]=old->cash[2];
                    new->cash[3]=old->cash[3];
                    new->cash[4]=old->cash[4];
                    sprintf(new->desc[0],"%s",old->desc[0]);
                    zero_fill(new->desc[0],sizeof(new->desc[0]));
                    sprintf(new->desc[1],"%s",old->desc[1]);
                    zero_fill(new->desc[1],sizeof(new->desc[1]));
                    sprintf(new->desc[2],"%s",old->desc[2]);
                    zero_fill(new->desc[2],sizeof(new->desc[2]));
                    sprintf(new->desc[3],"%s",old->desc[3]);
                    zero_fill(new->desc[3],sizeof(new->desc[3]));
                    new->gender=old->gender;
                    new->talktext=old->talktext;
                    new->charmlvl=old->charmlvl;
                    new->namelist=old->namelist;
                    for (j=0 ; j < NMONATTACKS ; j++) {
                         new->atktypes[j]=old->atktypes[j];
                         new->atkaccs[j]=old->atkaccs[j];
                         new->atkpcts[j]=old->atkpcts[j];
                         new->atkmins[j]=old->atkmins[j];
                         new->atkmaxs[j]=old->atkmaxs[j];
                         new->hitmsgs[j]=old->hitmsgs[j];
                         new->defmsgs[j]=old->defmsgs[j];
                         new->missmsgs[j]=old->missmsgs[j];
                         new->atkenergies[j]=old->atkenergies[j];
                         new->hitspells[j]=old->hitspells[j];
                    }
                    new->randtext=old->randtext;
                    new->charmres=old->charmres;
                    new->spareattr=old->spareattr;
                    new->deathspell=old->deathspell;
                    new->spareeff1=old->spareeff1;
                    new->spareeff2=old->spareeff2;
                    new->spareeff3=old->spareeff3;
                    new->spareeff4=old->spareeff4;
                    new->dirty=old->dirty;
                    new->createspell=old->createspell;
                    for (j=0 ; j < NMONSPELLS ; j++) {
                         new->spells[j]=old->spells[j];
                         new->spellpcts[j]=old->spellpcts[j];
                         new->spelllvls[j]=old->spelllvls[j];
                    }
                    sprintf(new->spareblk,"%s",old->spareblk);
                    zero_fill(new->spareblk,sizeof(new->spareblk));
                    dfaSetBlk(newfile);
                    if (!dfaInsertDup(new)) {
                         fprintf(stderr,"error inserting monster %s\n",new->name);
                    }
                    sprintf(msg,"Monster %i of %i",i+1,total);
                    prat(0,11,"%s",msg);
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
               }
          }
     }
     galfree(old);
     galfree(new);
     dfaClose(oldfile);
     dfaClose(newfile);
     fprintf(stderr,"\n");
}

/* Convert all level-one monster records. */
void
convert_monsters_level_1(void)     /* the same, but all of level 1          */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct oldmonster *old;
     struct monster *new;
     int total;
     int i;
     char cmd[100];
     char msg[50];
     int j;

     old=(struct oldmonster *)galmalloc(sizeof(struct oldmonster));
     new=(struct monster *)galmalloc(sizeof(struct monster));
     sprintf(cmd,"copy %s %s","newknms.vir","newknms.dat");
     system(cmd);
     oldfile=dfaOpen(KNMFILE,sizeof(struct oldmonster),NULL);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newknms.dat",sizeof(struct monster),NULL);
     if (newfile != NULL) {
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error\n");
          exit(0);
     }
     else {
          total=dfaCountRec();
          if (dfaQueryLO(0)) {
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(old,0);
                    new->number=old->number;
                    sprintf(new->name,"%s",old->name);
                    zero_fill(new->name,sizeof(new->name));
                    new->montype=old->montype;
                    new->level=1;
                    new->genindex=old->genindex;
                    new->wornitem=old->wornitem;
                    new->weapon=old->weapon;
                    new->dr=old->dr;
                    new->ac=old->ac;
                    new->group=old->group;
                    new->followpct=old->followpct;
                    new->magicres=old->magicres;
                    new->bsdefense=old->bsdefense;
                    new->exp=old->exp;
                    new->maxhp=old->maxhp;
                    new->energy=old->energy;
                    new->hpregen=old->hpregen;
                    for (j=0 ; j < OLDMONABILS ; j++) {
                         new->abilities[j]=old->abilities[j];
                         new->abilvals[j]=old->abilvals[j];
                    }
                    for (j=OLDMONABILS ; j < NRECABILS ; j++) {
                         new->abilities[j]=0;
                         new->abilvals[j]=0;
                    }
                    new->maxalive=old->maxalive;
                    new->curalive=old->curalive;
                    new->grouprole=old->grouprole;
                    new->maxfollow=old->maxfollow;
                    new->undead=old->undead;
                    new->alignment=old->alignment;
                    new->sparekind=old->sparekind;
                    new->regenhrs=old->regenhrs;
                    new->killdate=old->killdate;
                    new->killtime=old->killtime;
                    new->arrivemsg=old->arrivemsg;
                    new->deathmsg=old->deathmsg;
                    for (j=0 ; j < OLDMONITEMS ; j++) {
                         new->items[j]=old->items[j];
                         new->itemuses[j]=old->itemuses[j];
                         new->itempcts[j]=old->itempcts[j];
                    }
                    for (j=OLDMONITEMS ; j < NMONITEMS ; j++) {
                         new->items[j]=0;
                         new->itemuses[j]=0;
                         new->itempcts[j]=0;
                    }
                    new->cash[0]=old->cash[0];
                    new->cash[1]=old->cash[1];
                    new->cash[2]=old->cash[2];
                    new->cash[3]=old->cash[3];
                    new->cash[4]=old->cash[4];
                    sprintf(new->desc[0],"%s",old->desc[0]);
                    zero_fill(new->desc[0],sizeof(new->desc[0]));
                    sprintf(new->desc[1],"%s",old->desc[1]);
                    zero_fill(new->desc[1],sizeof(new->desc[1]));
                    sprintf(new->desc[2],"%s",old->desc[2]);
                    zero_fill(new->desc[2],sizeof(new->desc[2]));
                    sprintf(new->desc[3],"%s",old->desc[3]);
                    zero_fill(new->desc[3],sizeof(new->desc[3]));
                    new->gender=old->gender;
                    new->talktext=old->talktext;
                    new->charmlvl=old->charmlvl;
                    new->namelist=old->namelist;
                    for (j=0 ; j < NMONATTACKS ; j++) {
                         new->atktypes[j]=old->atktypes[j];
                         new->atkaccs[j]=old->atkaccs[j];
                         new->atkpcts[j]=old->atkpcts[j];
                         new->atkmins[j]=old->atkmins[j];
                         new->atkmaxs[j]=old->atkmaxs[j];
                         new->hitmsgs[j]=old->hitmsgs[j];
                         new->defmsgs[j]=old->defmsgs[j];
                         new->missmsgs[j]=old->missmsgs[j];
                         new->atkenergies[j]=old->atkenergies[j];
                         new->hitspells[j]=old->hitspells[j];
                    }
                    new->randtext=old->randtext;
                    new->charmres=old->charmres;
                    new->spareattr=old->spareattr;
                    new->deathspell=old->deathspell;
                    new->spareeff1=old->spareeff1;
                    new->spareeff2=old->spareeff2;
                    new->spareeff3=old->spareeff3;
                    new->spareeff4=old->spareeff4;
                    new->dirty=old->dirty;
                    new->createspell=old->createspell;
                    for (j=0 ; j < NMONSPELLS ; j++) {
                         new->spells[j]=old->spells[j];
                         new->spellpcts[j]=old->spellpcts[j];
                         new->spelllvls[j]=old->spelllvls[j];
                    }
                    sprintf(new->spareblk,"%s",old->spareblk);
                    zero_fill(new->spareblk,sizeof(new->spareblk));
                    dfaSetBlk(newfile);
                    if (!dfaInsertDup(new)) {
                         fprintf(stderr,"error inserting monster %s\n",new->name);
                    }
                    sprintf(msg,"Monster %i of %i",i+1,total);
                    prat(0,11,"%s",msg);
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
               }
          }
     }
     galfree(old);
     galfree(new);
     dfaClose(oldfile);
     dfaClose(newfile);
     fprintf(stderr,"\n");
}

/* Convert the characters in WCCUSERS.DAT. */
void
convert_players(void)              /* WCCUSERS.DAT                          */
{
     DFAFILE *oldfile;
     DFAFILE *newfile;
     struct oldplayer *old;
     struct player *new;
     int total;
     int ticks=1;
     int i;
     char cmd[100];
     int j;

     old=(struct oldplayer *)galmalloc(sizeof(struct oldplayer));
     new=(struct player *)galmalloc(sizeof(struct player));
     sprintf(cmd,"copy %s %s","newuser.vir","newuser.dat");
     system(cmd);
     oldfile=dfaOpen(USERFILE,sizeof(struct oldplayer),NULL);
     fprintf(stderr,"\n%s opened\n",USERFILE);
     if (oldfile != NULL) {
     }
     newfile=dfaOpen("newuser.dat",sizeof(struct player),NULL);
     fprintf(stderr,"%s opened","newuser.dat");
     if (newfile != NULL) {
     }
     dfaSetBlk(oldfile);
     if (oldfile == NULL) {
          fprintf(stderr,"Error");
     }
     else {
          total=dfaCountRec();
          if (dfaQueryLO(0)) {
               fprintf(stderr,"\n\n0         100%\n");
               for (i=0 ; i < total ; i++) {
                    dfaAbsRec(old,0);
                    sprintf(new->userid,"%s",old->userid);
                    zero_fill(new->userid,sizeof(new->userid));
                    sprintf(new->firstname,"%s",old->firstname);
                    zero_fill(new->firstname,sizeof(new->firstname));
                    sprintf(new->lastname,"%s",old->lastname);
                    zero_fill(new->lastname,sizeof(new->lastname));
                    new->exp=old->exp;
                    new->race=old->race;
                    new->class=old->class;
                    new->level=old->level;
                    new->basint=old->basint;
                    new->baswil=old->baswil;
                    new->basstr=old->basstr;
                    new->bashea=old->bashea;
                    new->basagi=old->basagi;
                    new->bascha=old->bascha;
                    new->intel=old->intel;
                    new->wil=old->wil;
                    new->str=old->str;
                    new->hea=old->hea;
                    new->agi=old->agi;
                    new->cha=old->cha;
                    new->maxhp=old->maxhp;
                    new->hp=old->hp;
                    new->maxwgt=old->maxwgt;
                    new->wgt=old->wgt;
                    new->baseenergy=old->baseenergy;
                    new->maxenergy=old->maxenergy;
                    new->energy=old->energy;
                    new->startval2=old->startval2;
                    new->poison=old->poison;
                    new->maxmr=old->maxmr;
                    new->mr=old->mr;
                    new->map=old->map;
                    new->room=old->room;
                    new->light=old->light;
                    new->hunger=old->hunger;
                    new->thirst=old->thirst;
                    new->sparetimer=old->sparetimer;
                    new->spareflag=old->spareflag;
                    new->ninvslots=old->ninvslots;
                    for (j=0 ; j < NINVITEMS ; j++) {
                         new->items[j]=old->items[j];
                         new->itemuses[j]=old->itemuses[j];
                    }
                    new->nkeyslots=old->nkeyslots;
                    for (j=0 ; j < NKEYS ; j++) {
                         new->keys[j]=old->keys[j];
                         new->keyuses[j]=old->keyuses[j];
                    }
                    new->qflags2=old->qflags2;
                    new->spareqflags=old->spareqflags;
                    new->expbil=old->expbil;
                    new->exprem=old->exprem;
                    new->nspellslots=old->nspellslots;
                    for (j=0 ; j < NSPELLBOOK ; j++) {
                         new->spellbook[j]=old->spellbook[j];
                    }
                    new->evil=old->evil;
                    new->lawful=old->lawful;
                    sprintf(new->sparechars,"%s",old->sparechars);
                    zero_fill(new->sparechars,sizeof(new->sparechars));
                    new->sparenum=old->sparenum;
                    for (j=0 ; j < NTRAIL ; j++) {
                         new->trailmaps[j]=old->trailmaps[j];
                         new->trailrooms[j]=old->trailrooms[j];
                    }
                    new->verbose=old->verbose;
                    new->bchannel=old->bchannel;
                    new->fasttalk=old->fasttalk;
                    new->statline=old->statline;
                    new->hidden=old->hidden;
                    new->perception=old->perception;
                    new->stealth=old->stealth;
                    new->martial=old->martial;
                    new->thievery=old->thievery;
                    new->maxmana=old->maxmana;
                    new->mana=old->mana;
                    new->spellcast=old->spellcast;
                    new->traps=old->traps;
                    new->disarm=old->disarm;
                    new->picklocks=old->picklocks;
                    new->tracking=old->tracking;
                    new->runic=old->runic;
                    new->platinum=old->platinum;
                    new->gold=old->gold;
                    new->silver=old->silver;
                    new->copper=old->copper;
                    new->weapon=old->weapon;
                    new->spareweapon=old->spareweapon;
                    for (j=0 ; j < NWORN ; j++) {
                         new->worn[j]=old->worn[j];
                         new->wornuses[j]=old->wornuses[j];
                    }
                    new->autoengage=old->autoengage;
                    new->lives=old->lives;
                    new->aided=old->aided;
                    new->leader=old->leader;
                    new->rank=old->rank;
                    for (j=0 ; j < NGROUP ; j++) {
                         new->group[j]=old->group[j];
                    }
                    for (j=0 ; j < NSPELLCAST ; j++) {
                         new->spells[j]=old->spells[j];
                         new->spellvals[j]=old->spellvals[j];
                         new->spellrnds[j]=old->spellrnds[j];
                    }
                    new->lighttime=old->lighttime;
                    new->readied=old->readied;
                    new->delay=old->delay;
                    new->roomlight=old->roomlight;
                    sprintf(new->spareblk1,"%s",old->spareblk1);
                    zero_fill(new->spareblk1,sizeof(new->spareblk1));
                    sprintf(new->gang,"%s",old->gang);
                    zero_fill(new->gang,sizeof(new->gang));
                    new->hairlen=old->hairlen;
                    new->haircol=old->haircol;
                    new->sparelook1=old->sparelook1;
                    new->eyecol=old->eyecol;
                    new->sparelook2=old->sparelook2;
                    new->paging=old->paging;
                    new->cp=old->cp;
                    sprintf(new->suicpw,"%s",old->suicpw);
                    zero_fill(new->suicpw,sizeof(new->suicpw));
                    new->attackers=old->attackers;
                    new->status=old->status;
                    new->movedir=old->movedir;
                    new->dragging=old->dragging;
                    new->totalcp=old->totalcp;
                    new->immortal=old->immortal;
                    new->pagecnt=old->pagecnt;
                    new->pagemax=old->pagemax;
                    new->settings=old->settings;
                    new->gossmax=old->gossmax;
                    new->auctmax=old->auctmax;
                    new->gosscnt=old->gosscnt;
                    new->auctcnt=old->auctcnt;
                    new->sesstime=old->sesstime;
                    new->encumpct=old->encumpct;
                    new->avbonus=old->avbonus;
                    new->acbonus=old->acbonus;
                    new->dmgbonus=old->dmgbonus;
                    new->mabase=old->mabase;
                    new->arenahp=old->arenahp;
                    new->sparelong=old->sparelong;
                    new->sparechar=old->sparechar;
                    new->qflags=old->qflags;
                    new->version=old->version;
                    new->msglevel=old->msglevel;
                    new->pvpcnt=old->pvpcnt;
                    new->randomhp=old->randomhp;
                    for (j=0 ; j < 20 ; j++) {
                         new->spareblk2[j]=old->spareblk2[j];
                    }
                    for (j=0 ; j < OLDABILITY ; j++) {
                         new->abils[j]=old->abils[j];
                         new->abilvals[j]=old->abilvals[j];
                    }
                    for (j=OLDABILITY ; j < NABILITY ; j++) {
                         new->abils[j]=0;
                         new->abilvals[j]=0;
                    }
                    new->resttick=old->resttick;
                    new->critbonus=old->critbonus;
                    new->drbonus=old->drbonus;
                    new->drpct=old->drpct;
                    new->energyuse=old->energyuse;
                    new->shield=old->shield;
                    new->defmod=old->defmod;
                    new->lifemins=old->lifemins;
                    new->moves=old->moves;
                    new->lastdate=old->lastdate;
                    new->status2=old->status2;
                    new->scanpos=old->scanpos;
                    new->palette=old->palette;
                    new->deathdate=old->deathdate;
                    new->flags=old->flags;
                    sprintf(new->title,"%s",old->title);
                    zero_fill(new->title,sizeof(new->title));
                    new->sex=old->sex;
                    new->healrate=old->healrate;
                    new->manarate=old->manarate;
                    new->racechg=old->racechg;
                    new->sparestat1=old->sparestat1;
                    new->sparestat2=old->sparestat2;
                    new->lastmon=old->lastmon;
                    new->lastmoncnt=old->lastmoncnt;
                    new->pvptimer=old->pvptimer;
                    new->medtick=old->medtick;
                    dfaSetBlk(newfile);
                    if (newfile == NULL) {
                         fprintf(stderr,"Error\n");
                         exit(0);
                    }
                    if (!dfaInsertDup(new)) {
                         fprintf(stderr,"error inserting user %s\n",new->userid);
                    }
                    if (i > total/10*ticks) {
                         ticks++;
                         fprintf(stderr,"\xb2");
                    }
                    dfaSetBlk(oldfile);
                    dfaQueryNX();
               }
          }
     }
     galfree(new);
     galfree(old);
     dfaClose(newfile);
     dfaClose(oldfile);
     fprintf(stderr,"\n");
}

/* Clear the unused bytes after a string terminator. */
void
zero_fill(char *s,int len)         /* clear what follows a string           */
{
     int i;

     for (i=strlen(s) ; i < len ; i++) {
          s[i]='\0';
     }
}

/* Convert the old WCCMP002.DAT map into the new map database. */
void
convert_map(void)                  /* -r: WCCMP002.DAT to newmp001.dat      */
{
     DFAFILE *file;
     struct oldroom *rec;
     int count=0;
     int ticks=0;
     unsigned long total;
     char cmd[100];

     sprintf(cmd,"copy %s %s","newmp001.vir","newmp001.dat");
     system(cmd);
     file=dfaOpen(MAPFILE,sizeof(struct oldroom),NULL);
     dfaSetBlk(file);
     total=dfaCountRec();
     fprintf(stderr,"\n\n0                   100%\n");
     rec=(struct oldroom *)galmalloc(sizeof(struct oldroom));
     memset(rec,0,sizeof(struct oldroom));
     count++;
     while (dfaStepNX(rec)) {
          count++;
          if (convert_room(rec)) {
               exit(0);
          }
          dfaSetBlk(file);
          if (count > total/20*ticks) {
               ticks++;
               fprintf(stderr,"\xb2");
          }
          memset(rec,0,sizeof(struct oldroom));
     }
     total=(int)dfaCountRec();
     dfaClose(file);
     fprintf(stderr,"\n\nMap File Count: %d\n",total);
     file=dfaOpen("newmp001.dat",sizeof(struct room),NULL);
     dfaSetBlk(file);
     total=(int)dfaCountRec();
     dfaClose(file);
     fprintf(stderr,"New Map File Count: %d\n",total);
}

/* Copy one old room into the new record layout. */
int
convert_room(struct oldroom *old)  /* convert one room                      */
{
     DFAFILE *file;
     struct room *new;
     int j;

     file=dfaOpen("newmp001.dat",sizeof(struct room),NULL);
     dfaSetBlk(file);
     new=(struct room *)galmalloc(sizeof(struct room));
     if (new != NULL) {
          new->mapnum=old->mapnum;
          new->roomnum=old->roomnum;
          sprintf(new->name,"%s",old->name);
          sprintf(new->desc[0],"%s",old->desc[0]);
          sprintf(new->desc[1],"%s",old->desc[1]);
          sprintf(new->desc[2],"%s",old->desc[2]);
          sprintf(new->desc[3],"%s",old->desc[3]);
          sprintf(new->desc[4],"%s",old->desc[4]);
          sprintf(new->desc[5],"%s",old->desc[5]);
          sprintf(new->desc[6],"%s",old->desc[6]);
          sprintf(new->mapfile,"%s",old->mapfile);
          for (j=0 ; j < NDIRS ; j++) {
               new->exits[j]=old->exits[j];
               new->exittypes[j]=old->exittypes[j];
               new->exitpar1s[j]=old->exitpar1s[j];
               new->exitpar2s[j]=old->exitpar2s[j];
               new->exitpar3s[j]=old->exitpar3s[j];
               new->exitpar4s[j]=old->exitpar4s[j];
          }
          for (j=0 ; j < NROOMMONS ; j++) {
               new->monsters[j]=0;
          }
          new->type=old->type;
          new->shopnum=old->shopnum;
          sprintf(new->owner,"%s",old->owner);
          new->minlevel=old->minlevel;
          new->maxlevel=old->maxlevel;
          new->genmonster=old->genmonster;
          new->light=old->light;
          new->ganghouse=old->ganghouse;
          for (j=0 ; j < NROOMITEMS ; j++) {
               new->items[j]=old->items[j];
               new->itemuses[j]=old->itemuses[j];
               new->itemcounts[j]=old->itemcounts[j];
          }
          for (j=0 ; j < NHIDITEMS ; j++) {
               new->hiditems[j]=old->hiditems[j];
               new->hiduses[j]=old->hiduses[j];
               new->hidcounts[j]=old->hidcounts[j];
          }
          for (j=0 ; j < NPLACED ; j++) {
               new->placed[j]=old->placed[j];
          }
          new->runic=old->runic;
          new->platinum=old->platinum;
          new->gold=old->gold;
          new->silver=old->silver;
          new->copper=old->copper;
          new->hidrunic=old->hidrunic;
          new->hidplatinum=old->hidplatinum;
          new->hidgold=old->hidgold;
          new->hidsilver=old->hidsilver;
          new->hidcopper=old->hidcopper;
          new->maxmonsters=old->maxmonsters;
          new->sparegen=old->sparegen;
          new->mongroup=old->mongroup;
          new->lastkill=old->lastkill;
          new->flags=old->flags;
          new->foundmask=old->foundmask;
          new->deathroom=old->deathroom;
          new->huproom=old->huproom;
          new->cmdtext=old->cmdtext;
          new->sparetext=old->sparetext;
          new->regendelay=old->regendelay;
          new->areamax=old->areamax;
          new->areacount=old->areacount;
          new->ctlroom=old->ctlroom;
          new->specmon=old->specmon;
          new->protmsg=old->protmsg;
          new->changed=old->changed;
          new->picktrap=old->picktrap;
          new->roomspell=old->roomspell;
          new->sparechar2=old->sparechar2;
          new->searchers=old->searchers;
          new->nummonsters=old->nummonsters;
     }
     else {
          fprintf(stderr,"Error allocating new struct %d %d\n",old->mapnum,old->roomnum);
          return(1);
     }
     if (!dfaInsertDup(new)) {
          fprintf(stderr,"Error inserting new record %d %d\n",new->mapnum,new->roomnum);
          return(1);
     }
     galfree(new);
     dfaClose(file);
     return(0);
}

/* Walk the map database and update each room that needs correction. */
int
fix_map(void)                      /* update newmp001.dat room by room      */
{
     DFAFILE *file;
     struct oldroom *rec;
     int count=0;
     int ticks=0;
     unsigned long total;
     char cmd[100];

     sprintf(cmd,"copy %s %s","newmp001.vir","newmp001.dat");
     system(cmd);
     rec=(struct oldroom *)galmalloc(sizeof(struct oldroom));
     file=dfaOpen(MAPFILE,sizeof(struct oldroom),NULL);
     dfaSetBlk(file);
     total=dfaCountRec();
     fprintf(stderr,"\n\n0                   100%\n");
     dfaStepLO(rec);
     fprintf(stderr,"%d\n",count);
     if (fix_room(rec)) {
          dfaClose(file);
          exit(0);
     }
     dfaSetBlk(file);
     galfree(rec);
     rec=(struct oldroom *)galmalloc(sizeof(struct oldroom));
     count++;
     while (dfaStepNX(rec)) {
          fprintf(stderr,"%d\n",count);
          count++;
          if (fix_room(rec)) {
               dfaClose(file);
               exit(0);
          }
          dfaSetBlk(file);
          if (count > total/20*ticks) {
               ticks++;
               fprintf(stderr,"\xb2");
          }
          galfree(rec);
          rec=(struct oldroom *)galmalloc(sizeof(struct oldroom));
     }
     dfaClose(file);
     return(0);
}

/* Look up and update one converted room. */
int
fix_room(struct oldroom *old)      /* look up and update one room           */
{
     DFAFILE *file;
     struct room *new;
     struct roomkey key;
     int j;

     key.mapnum=old->mapnum;
     key.roomnum=old->roomnum;
     fprintf(stderr,"%d,%d >%s<\n",old->mapnum,old->roomnum,old->owner);
     file=dfaOpen("newmp001.dat",sizeof(struct room),NULL);
     dfaSetBlk(file);
     new=(struct room *)galmalloc(sizeof(struct room));
     if (dfaAcqEQ(file,&key,0)) {
          for (j=0 ; j < NROOMMONS ; j++) {
               new->monsters[j]=0;
          }
          fprintf(stderr,"\t1\n");
          sprintf(new->owner,"%s",old->owner);
          fprintf(stderr,"\t2\n");
          for (j=0 ; j < NROOMITEMS ; j++) {
               new->items[j]=old->items[j];
               new->itemuses[j]=old->itemuses[j];
               new->itemcounts[j]=old->itemcounts[j];
          }
          fprintf(stderr,"\t3\n");
          for (j=0 ; j < NHIDITEMS ; j++) {
               new->hiditems[j]=old->hiditems[j];
               new->hiduses[j]=old->hiduses[j];
               new->hidcounts[j]=old->hidcounts[j];
          }
          fprintf(stderr,"\t4\n");
          for (j=0 ; j < NPLACED ; j++) {
               new->placed[j]=old->placed[j];
          }
          fprintf(stderr,"\t5\n");
          new->runic=old->runic;
          new->platinum=old->platinum;
          new->gold=old->gold;
          new->silver=old->silver;
          new->copper=old->copper;
          new->hidrunic=old->hidrunic;
          new->hidplatinum=old->hidplatinum;
          new->hidgold=old->hidgold;
          new->hidsilver=old->hidsilver;
          new->hidcopper=old->hidcopper;
     }
     else {
          fprintf(stderr,"Error looking up %d %d\n",key.mapnum,key.roomnum);
          galfree(new);
          dfaClose(file);
          return(0);
     }
     galfree(new);
     dfaClose(file);
     return(0);
}

/* Compare the old map with the converted map database. */
void
compare_map(void)                  /* -e: WCCMP002.DAT with newmap_o.dat    */
{
     DFAFILE *file;
     DFAFILE *newfile;
     struct roomkey key;
     struct oldroom old;
     struct room new;
     char cmd[100];
     int count=0;
     int ticks=0;
     unsigned long total;

     sprintf(cmd,"copy %s %s","newmp001.vir","newmp001.dat");
     system(cmd);
     file=dfaOpen(MAPFILE,sizeof(struct oldroom),NULL);
     newfile=dfaOpen("newmap_o.dat",sizeof(struct room),NULL);
     dfaSetBlk(file);
     total=dfaCountRec();
     fprintf(stderr,"\n\n0                   100%\n");
     count++;
     while (dfaStepNX(&old)) {
          count++;
          key.mapnum=old.mapnum;
          key.roomnum=old.roomnum;
          dfaSetBlk(newfile);
          dfaAcqEQ(&new,&key,0);
          dfaRstBlk();
          if (count > total/20*ticks) {
               ticks++;
               fprintf(stderr,"\xb2");
          }
     }
     total=(int)dfaCountRec();
     dfaClose(file);
     fprintf(stderr,"\n\nMap File Count: %d\n",total);
     file=dfaOpen("newmap_o.dat",sizeof(struct room),NULL);
     dfaSetBlk(file);
     total=(int)dfaCountRec();
     dfaClose(file);
     fprintf(stderr,"New Map File Count: %d\n",total);
}
