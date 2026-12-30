/***************************************************************************
 *                                                                         *
 *   LJNRSTK.C                                                             *
 *                                                                         *
 *   Shop restocking.  Every item slot of a shop (struct shop, up to 20    *
 *   items) has a stock ceiling, a quantity in stock, a restock interval   *
 *   in minutes, a number of copies added per restock and a percent        *
 *   chance that a restock succeeds.  When the module loads its shops      *
 *   (preload_and_generate_buffers in LJNBUFF), check_initiate_restocking  *
 *   puts one "pending restock" node on a list for every slot that         *
 *   restocks over time, due a random number of minutes from now.  The     *
 *   slow background cycle (background_slow in LJNBKGND) calls             *
 *   restock_items, which walks that list, restocks each slot whose time   *
 *   has come and schedules its next restock.  Slots with no interval are  *
 *   topped up once, at load time.  display_all_restocking_required lists  *
 *   the pending restocks for the sysop (room debug info in LJNDISP and    *
 *   the SYSOP command in LJNCMDB).  Gang shops (SHOP_GANG) are never      *
 *   restocked: their slot fields hold the gang's own stock and prices.    *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "bbsutils.h"
#include "majormud.h"

#define RSTKBATCH   60             /* nodes allocated at a time            */
#define MINPERHOUR  60             /* minutes in an hour                   */
#define HOURSPERDAY 24             /* hours in a day                       */
#define MAXLOOPS    1000           /* safety cap on the time-carry loops   */
#define MAXRESTOCK  1000           /* most nodes restock_items() visits    */
#define MAXDISPLAY  2000           /* most nodes listed for the sysop      */
#define PCTMAX      100            /* top of a percent roll (1 to 100)     */
#define SECPERMIN   60             /* seconds in a minute                  */
#define DAYSPERMON  31             /* days a month is assumed to have      */
#define MONPERYEAR  12             /* months in a year                     */
#define TMHOURSHIFT 11             /* packed time: hour sits in bits 15-11 */
#define TMMINSHIFT  5              /* packed time: minute, bits 10-5       */
#define DTYEARSHIFT 9              /* packed date: year, bits 15-9         */
#define DTMONSHIFT  5              /* packed date: month, bits 8-5         */

STATIC struct rstknode *alloc_restock_node(void);
STATIC int schedule_restock_node(struct rstknode *node,int minutes);

/*
The file's variables (data segment seg56).  Both are uninitialised far
pointers (seg56:0000 and 0004); the string literals start at seg56:0008
("Stocking Info for shop %d:\r").
*/
#ifdef GCWINNT
static struct rstknode *rstklist=NULL; /* pending restocks, newest first       */
static struct rstknode *rstkfree=NULL; /* pool of unused nodes                 */
#else
STATIC struct rstknode *rstklist;  /* pending restocks, newest first       */
STATIC struct rstknode *rstkfree;  /* pool of unused nodes                 */
#endif

/*
Takes one unused node from the pool of pending-restock nodes.  The pool is
a singly linked free list (rstkfree).  When it is empty, a block of
RSTKBATCH (60) zeroed nodes is allocated with alczer() and chained
together through their next pointers, node i pointing at node i+1, the
last one at NULL.  The first node is then unlinked from the pool and
returned with its next pointer cleared.  Nothing in the module gives a
node back to the pool: once queued, a node stays on the pending list for
good, and restock_items() reuses it for every later restock of the same
shop slot.  Returns NULL only when alczer() fails, which in practice it
never does: the Developer's Guide says alczer() calls memcata() (a
"not enough memory" stop) instead of returning NULL.  The NULL test is
just defensive.  Called only by check_initiate_restocking().  Side
effects: rstkfree changes; the new node's fields are all zero apart from
what the caller sets.
*/
STATIC struct rstknode *
alloc_restock_node(void)           /* take a node from the free pool       */
{
     struct rstknode *node;
     int i;

     node=NULL;
     if (rstkfree != NULL) {
          /* the pool still has nodes: unlink the first one */
          node=rstkfree;
          rstkfree=rstkfree->next;
          node->next=NULL;
     }
     else {
          /* the pool is empty: allocate a new block of nodes */
          rstkfree=(struct rstknode *)alczer(RSTKBATCH
                                             *sizeof(struct rstknode));
#ifdef GCWINNT
          if (rstkfree != NULL) {
               node=rstkfree;
               for (i=1 ; i < RSTKBATCH ; i++) {
                    node->next=node+1;
                    node=node->next;
               }
               node->next=NULL;
               node=rstkfree;
               rstkfree=node->next;
               node->next=NULL;
#else
          if (rstkfree == NULL) {
               return(node);                      /* NULL: no memory */
#endif
          }
#ifndef GCWINNT
          /* chain the block's nodes into a list, in address order */
          node=rstkfree;
          for (i=1 ; i < RSTKBATCH ; i++) {
               node->next=node+1;
               node=node->next;
          }
          node->next=NULL;
          /*
          Unlink the first node of the new block, as above.  node and
          rstkfree are the same node here, so the pointer built below
          (node's segment, rstkfree's offset) is simply rstkfree: the
          statement does the same as "rstkfree=rstkfree->next".  It is
          written with MK_FP/FP_SEG/FP_OFF because that is the only form
          found that compiles to the original's bytes (20:00A4: mov
          es,[bp-2]; mov bx,[4]).  The same pattern is in the node pools
          of LJNBKGND, LJNEXITS and LJNPEND.  (inferred: how the original
          source wrote it is not known)
          */
          node=rstkfree;
          rstkfree=((struct rstknode *)MK_FP(FP_SEG(node),
                                             FP_OFF(rstkfree)))->next;
          node->next=NULL;
#endif
     }
     return(node);
}

/*
Sets up restocking for one shop when the shops are loaded at start-up
(called for every shop by preload_and_generate_buffers in LJNBUFF, with
the shop's record number).  Gang shops (SHOP_GANG) are skipped: their
slot fields hold the gang's own stock, prices and owner, not restock
settings.  For each of the shop's 20 item slots that sells an item:

  * A slot whose restock interval (regentime) is 0 is topped up once
    now, if it is below its ceiling (maxqty): when a random number from
    1 to 100 is below regenpct (so roughly regenpct percent of the
    time), regennum copies are added to its stock, never beyond the
    ceiling.  A stock already above the ceiling is cut back to it.

  * A slot with an interval gets a pending-restock node.  Its stock is
    first cut back to the ceiling if it is above it.  The first restock
    is due after a random number of minutes between 1 and the interval
    (at least 2 as the upper bound), so that the shops do not all
    restock at the same moment after a restart.  The node goes on the
    front of the pending list (rstklist); restock_items() does the rest.

Whenever a slot's stock changes, the shop's dirty flag is set, which
marks the cached record as modified so that the shop cache (LJNBUFF)
writes it back to WCCSHOPS (inferred from the cache code's use of the
flag).  The result of schedule_restock_node() is not used.

Side effects: shop records change in the cache; rstklist grows by one
node per timed slot (the list is never emptied, so calling this twice
for the same shop would queue every slot twice).  Returns nothing.
*/
void EXPORT
check_initiate_restocking(         /* queue the restocks of one shop       */
long shop)                         /*   shop number (WCCSHOPS key)         */
{
     struct shop *shp;
     struct rstknode *node;
     int i;
     int minutes;

     /* find the shop; unknown shops and gang shops are not restocked */
     shp=get_shop_data(shop);
     if (shp == NULL) {
          return;
     }
     if (shp->type == SHOP_GANG) {
          return;
     }
     for (i=0 ; i < NSHOPITEMS ; i++) {
          /* empty slots (item number 0) have nothing to restock */
          if (shp->items[i] != 0L) {
               if (shp->regentime[i] == 0) {
                    /* no interval: restock once, now */
                    if (shp->qty[i] < shp->maxqty[i]) {
                         /* roll 1-100; below regenpct means success */
                         if (genrdn(1,PCTMAX) < shp->regenpct[i]) {
                              shp->qty[i]+=shp->regennum[i];
                              if (shp->qty[i] > shp->maxqty[i]) {
                                   shp->qty[i]=shp->maxqty[i];
                              }
                              shp->dirty=1;
                         }
                    }
                    else if (shp->qty[i] > shp->maxqty[i]) {
                         /* more in stock than the ceiling allows */
                         shp->qty[i]=shp->maxqty[i];
                         shp->dirty=1;
                    }
               }
               else {
                    /* restocks over time: first cut the stock back to */
                    /* the ceiling if it is above it                   */
                    if (shp->qty[i] > shp->maxqty[i]) {
                         shp->qty[i]=shp->maxqty[i];
                         shp->dirty=1;
                    }
                    /* the first restock is due at a random time within */
                    /* one interval                                     */
                    minutes=genrdn(1,shp->regentime[i] < 2 ? 2
                                                     : shp->regentime[i]);
                    /* queue a node for the slot at the head of the list */
                    node=alloc_restock_node();
                    if (node != NULL) {
                         node->shopnum=shop;      /* which shop       */
                         node->slot=i;                /* which item slot  */
                         node->next=rstklist;
                         rstklist=node;
                         /* set its due date and time */
                         schedule_restock_node(node,minutes);
                    }
               }
          }
     }
}

/*
Restocks the shop slots whose time has come.  Called from the slow
background cycle (background_slow in LJNBKGND).  It walks the pending
list from its head and, for every node whose due date and time have
passed:

  * looks the shop up again.  If the shop is gone or has become a gang
    shop, the node is left alone: it stays due, and is skipped again on
    every later call until the shop is a normal shop once more;
  * if the slot is below its ceiling, restocks it when a random number
    from 1 to 100 is below regenpct (roughly regenpct percent of the
    time): adds regennum copies, never beyond the ceiling, and marks the
    shop dirty so that it is saved;
  * schedules the node's next restock one full interval (regentime
    minutes) from now, whether or not this restock succeeded.

(sic) Only the first MAXRESTOCK (1000) nodes of the list are looked at,
and every call starts again from the head.  With more than 1000 timed
shop slots (for example 60 shops with 20 timed slots each), the slots
queued first, which sit at the end of the list, are never restocked.

The sysop status line shows "restocking shops" (UST_RESTOCK) while it
runs and goes back to idle (UST_IDLE) afterwards.
*/
void EXPORT
restock_items(void)                /* restock the shop slots that are due  */
{
     struct rstknode *node;
#ifdef GCWINNT
     unsigned dnow;
#endif
     unsigned dtoday;
#ifndef GCWINNT
     unsigned dnow;
#endif
     struct shop *shp;
     long cnt;
#ifdef GCWINNT
     dtoday=0;
     dtoday=0;
     dtoday=0;
     dtoday=0;
     dtoday=0;
     cnt=0;
     cnt=0;
     cnt=0;
     cnt=0;
     cnt=0;
#else

#endif
     /* the current date and time, in the packed DOS format */
     dtoday=today();
     dnow=now();
     cnt=0L;
     update_sysop_status(UST_RESTOCK);
     for (node=rstklist ; node != NULL && cnt < MAXRESTOCK ; node=node->next) {
          cnt++;
          /*
          Due when the due date is before today, or is today and the due
          time has been reached.  (The compiler keeps node->duedate in a
          temporary of its own for the second test; that is where the
          extra word in the original's stack frame comes from.)
          */
          if (node->duedate <= dtoday
           && (node->duetime <= dnow || node->duedate < dtoday)) {
               /* the shop must still exist and not be a gang shop */
               shp=get_shop_data(node->shopnum);
               if (shp != NULL && shp->type != SHOP_GANG) {
                    /* below the ceiling: roll 1-100, below regenpct wins */
                    if (shp->qty[node->slot] < shp->maxqty[node->slot]
                     && genrdn(1,PCTMAX) < shp->regenpct[node->slot]) {
                         shp->dirty=1;         /* record must be saved */
                         /* add the copies (regennum is signed: a negative */
                         /* value would remove stock, inferred)            */
                         shp->qty[node->slot]+=shp->regennum[node->slot];
                         /* never more than the ceiling */
                         if (shp->qty[node->slot]
                           > shp->maxqty[node->slot]) {
                              shp->qty[node->slot]=shp->maxqty[node->slot];
                         }
                    }
                    /* the next restock is due one interval from now */
                    schedule_restock_node(node,shp->regentime[node->slot]);
               }
          }
     }
     update_sysop_status(UST_IDLE);
}

/*
Sets a node's due date and time to "now plus the given number of
minutes".  Called by check_initiate_restocking() for the first restock of
a slot (a random number of minutes) and by restock_items() after each
restock (one full interval).  Dates and times are kept in the packed DOS
format that the kernel's today() and now() return:

  date:  bits 15-9 year since 1980, bits 8-5 month (1-12),
         bits 4-0 day of the month (1-31)
  time:  bits 15-11 hour (0-23), bits 10-5 minute (0-59),
         bits 4-0 seconds/2 (dropped here, so the result is on a whole
         minute)

The minutes are split into whole hours and the remaining minutes, which
are added to the clock with a carry into the hour and from the hour into
whole days.  The days are then added to the date with a single carry
from the day into the month and from the month into the year.  The carry
loops stop after MAXLOOPS rounds as a safety cap.  As minutes is an int,
an interval is at most 32767 minutes (about 22 days), so one carry from
the day into the month is enough.

(sic) The day carry assumes every month has 31 days (DAYSPERMON): a
restock due on "April 31st" or "February 30th" is stored with that
impossible date.  It still compares correctly with today() in
restock_items() (a date is compared as a single number), so the restock
just fires on the first real date after it.

(sic) The shop's regentime is unsigned, but arrives here as an int: a
value above 32767 in a shop record is taken as a negative number of
minutes, and the arithmetic below then gives a meaningless due date and
time (the MAXLOOPS cap keeps the carry loops from running away).

Returns the interval in seconds (minutes*60, at least 60); no caller
uses it.  A NULL node returns 1 and changes nothing.  The only side
effect is on the node's duedate and duetime fields.
*/
STATIC int
schedule_restock_node(             /* set when a node is next due          */
struct rstknode *node,             /*   node to schedule                   */
int minutes)                       /*   minutes from now                   */
{
     unsigned datepk,timepk,curmin,days,addmin,year;
#ifdef GCWINNT
     unsigned hour,addhrs,rounds,month,day;
#else
     unsigned hour,addhrs,rounds,month;

#endif
     /* nothing to schedule without a node */
     if (node == NULL) {
          return(1);
     }
     /* today's date and the time of day, packed (see above) */
     datepk=today();
     timepk=now();
     /* split the current time into hours and minutes */
     hour=timepk>>TMHOURSHIFT;                     /* bits 15-11       */
     curmin=(timepk-(hour<<TMHOURSHIFT))>>TMMINSHIFT; /* bits 10-5     */
     /* split the interval into whole hours and the minutes left over */
     addhrs=minutes/MINPERHOUR;
     days=0;
     addmin=minutes-addhrs*MINPERHOUR;
     /* add the minutes, carrying whole hours into the hour */
     rounds=0;
     curmin+=addmin;
     while (curmin > MINPERHOUR-1 && rounds < MAXLOOPS) {
          rounds++;
          curmin-=MINPERHOUR;
          hour++;
     }
     /* add the hours, carrying whole days into the day count */
     rounds=0;
     hour+=addhrs;
     while (hour > HOURSPERDAY-1 && rounds < MAXLOOPS) {
          rounds++;
          hour-=HOURSPERDAY;
          days++;
     }
     /* pack the new time (seconds 0) */
     timepk=(hour<<TMHOURSHIFT)+(curmin<<TMMINSHIFT);
     if (days > 0) {
          /*
          Unpack the date, add the days and carry (see above).  The time
          is already packed into timepk, so the original reused its hour
          variable to hold the day of the month here.  Keep it that way:
          a separate variable would be allocated differently.
          */
          year=datepk>>DTYEARSHIFT;                /* bits 15-9        */
#ifdef GCWINNT
          month=(datepk-(year<<DTYEARSHIFT))>>DTMONSHIFT;
          day=datepk-(year<<DTYEARSHIFT)-(month<<DTMONSHIFT);
          day+=days; /* bits 8-5  */
          /* day of the month */
#else
          month=(datepk-(year<<DTYEARSHIFT))>>DTMONSHIFT; /* bits 8-5  */
          hour=datepk-(year<<DTYEARSHIFT)-(month<<DTMONSHIFT)+days;
                                                   /* day of the month */
#endif
          /* past the 31st: on into the next month */
#ifdef GCWINNT
          if (day > DAYSPERMON) {
                         day-=DAYSPERMON;
#else
          if (hour > DAYSPERMON) {
               hour-=DAYSPERMON;
#endif
               month++;
          }
          /* past December: on into the next year */
          if (month > MONPERYEAR) {
               month-=MONPERYEAR;
               year++;
          }
          /* pack the new date */
#ifdef GCWINNT
          datepk=(year<<DTYEARSHIFT)+(month<<DTMONSHIFT)+day;
#else
          datepk=(year<<DTYEARSHIFT)+(month<<DTMONSHIFT)+hour;
#endif
     }
     /* store the due date and time in the node */
     node->duedate=datepk;
     node->duetime=timepk;
     /* report the interval in seconds, at least one minute */
     if (minutes < 1) {
          minutes=1;
     }
     return(minutes*SECPERMIN);
}

/*
Lists the pending restocks for the sysop: one line per node with the
slot number, the date and time it is due and, when a shop was given,
the number of the item in that slot.  shop selects the shop to list;
0 lists the nodes of every shop (without item numbers).  At most the
first MAXDISPLAY nodes of the list are looked at.  The dates come out
in the kernel's ncedat() form (day first, "European style").  The
Developer's Guide gives the layout as DD-MMM-YY; MBBSEmu produces
DD/MM/YY; the original kernel's exact text has not been checked.  Each
line is sent to the current user with tell_user(); a final line gives the
number of nodes listed ("I2R", items to restock, inferred).  Called from
the room
debug display (display_debug_room_stats in LJNDISP, with the room's shop,
only for shop types 0-10: not for gang shops) and from the SYSOP command
(cmd_sysop in LJNCMDB), where the optional fourth word of the command is
the shop number and no word means 0, every shop.  The sysop status line
shows UST_RESTOCK from here on; this function does not set it back.

The heading line is only put into the output buffer with prf(); it goes
out together with the first listed line, because tell_user() sends the
whole buffer.  When no node matches, nothing is sent and clrprf() is not
called either, so the heading stays in the buffer and is left to the
caller or the kernel (inferred: whether it reaches the sysop then is not
known).  Returns nothing; it changes no stock or date.

The shop and item numbers are longs printed with "%d", which shows
their low 16 bits only; as they are the last arguments, nothing else
is disturbed.
*/
void EXPORT
display_all_restocking_required(   /* list the pending restocks            */
long shop)                         /*   shop number, 0 = every shop        */
{
     struct rstknode *node;
     struct shop *shp;
     long cnt;
     long found;

     shp=NULL;
     cnt=0L;
     found=0L;
     /* the shop record is only needed to show the item numbers */
     if (shop != 0L) {
          shp=get_shop_data(shop);
     }
     update_sysop_status(UST_RESTOCK);
     /* heading, then one line per pending restock of the shop */
     node=rstklist;
     prf("Stocking Info for shop %d:\r",shop);
     while (node != NULL && cnt < MAXDISPLAY) {
          cnt++;
          /* every node when shop is 0, else only that shop's nodes */
          if (shop == 0L || node->shopnum == shop) {
               found++;
               /* slot, due date and due time */
               prf("     [%d] %s %s ",node->slot,ncedat(node->duedate),
                   nctime(node->duetime));
               /* the item sold in the slot, when one shop is listed */
               if (shp != NULL) {
                    prf("(%d)",shp->items[node->slot]);
               }
               /* end the line and send it to the sysop */
               prf("\r");
               tell_user(usrnum);
          }
          node=node->next;
     }
     /* the number of nodes listed (nothing when there were none) */
     if (found > 0L) {
          prf("     Total I2R: %d\r",(int)found);
          tell_user(usrnum);
          clrprf();
     }
}
