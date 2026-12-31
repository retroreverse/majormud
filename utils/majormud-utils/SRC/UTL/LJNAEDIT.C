/***************************************************************************
 *                                                                         *
 *   LJNAEDIT.C                                                            *
 *                                                                         *
 *   The action editor of WCCMMUTL (MajorMUD Plus): the social actions of  *
 *   WCCACTS.DAT, one screen for each.                                     *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "mudport.h"
#include "mudrecs.h"
#include "wccmmutl.h"

void clear_action(struct action *action);
void show_action(struct action *action,int plain);
void edit_action(struct action *action,int plain);
void action_help(void);

/* Initialize an empty social-action record. */
void
clear_action(                      /* make an empty action record          */
struct action *action)
{
     setmem(action,sizeof(struct action),0);
     strcpy(action->name,"\0");
     strcpy(action->texts[0],"\0");
     strcpy(action->texts[1],"\0");
     strcpy(action->texts[2],"\0");
     strcpy(action->texts[3],"\0");
     strcpy(action->texts[4],"\0");
     strcpy(action->texts[5],"\0");
     strcpy(action->texts[6],"\0");
     strcpy(action->texts[7],"\0");
     strcpy(action->texts[8],"\0");
     strcpy(action->texts[9],"\0");
     strcpy(action->texts[10],"\0");
     action->targets=0;
     action->spareblk[0]='\0';
}

/* Display the editable fields of a social action. */
void
show_action(                       /* fill the screen                      */
struct action *action,
int plain)                         /*   without the "Yes"/"No" field       */
{
     proff(0,0);
     sstatr(0x1F);
     prat(2,5,"%-29.29s",action->name);
     if (!plain) {
          if (action->targets&AT_NOTSELF) {
               prat(69,4,"Yes");
          }
          else {
               prat(69,4,"No ");
          }
     }
     prat(2,7,"%-74.74s",action->texts[0]);
     prat(2,8,"%-74.74s",action->texts[1]);
     prat(2,10,"%-74.74s",action->texts[2]);
     prat(2,11,"%-74.74s",action->texts[3]);
     prat(2,12,"%-74.74s",action->texts[4]);
     prat(2,14,"%-74.74s",action->texts[5]);
     prat(2,15,"%-74.74s",action->texts[6]);
     prat(2,17,"%-74.74s",action->texts[7]);
     prat(2,18,"%-74.74s",action->texts[8]);
     prat(2,20,"%-74.74s",action->texts[9]);
     prat(2,21,"%-74.74s",action->texts[10]);
}

/* Collect input for the editable fields of an action. */
void
edit_action(                       /* input fields for all of an action    */
struct action *action,
int plain)
{
     int answer;

     action->targets=0;
     edtval(2,5,29,action->name,valid_any,0);
     if (plain) {
          answer=0;
     }
     else {
          answer=edit_yesno(69,4,(char)(action->targets&AT_NOTSELF));
     }
     if (answer != -1) {
          if (answer) {
               action->targets|=AT_NOTSELF;
          }
          else {
               action->targets&=~AT_NOTSELF;
          }
     }
     edtval(2,7,75,action->texts[0],valid_any,0);
     edtval(2,8,75,action->texts[1],valid_any,0);
     edtval(2,10,75,action->texts[2],valid_any,0);
     edtval(2,11,75,action->texts[3],valid_any,0);
     edtval(2,12,75,action->texts[4],valid_any,0);
     edtval(2,14,75,action->texts[5],valid_any,0);
     edtval(2,15,75,action->texts[6],valid_any,0);
     edtval(2,17,75,action->texts[7],valid_any,0);
     edtval(2,18,75,action->texts[8],valid_any,0);
     edtval(2,20,75,action->texts[9],valid_any,0);
     edtval(2,21,75,action->texts[10],valid_any,0);
     if (strlen(action->texts[0])) {
          action->targets|=AT_ALONE;
     }
     if (strlen(action->texts[2])) {
          action->targets|=AT_USER;
     }
     if (strlen(action->texts[5])) {
          action->targets|=AT_MONSTER;
     }
     if (strlen(action->texts[7])) {
          action->targets|=AT_ITEM;
     }
     if (strlen(action->texts[9])) {
          action->targets|=AT_FLOOR;
     }
}

/* Show the percent substitutions allowed in action text. */
void
action_help(void)                  /* explain the %-codes                  */
{
     load_screen("WCCBOX.BIN");
     sstatr(3);
     prat(10,5,"The following format specifiers are allowed in actions:");
     prat(10,7,"%%i - Name of the initiator of the action");
     prat(10,8,"%%p - his or her based on the initiator");
     prat(10,9,"%%P - him or her based on the initiator");
     prat(10,10,"%%t - Name of the target of the action");
     prat(10,12,"%%fn - set foreground colour (n=0-7)");
     prat(10,13,"%%bn - set background colour (n=0-7)");
     prat(10,14,"%%B - Bold");
     prat(10,15,"%%N - Normal");
     prat(10,16,"%%U - Underline");
     prat(10,17,"%%L - Blink");
     prat(10,18,"%%R - Reverse");
     while (!kbhit()) {
     }
     getch();
}

/* Run the utility's editor for the social-action database. */
void
edit_actions(                      /* the editor                           */
int plain)
{
     char *options[]={
          "Done",
          "Next",
          "Previous",
          "New",
          "Change",
          "Delete",
          "Help",
          NULL
     };
     char done=FALSE;
     char have=FALSE;              /* an action is on the screen           */
     struct action action;
     int i;

     clear_action(&action);
     dfaSetBlk(socfile);
     if (plain) {
          load_screen("ljnee.bin");
     }
     else {
          load_screen("wccaedit.bin");
     }
     sstatr(0x1F);
     if (dfaQueryLO(0)) {
          dfaAbsRec(&action,0);
          have=TRUE;
     }
     i=0;
     while (!done) {
          show_action(&action,plain);
          i=choowd(options,i,69,12,78,18,1);
          switch (i) {
          default:
          case 0:
               done=TRUE;
               break;
          case 1:
               if (have) {
                    if (dfaQueryNX()) {
                         dfaAbsRec(&action,0);
                    }
               }
               break;
          case 2:
               if (have) {
                    if (dfaQueryPR()) {
                         dfaAbsRec(&action,0);
                    }
               }
               break;
          case 3:
               clear_action(&action);
               show_action(&action,plain);
               edit_action(&action,plain);
               dfaInsert(&action);
               dfaAbsRec(&action,0);
               have=TRUE;
               break;
          case 4:
               if (have) {
                    edit_action(&action,plain);
                    dfaUpdate(&action);
               }
               break;
          case 5:
               if (have) {
                    if (ask_yesno("Are you sure: ",1)) {
                         dfaDelete();
                         clear_action(&action);
                         have=FALSE;
                         if (dfaQueryNX() || dfaQueryPR()) {
                              dfaAbsRec(&action,0);
                              have=TRUE;
                         }
                         show_action(&action,plain);
                         i=1;
                    }
                    sstatr(0x1F);
               }
               break;
          case 6:
               push_screen(1);
               action_help();
               pop_screen(1);
               break;
          }
     }
     if (edbuf1 != NULL) {
          free(edbuf1);
          edbuf1=NULL;
     }
     if (edbuf2 != NULL) {
          free(edbuf2);
          edbuf2=NULL;
     }
     if (edbuf3 != NULL) {
          free(edbuf3);
          edbuf3=NULL;
     }
     dfaRstBlk();
}
