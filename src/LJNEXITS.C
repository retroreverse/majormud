/***************************************************************************
 *                                                                         *
 *   LJNEXITS.C                                                            *
 *                                                                         *
 *   MajorMUD timed exit changes.  When a player opens a door, picks a     *
 *   lock, disarms a trap or finds a hidden exit, the code that did it     *
 *   (LJNCMDA, LJNCMDB, LJNUSE, LJNUTIL, LJNSUPP) calls                    *
 *   add_exit_to_list() to queue the exit for a later change; LJNBUFF      *
 *   calls it too, when it resets a room to its start state and has to     *
 *   set a Timed exit going.  The module's own timer queue (my_rtkick()    *
 *   in LJNBKGND) then calls background_update_exits(), which puts the     *
 *   exit back the way the map maker set it up: doors, gates and key       *
 *   exits lock again, traps re-arm, hidden exits hide or block again,     *
 *   and Timed exits swap between open and closed.  The players in the     *
 *   room are told what happened.  The queue nodes come from a pool        *
 *   that is allocated in blocks and recycled through a free list.         *
 *                                                                         *
 ***************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*--- file-local constants -------------------------------------------------*/

#define NEXITNODES     60          /* queue nodes allocated at one time    */

/*
The states an exit can be in while it waits to be put back.  Where each
one is stored depends on the exit type: a Door or Gate keeps its state
in exitpar1s, a Key exit in exitpar2s and a Timed exit in exitpar3s.
LJNUSE and LJNCMDA read the same values (0 open, 1 closed but unlocked,
2 locked).
*/
#define EXOPEN         0           /* exit state: open                     */
#define EXCLOSED       1           /*   closed but not locked (not used)   */
#define EXLOCKED       2           /*   locked (a Timed exit: closed)      */

/*
The states of a Trap or Spell Trap exit, kept in exitpar2s.  The names
follow what cmd_disarm() (LJNCMDB) does with each state: it only accepts
an armed trap, and when the disarm fails it hurts the player in state 0
(hit points taken, or a spell cast on the player for a Spell Trap) or
throws the player through the exit in state 3.  A successful disarm sets
1 or 4, and the timer here sets them back.  State 2 is a trap that is
not shown among the visible exits (secret_visible_exit() in LJNDISP);
what else it means is not known *(inferred)*.
*/
#define TRAP_HURT      0           /* trap state: armed, failure hurts     */
#define TRAP_HURTOFF   1           /*   disarmed (was TRAP_HURT)           */
#define TRAP_HIDDEN    2           /*   not visible; meaning not known     */
#define TRAP_THROW     3           /*   armed, failure throws player out   */
#define TRAP_THROWOFF  4           /*   disarmed (was TRAP_THROW)          */

/*
The exit flags a Hidden exit gets when it is blocked again:
EXF_BLOCKED1 through EXF_BLOCKEDn together (n from 1 to 10), that is
0x0010, 0x0030, 0x0070, ... 0x3FF0.  The map maker's exitpar2s gives n.
The compiler folds the expression into the constant.
*/
#define BLOCKED_UPTO(n) ((((long)1<<(n))-1)*EXF_BLOCKED1)

/*--- the file's variables (data segment seg53) ----------------------------*/

/*
The four variables below are all initialised, so they come first in the
data segment, in this order (ds53:0000-000D).  The string literals of the
functions follow from ds53:000E.  The queue is a singly linked list that
runs from exitqueue (the oldest change) to exitlast (the newest).
*/
static struct exitupd *freeexits=NULL;  /* ds53:0000 free list of nodes    */
static struct exitupd *exitqueue=NULL;  /* ds53:0004 queued exit changes,  */
                                        /*   oldest first                  */
static struct exitupd *exitlast=NULL;   /* ds53:0008 last node queued      */
static int exitdelay=300;               /* ds53:000C timer ticks for one   */
                                        /*   step of exitupd.delay; the    */
                                        /*   ticks are fast cycles of      */
                                        /*   LJNBKGND, about a second      */
                                        /*   each, so a step is about      */
                                        /*   five minutes (inferred)       */

/*--- prototypes of the file's static functions ----------------------------*/

STATIC struct exitupd *alloc_exit_node(void);
STATIC void free_exit_node(struct exitupd *node);

/*
Takes a node for the exit queue from the free list.  When the free list
is empty (the first time, and again whenever every node of the earlier
blocks is in use), a new block of NEXITNODES nodes is allocated at once
(alczer() clears it) and chained into the free list.  Blocks are never
given back, so the queue can grow without limit while memory lasts.
Returns the node, with its next pointer cleared, or NULL when a new block
could not be allocated.  Called only by add_exit_to_list().
*/
STATIC struct exitupd *            /*   returns a node, or NULL            */
alloc_exit_node(void)              /* take a node from the free list       */
{
     struct exitupd *node;
     int i;

     node=NULL;
#ifdef GCWINNT
     if (freeexits != NULL) {
#else
     if (freeexits == NULL) {
          /* free list empty: allocate a new block of nodes                */
          freeexits=(struct exitupd *)alczer(NEXITNODES
                                             *sizeof(struct exitupd));
          if (freeexits == NULL) {
               /* no memory: there is no node to give                      */
               return(node);
          }
          /* chain every node of the block to the one after it             */
#endif
          node=freeexits;
#ifdef GCWINNT
          freeexits=node->next;
#else
          for (i=1 ; i < NEXITNODES ; i++) {
               node->next=node+1;
               node=node->next;
          }
          /* the last node ends the free list                              */
#endif
          node->next=NULL;
     }
#ifdef GCWINNT
     else {
          freeexits=(struct exitupd *)alczer(NEXITNODES
          *sizeof(struct exitupd));
          if (freeexits != NULL) {
               node=freeexits;
               for (i=1 ; i < NEXITNODES ; i++) {
                    node->next=node+1;
                    node=node->next;
               }
               node->next=NULL;
               node=freeexits;
               freeexits=node->next;
               node->next=NULL;
          }
     }
#else
     /* unhook the first free node from the free list                      */
     node=freeexits;
     /*
     node and freeexits are the same node here, so the pointer built below
     (node's segment, freeexits' offset) is simply freeexits: the statement
     does the same as "freeexits=freeexits->next".  It is written with
     MK_FP/FP_SEG/FP_OFF because that is the form found to compile to the
     original's bytes (17:1172: mov es,[bp-2]; mov bx,[0]); the plain form
     gives a single les.  The node pools of LJNBKGND, LJNPEND and LJNRSTK
     have the same pattern.  (inferred: how the original source wrote it is
     not known)
     */
     freeexits=((struct exitupd *)MK_FP(FP_SEG(node),
                                        FP_OFF(freeexits)))->next;
     node->next=NULL;
#endif
     return(node);
}

/*
Gives a queue node back: it goes to the front of the free list, ready for
the next alloc_exit_node().  A NULL node is ignored.  Called once a queued
change has been dealt with, by background_update_exits().
*/
STATIC void
free_exit_node(                    /* put a node back on the free list     */
struct exitupd *node)              /*   node to give back                  */
{
     if (node != NULL) {
          node->next=freeexits;
          freeexits=node;
     }
}

/*
Deals with the oldest queued exit change.  This is the timer routine that
add_exit_to_list() sets up: my_rtkick() (LJNBKGND) calls it once for every
add_exit_to_list() call, when that call's timer runs out.  It takes no
arguments and returns nothing.

Each call works on the node at the head of the queue, whatever node the
timer was set for.  Every node always has exactly one timer running, so
the number of calls is right, but when changes with different delays are
queued together a change can happen earlier or later than its own delay
asked for (an original quirk, kept).  The head node's delay counts down
by one step.  If some delay is left, the node is queued again at the back
with the smaller delay (which also starts a new timer).
Otherwise the exit is put back the way the map maker set it up, by exit
type (exitpar1s..exitpar3s are the exit's parameters in the room record;
the states are the EXOPEN, EXLOCKED and TRAP_ names above):

  * Trap and Spell Trap: a disarmed trap (TRAP_HURTOFF or TRAP_THROWOFF,
    set by cmd_disarm() in LJNCMDB) is armed again (TRAP_HURT or
    TRAP_THROW).
  * Timed: the exit swaps between open (exitpar3s EXOPEN) and closed
    (exitpar3s EXLOCKED).  The players in the room see the opening or
    closing message (the WCCMSG message in exitpar1s, or a standard
    text), and the exit is queued again for exitpar2s steps, so it keeps
    cycling.
  * Hidden: an exit that was found by searching hides again; an exit
    that is visible but blockable is blocked again (EXF_BLOCKED1 to
    EXF_BLOCKEDn, n = exitpar2s, which may be written negative).
  * Key, Door and Gate: the exit locks again (EXLOCKED) and the room is
    told.  A Key exit keeps its state in exitpar2s, a door or gate in
    exitpar1s (cmd_open() in LJNCMDA shows the three states 0 open, 1
    closed, 2 locked).  An open or closed exit is locked; one that is
    locked already is left alone.
  * Every other exit type has nothing to put back.

Every change marks the room record as changed (changed=1), which makes
the cache save it, so the new state survives.  Finally the head node is
taken off the queue and freed.

Quirks kept from the original:
  * (sic) The delay is a byte (exitupd.delay).  A delay of 0 is counted
    down to 255 and so waits 255 steps, and a delay above 255 is cut to
    its low byte.  The timer is set from the delay as an int, and 300
    times a delay above 109 does not fit in an int (inferred from the
    arithmetic).  A Timed exit whose exitpar2s is 0 would run into this.
  * A Door or Gate with a positive exitpar2s never locks again here
    (see the note at EXIT_DOOR).
*/
void EXPORT
background_update_exits(void)      /* timer: undo the oldest exit change   */
{
     struct exitupd *node;
     struct room *rm;
     struct mudmsg *msg;
#ifndef GCWINNT

#endif
     /* empty queue: nothing to do (each node has its own timer, so this   */
     /* should not happen)                                                 */
     if (exitqueue == NULL) {
          return;
     }
     /* one more step of the delay has passed                              */
     exitqueue->delay--;
     if (exitqueue->delay > 0) {
          /* not yet: queue the change again with the delay that is left   */
          add_exit_to_list(exitqueue->room,exitqueue->map,exitqueue->exit,
                           exitqueue->delay);
     }
     else {
          /* time is up: look at the exit in the room record               */
          rm=get_room_data(exitqueue->room,exitqueue->map);
          if (rm != NULL) {
               switch (rm->exittypes[exitqueue->exit]) {
               case EXIT_NORMAL:
               case EXIT_SPELL:
               case EXIT_ITEM:
               case EXIT_TOLL:
               case EXIT_ACTION:
               case EXIT_MAPCHANGE:
               case EXIT_TEXT:
               case EXIT_REMOTE:
               case EXIT_CLASS:
               case EXIT_RACE:
               case EXIT_LEVEL:
               default:
                    /*
                    Nothing to undo for these exit types.  They are
                    listed ahead of the other cases, together with
                    default, because only that form gives the original's
                    jump table and code (see the notes on this file).
                    The types from EXIT_TICKET to EXIT_ABILITY are not
                    listed and fall under default.
                    */
                    break;
               case EXIT_TRAP:
               case EXIT_SPELLTRAP:
                    /* re-arm a trap that a player disarmed                */
                    switch (rm->exitpar2s[exitqueue->exit]) {
                    case TRAP_HURT:          /* already armed              */
                    case TRAP_THROW:         /* already armed              */
                    case TRAP_HIDDEN:        /* left alone                 */
                    default:
                         break;
                    case TRAP_HURTOFF:       /* disarmed: arm again        */
                         rm->exitpar2s[exitqueue->exit]=TRAP_HURT;
                         rm->changed=1;
                         break;
                    case TRAP_THROWOFF:      /* disarmed: arm again        */
                         rm->exitpar2s[exitqueue->exit]=TRAP_THROW;
                         rm->changed=1;
                         break;
                    }
                    break;
               case EXIT_TIMED:
                    /* the room's own message for this exit, if it has one */
                    msg=get_message_data(rm->exitpar1s[exitqueue->exit]);
                    if (rm->exitpar3s[exitqueue->exit] != EXOPEN) {
                         /* closed: open it                                */
                         rm->exitpar3s[exitqueue->exit]=EXOPEN;
                         rm->changed=1;
                         /* clear the prompt line, switch to white text    */
                         prf(ANSI_CLRLINE ANSI_WHITE);
                         /*
                         The message text is a format string that takes
                         the direction name: msgs[0] is the opening
                         message, msgs[1] the closing one.
                         */
                         if (msg != NULL) {
                              prf(msg->msgs[0],dirnames[exitqueue->exit]);
                         }
                         else {
                              prf("The exit to the %s just opened!",
                                  dirnames[exitqueue->exit]);
                         }
                         prf("\r");
                         /* tell everyone in the room, then show prompts   */
                         tell_room(rm->mapnum,rm->roomnum,-1,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
#ifndef GCWINNT
                         /* and close it again after exitpar2s steps       */
                         add_exit_to_list(rm->roomnum,rm->mapnum,
                                          exitqueue->exit,
                                          rm->exitpar2s[exitqueue->exit]);
#endif
                    }
                    else {
                         /* open: close it                                 */
                         rm->exitpar3s[exitqueue->exit]=EXLOCKED;
                         rm->changed=1;
                         /* clear the prompt line, switch to white text    */
                         prf(ANSI_CLRLINE ANSI_WHITE);
                         if (msg != NULL) {
                              prf(msg->msgs[1],dirnames[exitqueue->exit]);
                         }
                         else {
                              prf("The exit to the %s just closed!",
                                  dirnames[exitqueue->exit]);
                         }
                         prf("\r");
                         /* tell everyone in the room, then show prompts   */
                         tell_room(rm->mapnum,rm->roomnum,-1,-1,TRN_ALWAYS,
                                   TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
#ifndef GCWINNT
                         /* and open it again after exitpar2s steps        */
                         add_exit_to_list(rm->roomnum,rm->mapnum,
                                          exitqueue->exit,
                                          rm->exitpar2s[exitqueue->exit]);
#endif
                    }
#ifdef GCWINNT
                    /* and close it again after exitpar2s steps       */
                    add_exit_to_list(rm->roomnum,rm->mapnum,
                                     exitqueue->exit,
                                     rm->exitpar2s[exitqueue->exit]);
#endif
                    break;
               case EXIT_HIDDEN:
                    /* a hidden exit: go back to the state it started in   */
                    if (rm->exitpar1s[exitqueue->exit]&EXF_VISSEARCHED) {
                         /* found by a search: hidden again, so it must    */
                         /* be searched for once more                      */
                         rm->changed=1;
                         rm->exitpar1s[exitqueue->exit]=EXF_NEEDSEARCH;
                    }
                    else if (rm->exitpar1s[exitqueue->exit]&EXF_VISBLOCKED) {
                         /*
                         Visible but blockable: block it again.  The
                         number of EXF_BLOCKED flags to set together is
                         the size of exitpar2s (a negative number counts
                         like its positive); 0, or anything beyond 10,
                         sets none.  BLOCKED_UPTO(n) is the flags
                         EXF_BLOCKED1 to EXF_BLOCKEDn together.
                         */
                         switch (rm->exitpar2s[exitqueue->exit]) {
                         case 0:             /* no flags to set            */
                         default:
                              break;
                         case -1:
                         case 1:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(1);
                              break;
                         case -2:
                         case 2:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(2);
                              break;
                         case -3:
                         case 3:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(3);
                              break;
                         case -4:
                         case 4:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(4);
                              break;
                         case -5:
                         case 5:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(5);
                              break;
                         case -6:
                         case 6:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(6);
                              break;
                         case -7:
                         case 7:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(7);
                              break;
                         case -8:
                         case 8:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(8);
                              break;
                         case -9:
                         case 9:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(9);
                              break;
                         case -10:
                         case 10:
                              rm->changed=1;
                              rm->exitpar1s[exitqueue->exit]=BLOCKED_UPTO(10);
                              break;
                         }
                    }
                    break;
               case EXIT_KEY:
                    /* a key exit: its state is in exitpar2s; leave it     */
                    /* if it is locked already                             */
                    if (rm->exitpar2s[exitqueue->exit] == EXLOCKED) {
                         break;
                    }
                    /* lock it and tell the room                           */
                    rm->exitpar2s[exitqueue->exit]=EXLOCKED;
                    rm->changed=1;
                    prf(ANSI_CLRLINE ANSI_WHITE);
                    prf("The door to the %s just locked!\r",
                        dirnames[exitqueue->exit]);
                    tell_room(rm->mapnum,rm->roomnum,-1,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    break;
               case EXIT_DOOR:
                    /*
                    A door: its state is in exitpar1s.  Leave it if it
                    is locked already, or if exitpar2s is above zero (so
                    such a door never locks again here; what exitpar2s
                    means for a door is not established, cmd_bash() in
                    LJNCMDA adds it to the chance to break the door).
                    */
                    if (rm->exitpar2s[exitqueue->exit] > 0
                     || rm->exitpar1s[exitqueue->exit] == EXLOCKED) {
                         break;
                    }
                    /* lock it and tell the room                           */
                    rm->exitpar1s[exitqueue->exit]=EXLOCKED;
                    rm->changed=1;
                    prf(ANSI_CLRLINE ANSI_WHITE);
                    prf("The door to the %s just locked!\r",
                        dirnames[exitqueue->exit]);
                    tell_room(rm->mapnum,rm->roomnum,-1,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    break;
               case EXIT_GATE:
                    /* a gate: the same test as for a door, with its own   */
                    /* message                                             */
                    if (rm->exitpar2s[exitqueue->exit] > 0
                     || rm->exitpar1s[exitqueue->exit] == EXLOCKED) {
                         break;
                    }
                    /* lock it and tell the room                           */
                    rm->exitpar1s[exitqueue->exit]=EXLOCKED;
                    rm->changed=1;
                    prf(ANSI_CLRLINE ANSI_WHITE);
                    prf("The gate to the %s just locked!\r",
                        dirnames[exitqueue->exit]);
                    tell_room(rm->mapnum,rm->roomnum,-1,-1,TRN_ALWAYS,
                              TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
                    break;
               }
          }
     }
     /* take the head node off the queue and give it back to the pool      */
     node=exitqueue;
     exitqueue=exitqueue->next;
     free_exit_node(node);
     /* the queue ran empty: there is no last node any more                */
     if (exitqueue == NULL) {
          exitlast=NULL;
     }
}

/*
Queues an exit to be put back the way the map maker set it up after a
delay, and starts the timer for it: after exitdelay timer ticks for each
step of the delay, my_rtkick() calls background_update_exits().  Called
when a player opens or unlocks a door or gate (cmd_open(), or a key in
use_no_target()), bashes it open (open_door_by_force()), picks a lock
(cmd_picklock()), disarms a trap (cmd_disarm()) or finds a hidden exit
by searching (search_for_hidden_exits()); when a room exit action
changes an exit (run_room_exit_action()); and when
preload_and_generate_buffers() resets a room and sets its Timed exits
going.  The callers pass the number of steps to wait: 1 after a disarm
or a search, the exit's own time for a door, gate or key exit (at least
1), exitpar2s for a Timed exit.  Returns nothing; if no queue node can
be had, the change is silently lost and the exit stays as it is.
*/
void EXPORT
add_exit_to_list(                  /* queue a delayed exit change          */
long room,                         /*   room number of the exit's room     */
long map,                          /*   map number of the exit's room      */
int dir,                           /*   the exit (DIR_NORTH..DIR_DOWN)     */
int ticks)                         /*   delay, in steps of exitdelay       */
{
     struct exitupd *node;

     node=alloc_exit_node();
     if (node != NULL) {
          /* fill in the node: which exit, and how many steps to wait      */
          node->next=NULL;
          node->room=room;
          node->map=map;
          node->exit=dir;
          node->delay=ticks;
          /* append it at the back of the queue (oldest first)             */
          if (exitqueue == NULL) {
               exitqueue=node;
          }
          else {
               exitlast->next=node;
          }
          exitlast=node;
          /*
          Start its timer: one step is exitdelay timer ticks.  (The delay
          is worked out as an int, see the quirks in the description of
          background_update_exits().)
          */
          my_rtkick(exitdelay*ticks,background_update_exits);
     }
}
