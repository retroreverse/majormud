/***************************************************************************
 *                                                                         *
 *   LJNUTIL.C                                                             *
 *                                                                         *
 *   Helpers of WCCMMUTL: saving and restoring the screen, input fields,   *
 *   boxes, reading item and room records - and the gang house cleanup.    *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "mudport.h"
#include "mudrecs.h"
#include "wccmmutl.h"

char *scnstk[9]={NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL}; /* Saved screen buffers in stack order. */
char *scnbuf=NULL; /* Reserved screen buffer pointer. */
int scndepth=0;                    /* screens on scnstk[]                  */
char *edbuf1=NULL; /* Reserved first editor buffer pointer. */
char *edbuf2=NULL; /* Reserved second editor buffer pointer. */
char *edbuf3=NULL; /* Reserved third editor buffer pointer. */

static struct item *curitm=NULL;   /* item record in memory                */
static char spinpos=0;             /* position of the "propeller"          */

static char filename[40]; /* Editable filename retained for the caller. */
static char *oldscn;               /* the screen at the start              */

/* Save the current text screen before opening another view. */
void
push_screen(                       /* save the screen                      */
int level)
{
#ifndef GCWINNT
     char *scn=NULL;
#endif

     level=scndepth;
     if (scnstk[level] == NULL) {
          scnstk[level]=alczer(SCNSIZE);
     }
     if (scnstk[level] == NULL) {
          printf("Out of memory\n");
          exit(1);
     }
#ifdef GCWINNT
     scn2mem(scnstk[level],0,SCNSIZE);
     scndepth++;
#else
     scn=frzseg();
     if (scn != NULL) {
          movmem(frzseg(),scnstk[level],SCNSIZE);
          scndepth++;
     }
#endif
}

/* Restore the most recently saved screen. */
void
pop_screen(                        /* show the screen saved last           */
int level)
{
#ifdef GCWINNT
     scndepth--;
     level=scndepth;
     mem2scn(scnstk[level],0,SCNSIZE);
#else
     char *scn=NULL;

     scndepth--;
     level=scndepth;
     scn=frzseg();
     if (scn != NULL) {
          movmem(scnstk[level],scn,SCNSIZE);
     }
#endif
}

struct item *
load_item(                         /* like get_item() of WCCMMUTL.C        */
long number)
{
     int found;

     spin();
     if (curitm == NULL) {
          curitm=(struct item *)alczer(sizeof(struct item));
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

/* Capture the initial screen before the utility draws its interface. */
void
save_screen(void)                  /* remember the screen at the start     */
{
     oldscn=alczer(SCNSIZE);
     save_text(oldscn);
     monorcol();
     cursiz(0);
}

/* Restore the initial screen as the utility closes. */
void
restore_screen(void)               /* and show it again at the end         */
{
     sstatr(7);
     printf(" ");
     locate(0,24);
     show_text(oldscn);
     cursiz(1);
}

/* Advance the progress indicator during a long operation. */
void
spin(void)                         /* show that something happens          */
{
#ifdef GCWINNT
     static int calls=0;

     if (calls++ >= 100) {          /* too fast otherwise                   */
          calls=0;
     }
     if (calls != 0) {
          return;
     }
#endif
     switch (spinpos) {
     case 0:
          prat(20,20,"-");
          break;
     case 1:
          prat(20,20,"\\");
          break;
     case 2:
          prat(20,20,"|");
          break;
     case 3:
          prat(20,20,"/");
          break;
     }
     spinpos++;
     if (spinpos > 3) {
          spinpos=0;
     }
}

/* Accept unrestricted text from the field editor. */
GBOOL
valid_any(                         /* edtval() validator: any text         */
int c,
char *s)
{
     if (c == F4KEY) {
          while (*s != '\0') {
               *s='\0';
               s++;
          }
          return(0);
     }
     return(1);
}

/* Accept signed decimal input from the field editor. */
GBOOL
valid_number(                      /* edtval() validator: signed number    */
int c,
char *s)
{
     if (c == F4KEY) {
          while (*s != '\0') {
               *s='\0';
               s++;
          }
          return(1);
     }
     if (c == '-') {
          return(1);
     }
     if (isdigit(c)) {
          return(1);
     }
     return(0);
}

/* Edit an integer field that accepts digits. */
int
edit_int(                          /* input field for digits only          */
int x,
int y,
int len,
USHORT *value,
int flags)
{
     int rc;
     char buf[20];

     sprintf(buf,"%d",*value);
     rc=edtval(x,y,len,buf,validig,flags);
     *value=atoi(buf);
     return(rc);
}

/* Edit a field that allows a signed number. */
int
edit_number(                       /* input field for a signed number      */
int x,
int y,
int len,
SHORT *value,
int flags)
{
     int rc;
     char buf[20];

     sprintf(buf,"%d",*value);
     rc=edtval(x,y,len,buf,valid_number,flags);
     *value=atoi(buf);
     return(rc);
}

/* Edit a long integer field. */
int
edit_long(                         /* input field for a long number        */
int x,
int y,
int len,
unsigned long *value,
int flags)
{
     int rc;
     char buf[20];

     sprintf(buf,"%lu",*value);
     rc=edtval(x,y,len,buf,validig,flags);
     *value=atol(buf);
     return(rc);
}

/* Edit a field that accepts a yes or no response. */
int
edit_yesno(                        /* input field for Yes or No            */
int x,                             /*   returns 1, 0, or -1 for Esc        */
int y,
int dflt)
{
     char buf[4];
     int rc;
     int answer;

     if (dflt) {
          strcpy(buf,"Yes");
     }
     else {
          strcpy(buf,"No");
     }
     cursiz(0);
     rc=edtval(x,y,4,buf,validyn,8);
     rstcur();
     sstatr(0x1F);
     if (rc && sameas(buf,"Yes")) {
          answer=1;
     }
     else if (rc) {
          answer=0;
     }
     else {
          answer=-1;
     }
     return(answer);
}

/* Prompt for confirmation on the bottom line of the screen. */
int
ask_yesno(                         /* ask a question in the bottom line    */
char *prompt,
int dflt)
{
     int answer;

     prat(10,24,prompt);
     answer=edit_yesno(strlen(prompt)+10,24,dflt);
     locate(10,24);
     sstatr(0x0B);
     clreol();
     return(answer);
}

/* Read the character and attribute at a screen coordinate. */
void
read_screen(                       /* character and attribute at x,y       */
int x,
int y,
char *ch,
char *attr)
{
#ifdef GCWINNT
     scn2mem(ch,(y*80+x)*2,1);
     scn2mem(attr,(y*80+x)*2+1,1);
#else
     *ch=*(frzseg()+(y*80+x)*2);
     *attr=*(frzseg()+(y*80+x)*2+1);
#endif
}

/* Display up to three lines and wait for a key. */
void
message_box(                       /* show up to three lines, wait for key */
char *line1,
char *line2,
char *line3)
{
     push_screen(1);
     load_screen("WCCBOX.BIN");
     sstatr(3);
     if (line1 != NULL) {
          prat(40-strlen(line1)/2,8,"%s",line1);
     }
     if (line2 != NULL) {
          prat(40-strlen(line2)/2,9,"%s",line2);
     }
     if (line3 != NULL) {
          prat(40-strlen(line3)/2,10,"%s",line3);
     }
     while (!kbhit()) {
     }
     getch();
     pop_screen(1);
}

/* Clear space for a choice list. */
void
draw_box(                          /* clear an area for choowd()           */
int x1,
int y1,
int x2,
int y2,
char *title)
{
     int y;
     int width;
     int len;

     width=x2-x1;
     proff(0,0);
     if (title != NULL) {
          len=strlen(title)+2;
          if (len > width) {
               x1-=(len-width)/2;
               x2+=(len-width)/2;
          }
     }
     if (x1 < 0) {
          x1=0;
     }
     if (x2 > 79) {
          x2=79;
     }
     setwin(NULL,x1,y1,x2,y2,1);
     sstatr(0x30);
     for (y=y1 ; y <= y2 ; y++) {
          locate(x1,y);
          clreol();
     }
     if (title != NULL) {
          prat(x1+1,y1,"%s",title);
     }
     rstwin();
}

char *
ask_filename(                      /* ask for the name of a new file       */
char *dflt)
{
     if (dflt != NULL) {
          strcpy(filename,dflt);
     }
     else {
          strcpy(filename,"TMP.TXT");
     }
     prat(5,24,"Filename: ");
     edtval(15,24,31,filename,valid_any,0);
     if (access(filename,0) == 0) {
          locate(5,24);
          sstatr(0x0B);
          clreol();
          if (!ask_yesno("File Exists! Overwrite? :",0)) {
               return(NULL);
          }
     }
     locate(5,24);
     sstatr(0x0B);
     clreol();
     return(filename);
}

/* Show the available gang-house cleanup operations. */
void
gang_house_menu(void)              /* menu for the gang house cleanup      */
{
     int i=0;
     SHORT house=0;
     int choice;
     char *options[]={
          "Remove Gang House Floor Items        ",
          "Remove Gang House User Items       ",
          "Remove Gang Shop Items              ",
          "Shutdown Gang House  (All above)    ",
          "Exit",
          NULL
     };
     char *options2[]={
          "Gang House Number    ",
          "Exit",
          NULL
     };
     char done=FALSE;

     while (!done) {
          draw_box(19,5,58,14,"  Gang House Cleanup Options  ");
          prat(10,23,"All cleanup actions made will be logged to wccmmutl.log.  ");
          i=choowd(options,i,21,8,56,13,1);
          switch (i) {
          default:
          case 4:
               done=TRUE;
               break;
          case 3:
               done=FALSE;
               push_screen(0);
               i=0;
               while (!done) {
                    draw_box(19,5,58,17,"  Gang House - Close Down gang house!   ");
                    prat(20,11,"If Gang House DEEDS are removed they");
                    prat(20,12,"  will be restocked into shops next ");
                    prat(20,13,"           game cleanup!            ");
                    prat(20,15,"All gang House Items will be removed");
                    prat(20,16,"       from all Realm rooms!        ");
                    choice=choowd(options2,i,21,8,56,9,0);
                    switch (choice) {
                    default:
                    case 1:
                         done=TRUE;
                         break;
                    case 0:
                         sstatr(0x13);
                         prat(50,8,"  ");
                         edit_number(50,8,3,&house,8);
                         locate(8,24);
                         sstatr(0x0B);
                         clreol();
                         if (!ask_yesno("Are you sure you wish to close this gang house down? ",0)) {
                              break;
                         }
                         else {
                              clean_house_users(house,1);
                              clean_house_shops(house);
                              clean_house_floors(house,1);
                         }
                         break;
                    }
               }
               done=FALSE;
               pop_screen(0);
               break;
          case 2:
               done=FALSE;
               push_screen(0);
               i=0;
               while (!done) {
                    draw_box(19,5,58,14,"  Gang House - Remove Gang Shop Items  ");
                    choice=choowd(options2,i,21,8,56,9,0);
                    switch (choice) {
                    default:
                    case 1:
                         done=TRUE;
                         break;
                    case 0:
                         sstatr(0x13);
                         prat(50,8,"  ");
                         edit_number(50,8,3,&house,8);
                         locate(8,24);
                         sstatr(0x0B);
                         clreol();
                         if (!ask_yesno("Clear items from all gang shops for this gang house? ",0)) {
                              break;
                         }
                         else {
                              clean_house_shops(house);
                         }
                         break;
                    }
               }
               done=FALSE;
               pop_screen(0);
               break;
          case 1:
               done=FALSE;
               push_screen(0);
               i=0;
               while (!done) {
                    draw_box(19,5,58,14,"  Gang House - Remove User Items");
                    prat(20,11,"If Gang House DEEDS are removed they");
                    prat(20,12,"  will be restocked into shops next ");
                    prat(20,13,"           game cleanup!            ");
                    choice=choowd(options2,i,21,8,56,9,0);
                    switch (choice) {
                    default:
                    case 1:
                         done=TRUE;
                         break;
                    case 0:
                         sstatr(0x13);
                         prat(50,8,"  ");
                         edit_number(50,8,3,&house,8);
                         locate(8,24);
                         sstatr(0x0B);
                         clreol();
                         if (!ask_yesno("Really clear items from all users for this gang house? ",0)) {
                              break;
                         }
                         else {
                              clean_house_users(house,0);
                         }
                         break;
                    }
               }
               done=FALSE;
               pop_screen(0);
               break;
          case 0:
               done=FALSE;
               push_screen(0);
               i=0;
               while (!done) {
                    draw_box(19,5,58,14,"  Gang House - Remove Floor Items  ");
                    prat(20,11,"   All items will be removed from   ");
                    prat(20,12,"      Gang House floors only!       ");
                    choice=choowd(options2,i,21,8,56,9,0);
                    switch (choice) {
                    default:
                    case 1:
                         done=TRUE;
                         break;
                    case 0:
                         sstatr(0x13);
                         prat(50,8,"  ");
                         edit_number(50,8,3,&house,8);
                         locate(8,24);
                         sstatr(0x0B);
                         clreol();
                         if (!ask_yesno("Clear all floor items from this gang house? ",0)) {
                              break;
                         }
                         else {
                              clean_house_floors(house,0);
                         }
                         break;
                    }
               }
               done=FALSE;
               pop_screen(0);
               break;
          }
     }
}

/* Remove gang-house keys and deeds from character inventories. */
void
clean_house_users(                 /* take a gang house's keys (and deeds) */
SHORT house,                         /*   from all characters                */
char closing)                      /*   the house is being shut down?      */
{
     int found;
     int count;
     struct room *room;
     SHORT value;
     char deeds;
     long lawfulroom=2189L;
     long evilroom=142L;
     struct player player;
     int i;

     if (house < 1 || house > GANGHOUSES) {
          return;
     }
     prat(24,18,"  Gang house user cleanup.");
     deeds=FALSE;
     locate(6,24);
     sstatr(0x0B);
     clreol();
     if (ask_yesno("Do you want to remove any Gang House DEEDS from users? ",0)) {
          deeds=TRUE;
     }
     sstatr(0x0B);
     open_log();
     MMULog("WCCMMUTL: Clearing User Items for Gang House %d\r\n",house);
     dfaSetBlk(usrfile);
     found=dfaAcqLO(&player,0);
     count=0;
     while (found && count < 10000) {
          count++;
          for (i=0 ; i < NINVITEMS ; i++) {
               if (player.items[i] != 0L) {
                    if (item_has_ability(ABIL_HOUSE,player.items[i],NULL)) {
                         value=item_ability(ABIL_HOUSE,player.items[i],NULL);
                         if (value == house) {
                              if (!deeds) {
                                   if (!item_has_ability(ABIL_DEED,player.items[i],NULL)) {
                                        player.items[i]=0L;
                                        player.flags|=0x1000;
                                        MMULog("WCCMMUTL: Removing Item %s from %s\r\n",
                                                  spr("%u",player.items[i]),spr("%s",player.firstname));
                                   }
                              }
                              else {
                                   MMULog("WCCMMUTL: Removing Item %s from %s\r\n",
                                             spr("%u",player.items[i]),spr("%s",player.firstname));
                                   player.items[i]=0L;
                                   player.flags|=0x1000;
                                   if (item_has_ability(ABIL_DEED,player.items[i],NULL)) {
                                        MMULog("WCCMMUTL: Removing Deed Item %s from %s\r\n",
                                                  spr("%u",player.items[i]),spr("%s",player.firstname));
                                        if (closing) {
                                             player.flags|=0x800;
                                        }
                                   }
                              }
                         }
                    }
               }
          }
          for (i=0 ; i < NKEYS ; i++) {
               if (player.keys[i] != 0L) {
                    if (item_has_ability(ABIL_HOUSE,player.keys[i],NULL)) {
                         value=item_ability(ABIL_HOUSE,player.keys[i],NULL);
                         if (value == house) {
                              MMULog("WCCMMUTL: Removing Key %d\r\n",player.keys[i]);
                              player.keys[i]=0L;
                              player.flags|=0x1000;
                              if (closing) {
                                   player.flags|=0x800;
                              }
                         }
                    }
               }
          }
          if (closing) {
               MMULog("WCCMMUTL: Checking user %s map/room position.\r\n",spr("%s",player.firstname));
               room=get_room(player.room,player.map);
               if (room == NULL) {
                    MMULog("WCCMMUTL ERROR: Couldn't get room data for user %s.\r\n",spr("%s",player.firstname));
               }
               else if (room->ganghouse == house) {
                    MMULog("WCCMMUTL: Moving use %s to reincarnation room.\r\n",spr("%s",player.firstname));
                    if (player.evil >= 40) {
                         player.map=1L;
                         player.room=evilroom;
                    }
                    else {
                         player.map=1L;
                         player.room=lawfulroom;
                    }
               }
          }
          if (!dfaUpdateDup(&player)) {
               MMULog("WCCMMUTL: Failed player %s db update! Continuing ... ",player.firstname);
          }
          found=dfaAcqGT(&player,&player,0);
     }
     dfaRstBlk();
     close_log();
     prat(22,18,"                                   ");
     return;
}

/* Remove gang-house items from room floors. */
void
clean_house_floors(                /* take a gang house's items from the   */
SHORT house,                         /*   floor of its rooms and, when it is */
char closing)                      /*   shut down, of all others           */
{
     unsigned long roomnum;
     unsigned long mapnum;
     unsigned long nomap;
     unsigned long misses;
     struct room *room;
     char found;
     char counted;
     SHORT value;
     int i;
     SHOWN

     if (house < 1 || house > GANGHOUSES) {
          return;
     }
     open_log();
     MMULog("WCCMMUTL: Clearing items from Gang House %d floor.\r\n",house);
     prat(24,18,"  Gang house floor cleanup.");
     nomap=0L;
     for (mapnum=1L ; nomap < 100L && mapnum <= 0x7FFFFFFFL ; mapnum++) {
          misses=0L;
          found=FALSE;
          counted=FALSE;
          for (roomnum=1L ; misses < 50L && roomnum <= 0x7FFFFFFFL ; roomnum++) {
               SHOW(75,prat(22,20,"Map %d Room %d     ",(int)mapnum,(int)roomnum))
               room=get_room(roomnum,mapnum);
               if (room != NULL) {
                    if (room->ganghouse == house) {
                         prat(22,21,"Cleared Map %d Room %d            ",(int)mapnum,(int)roomnum);
                         MMULog("WCCMMUTL: Gang house %d floor sweep MAP %d ROOM %d\r\n",
                                   house,(int)mapnum,(int)roomnum);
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
                         for (i=0 ; i < NROOMITEMS ; i++) {
                              room->items[i]=0L;
                              room->itemuses[i]=-1;
                              room->itemcounts[i]=0;
                              room->changed=TRUE;
                         }
                         for (i=0 ; i < NHIDITEMS ; i++) {
                              room->hiditems[i]=0L;
                              room->hiduses[i]=-1;
                              room->hidcounts[i]=0;
                              room->changed=TRUE;
                         }
                    }
                    else if (closing) {
                         for (i=0 ; i < NROOMITEMS ; i++) {
                              if (item_has_ability(ABIL_HOUSE,room->items[i],NULL)) {
                                   value=item_ability(ABIL_HOUSE,room->items[i],NULL);
                                   if (value == house) {
                                        prat(22,21,"Cleared Map %d Room %d            ",(int)mapnum,(int)roomnum);
                                        MMULog("WCCMMUTL: Gang house %d floor sweep MAP %d ROOM %d\r\n",
                                                  house,(int)mapnum,(int)roomnum);
                                        room->items[i]=0L;
                                        room->itemuses[i]=-1;
                                        room->itemcounts[i]=0;
                                        room->changed=TRUE;
                                   }
                              }
                         }
                         for (i=0 ; i < NHIDITEMS ; i++) {
                              if (item_has_ability(ABIL_HOUSE,room->hiditems[i],NULL)) {
                                   value=item_ability(ABIL_HOUSE,room->hiditems[i],NULL);
                                   if (value == house) {
                                        prat(22,21,"Cleared Map %d Room %d            ",(int)mapnum,(int)roomnum);
                                        MMULog("WCCMMUTL: Gang house %d floor sweep MAP %d ROOM %d\r\n",
                                                  house,(int)mapnum,(int)roomnum);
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
     prat(22,18,"                                    ");
     prat(22,21,"                                    ");
     prat(22,19,"                                    ");
     prat(22,20,"                                    ");
     close_log();
     get_room(0L,0L);
     load_item(0L);
}

/* Clear stock in shops belonging to a gang house. */
void
clean_house_shops(                 /* empty the shops of a gang house      */
SHORT house)
{
     unsigned long roomnum;
     unsigned long mapnum;
     unsigned long nomap;
     unsigned long misses;
     struct room *room;
     struct shop *shop;
     char found;
     char counted;
     int i;

     if (house < 1 || house > GANGHOUSES) {
          return;
     }
     open_log();
     MMULog("WCCMMUTL: Clearing items from Gang House %d shops.\r\n",house);
     prat(24,18,"  Gang house shop cleanup.");
     nomap=0L;
     for (mapnum=1L ; nomap < 100L && mapnum <= 0x7FFFFFFFL ; mapnum++) {
          misses=0L;
          found=FALSE;
          counted=FALSE;
          for (roomnum=1L ; misses < 50L && roomnum <= 0x7FFFFFFFL ; roomnum++) {
               prat(22,20,"Map %d Room %s         ",(int)mapnum,spr("%u",roomnum));
               room=get_room(roomnum,mapnum);
               if (room != NULL) {
                    if (room->ganghouse == house) {
                         if (room->type == RT_SHOP) {
                              shop=get_shop(room->shopnum);
                              if (shop == NULL) {
                                   prat(22,21,"Couldn't get shop data Map %s Room %s Shop %s",
                                        spr("%u",mapnum),spr("%u",roomnum),spr("%u",room->shopnum));
                              }
                              else {
                                   prat(22,21,"Found shop data  Map %s Room %s Shop %s",
                                        spr("%u",mapnum),spr("%u",roomnum),spr("%u",room->shopnum));
                                   for (i=0 ; i < 10 ; i++) {
                                        shop->items[i]=0L;
                                        shop->qty[i]=0;
                                        shop->regentime[i]=0;
                                        shop->regennum[i]=0;
                                   }
                                   *(char *)shop->maxqty='\0';
                                   shop->dirty=TRUE;
                                   dfaSetBlk(shpfile);
                                   shop->dirty=FALSE;
                                   if (dfaQueryEQ(shop,0)) {
                                        dfaAbsRec(NULL,0);
                                        if (!dfaUpdateDup(shop)) {
                                             if (!dfaInsertDup(shop)) {
                                                  prat(22,21,"Failed update of shop data!");
                                             }
                                        }
                                   }
                                   else if (!dfaInsertDup(shop)) {
                                        prat(22,21,"Failed update of shop data!");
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
     prat(22,18,"                                     ");
     prat(22,20,"                                     ");
     prat(22,21,"                                                  ");
     close_log();
     get_room(0L,0L);
}

/* Look up the value of an ability on an item. */
int
item_ability(                      /* value of an item's ability           */
int ability,
long number,                       /*   item number, or 0:                 */
struct item *item)                 /*   the item                           */
{
     struct item *itm=item;
     int i;

     if (number != 0L) {
          itm=load_item(number);
     }
     if (itm != NULL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               if (itm->abilities[i] == ability) {
                    return(itm->abilvals[i]);
               }
          }
     }
     return(0);
}

/* Check whether an item carries the requested ability. */
char
item_has_ability(                  /* does an item have an ability?        */
int ability,
long number,
struct item *item)
{
     struct item *itm=item;
     int i;

     if (number != 0L) {
          itm=load_item(number);
     }
     if (itm != NULL) {
          for (i=0 ; i < NITEMABILS ; i++) {
               if (itm->abilities[i] == ability) {
                    return(TRUE);
               }
          }
     }
     return(FALSE);
}

static FILE *logfp=NULL;           /* WCCMMUTL.LOG                         */

/* Open the utility log for appending. */
void
open_log(void)                     /* start appending to the log           */
{
     char name[100];

     strcpy(name,"wccmmutl.log");
     if (logfp != NULL) {
          close_log();
     }
     logfp=fopen(name,"at");
}

/* Close the utility log after writing. */
void
close_log(void)
{
     if (logfp != NULL) {
          fclose(logfp);
          logfp=NULL;
     }
}

static char spare[800];            /* never referenced                     */
static char logbuf[500];

/* Append a formatted line to the utility log. */
void
MMULog(                         /* add a line to the log                */
char *fmt,
...)
{
     va_list args;

     if (logfp == NULL) {
          open_log();
          if (logfp == NULL) {
               return;
          }
     }
     va_start(args,fmt);
     vsprintf(logbuf,fmt,args);
     fprintf(logfp,"%s %s:",ncdate(today()),nctime(now()));
     fprintf(logfp,"%s",logbuf);
     va_end(args);
}

static struct room *curroom=NULL;  /* room record in memory                */

struct room *
get_room(                          /* save the room in memory and read     */
long roomnum,                      /*   another                            */
long mapnum)
{
     struct roomkey key;

     spin();
     if (curroom == NULL) {
          curroom=(struct room *)alczer(sizeof(struct room));
          if (curroom == NULL) {
               return(curroom);
          }
          curroom->changed=FALSE;
     }
     else if (curroom->changed) {
          dfaSetBlk(mapfile);
          key.roomnum=curroom->roomnum;
          key.mapnum=curroom->mapnum;
          curroom->changed=FALSE;
          if (dfaQueryEQ(&key,0)) {
               dfaAbsRec(NULL,0);
               if (!dfaUpdateDup(curroom)) {
               }
          }
          else if (!dfaInsertDup(curroom)) {
          }
          dfaRstBlk();
     }
     key.roomnum=roomnum;
     key.mapnum=mapnum;
     dfaSetBlk(mapfile);
     if (dfaAcqEQ(curroom,&key,0)) {
          dfaRstBlk();
          return(curroom);
     }
     else {
          setmem(curroom,sizeof(struct room),0);
          dfaRstBlk();
          return(NULL);
     }
}
