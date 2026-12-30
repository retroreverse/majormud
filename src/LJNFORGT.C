/***************************************************************************
 *                                                                         *
 *   LJNFORGT.C                                                            *
 *                                                                         *
 *   MajorMUD forget list (the FORGET command).  Every player channel      *
 *   keeps a short list of first names of other players whose invitations  *
 *   and whispers it does not want to receive (ustate[usrnum].forgets;     *
 *   that purpose is inferred from the two places that read the list).     *
 *   FORGET on its own lists the names, FORGET <name> adds a name or, when *
 *   it is already there, takes it off again.  The list lives only in      *
 *   memory: LJNGAME empties it when the player leaves the game or hangs   *
 *   up, and LJNCMDA asks is_user_forgotten() before it delivers an        *
 *   invitation (cmd_invite) or a whisper (cmd_whisper).  List entries     *
 *   are recycled through a private free list instead of being given      *
 *   back to the kernel's memory pool.                                     *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

#define FGTNAMSIZ  11              /* size of forgetent.name: a name must  */
                                   /*   be shorter than this               */
#define FGTMINMAX  20              /* entries always allowed per list; the */
                                   /*   limit is nterms when that is more  */

STATIC void free_forget_node(struct forgetent *node);
STATIC struct forgetent *alloc_forget_node(void);
STATIC void show_forget_list(int usrnum);
STATIC void toggle_forget_user(int usrnum,char *name);

/*
The file's only variable (ds75:0000-0003, the whole data segment before
the string literals at 0004).  Entries taken off a forget list are kept
here, chained through their next pointers, and handed out again by
alloc_forget_node() before any new memory is allocated.  Only this file
uses it.
*/
#ifdef GCWINNT
static struct forgetent *freeforgets=NULL; /* recycled entries, or NULL     */
#else
static struct forgetent *freeforgets;   /* recycled entries, or NULL     */
#endif

/*
Gives a forget-list entry back.  The entry is not returned to the
kernel's memory pool: it is pushed onto the front of this file's free
list (freeforgets), where alloc_forget_node() will find it the next time
a player forgets someone.  The caller must already have unlinked the
entry from the player's list, because this routine overwrites the
entry's next pointer to chain it onto the free list.  Called by
toggle_forget_user() and clear_forget_list().  Changes only freeforgets
and the entry itself; the entry's old name stays in it until reuse.
*/
STATIC void
free_forget_node(                  /* put an entry on the free list        */
struct forgetent *node)            /*   entry no longer in any list        */
{
     /* chain the old free list behind this entry, then make it the head */
     node->next=freeforgets;
     freeforgets=node;
}

/*
Gets an empty forget-list entry: the most recently freed one when the
free list has any, otherwise a new zero-filled block from the kernel
(alczer(), which does not return when memory runs out).  A recycled
entry still holds the old name; only its next pointer is cleared, and
the caller copies the new name over it.  Called only by
toggle_forget_user().  Never returns NULL in practice (see there).
*/
STATIC struct forgetent *          /*   returns the entry                  */
alloc_forget_node(void)            /* take an entry from the free list     */
{
     struct forgetent *node;       /* the entry handed back to the caller  */

     if (freeforgets != NULL) {
          /* reuse: unhook the first entry of the free list */
          node=freeforgets;
          freeforgets=freeforgets->next;
          node->next=NULL;
     }
     else {
          /* nothing to recycle: allocate a fresh 15-byte entry */
          node=(struct forgetent *)alczer(sizeof(struct forgetent));
     }
     return(node);
}

/*
FORGET with no name: shows the player the names on the forget list,
one per line under a heading, or a message saying the list is empty.
Called only by cmd_forget().  Side effects: queues the text with prf()
and sends it to the player at once with tell_user(); nothing is changed.
*/
STATIC void
show_forget_list(                  /* list a player's forgotten names      */
int usrnum)                        /*   channel of the player asking       */
{
     struct forgetent *fe;         /* entry being shown                    */

     /* ustate[] holds one record per channel; start at the first name */
     fe=ustate[usrnum].forgets;
     /* heading, or the "empty" message when there is nothing to show */
     if (fe != NULL) {
          prf("Forgotten Users:\r");
     }
     else {
          prf("You have not forgotten any users.\r");
     }
     /* one line per forgotten first name, newest first */
     while (fe != NULL) {
          prf("%s\r",fe->name);
          fe=fe->next;
     }
     tell_user(usrnum);
}

/*
FORGET <name>: switches one name on or off the player's forget list.
The list is searched for the name (sameas(), so case does not matter).
When it is there, the entry is unlinked and recycled and the player is
told that the name is no longer forgotten.  Otherwise a new entry with the
name is put at the front of the list, unless the list already holds
the maximum number of names: nterms (the number of channels on the
BBS), but never fewer than FGTMINMAX (20).

The name is stored as typed; it is not checked against the player
file, so any text of up to 10 characters (spaces included, since the
FORGET command passes the rest of the input line) can be forgotten.
The command rejects longer text before calling this, which is what
keeps the strcpy() below inside the 11-byte name field.  If no entry
can be had, the function returns without a message; alczer() never
returns NULL (Developer's Guide: it calls memcata() itself), so that
path is only a safety net.  Called only by cmd_forget().  Side effects:
the list and the free list change, one message is queued with prf() and
sent with tell_user() (except on the safety-net path).
*/
STATIC void
toggle_forget_user(                /* add a name to or remove it from list */
int usrnum,                        /*   channel of the player              */
char *name)                        /*   first name to forget or remember   */
{
     struct forgetent **pp;        /* link that points at the entry seen   */
     struct forgetent *node;       /* entry removed or added               */
     int cnt;                      /* entries passed so far                */

     /*
     Walk the list through the links that point at each entry (first the
     list head in ustate, then each entry's next pointer), so that a
     matching entry can be cut out without keeping a "previous" pointer.
     */
     pp=&ustate[usrnum].forgets;
     cnt=0;
     while (*pp != NULL) {
          if (sameas((*pp)->name,name)) {
               /* already forgotten: unlink the entry, recycle it */
               node=*pp;
               *pp=node->next;
               free_forget_node(node);
               /* this message and "You have now forgotten" end in "\n", */
               /* where this file's other messages end in "\r" (as in    */
               /* the original, ds75:005C and ds75:0096)                 */
               prf("You have no longer forgotten %s\n",name);
               tell_user(usrnum);
               return;
          }
          cnt++;
          pp=&(*pp)->next;
     }
     /* not on the list yet: refuse when the list is full */
     if ((nterms > FGTMINMAX ? nterms : FGTMINMAX) <= cnt) {
          prf("Your forget list is too long.\r");
#ifdef GCWINNT
          tell_user(usrnum);
#endif
     }
     else {
          node=alloc_forget_node();
          if (node == NULL) {
               return;                 /* no entry to be had: say nothing */
          }
          /* fill in the name and put the entry at the front of the list */
          strcpy(node->name,name);
          node->next=ustate[usrnum].forgets;
          ustate[usrnum].forgets=node;
          prf("You have now forgotten %s\n",name);
#ifdef GCWINNT
          tell_user(usrnum);
               }
#else
     }
     tell_user(usrnum);
#endif
}

/*
The FORGET command (command table entry CMD_FORGET, called by the
command dispatcher handle_commands() in LJNCMDS at 4:1067).  FORGET
alone lists the forget list; FORGET <name> adds the name to it or
removes it again.  rstrin() first puts the spaces back into the parsed
input; margv[1] points into input[], so it then reads to the end of the
line, spaces included.  A name of 11 characters or more (it would not
fit forgetent.name) is turned down by returning 0 without a message.
handle_commands() passes the result straight back (4:044D, 4:1098) to
execute_input() in LJNPEND, which treats 0 as "not a command" and goes
on with the room's typed exits, the special commands, spell names and
finally speech (src/LJNPEND.C, stages 6 to 11; CONFIRMED for the
hand-over, the later stages were not traced here).  So an over-long name
is probably not rejected with an error but handled like any other text
the player types *(inferred)*.
Returns 1 when the command was handled, 0 when it was not.
*/
int EXPORT
cmd_forget(                        /* FORGET [name] command                */
int usrnum)                        /*   channel of the player              */
{
     int handled;                  /* 1 when the command was dealt with    */

     handled=FALSE;
     /* margc counts the words typed, the command word included */
     if (margc == 1) {
          /* no name given: show the list */
          handled=TRUE;
          show_forget_list(usrnum);
     }
     else {
          /* take everything after FORGET as the name, if it fits */
          rstrin();
          if (strlen(margv[1]) < FGTNAMSIZ) {
               handled=TRUE;
               toggle_forget_user(usrnum,margv[1]);
          }
     }
     return(handled);
}

/*
Empties a player's forget list, recycling every entry through the free
list.  LJNGAME calls it when the player leaves the game
(ljngame_lofrou, 3:7DAE) and when the channel hangs up (ljngame_huprou,
3:7E33), so that the next player on the channel starts with an empty
list: forget lists are never saved.  Side effects: every entry goes to
the free list and the channel's list head is left NULL.
*/
void EXPORT
clear_forget_list(                 /* free a player's whole forget list    */
int usrnum)                        /*   channel whose list is emptied      */
{
     struct forgetent *next;       /* entry after the one being freed      */

     while (ustate[usrnum].forgets != NULL) {
          /* free_forget_node() overwrites the entry's next pointer, so */
          /* remember the rest of the list first, then free the entry   */
          next=ustate[usrnum].forgets->next;
          free_forget_node(ustate[usrnum].forgets);
          /* the remembered entry becomes the new head of the list */
          ustate[usrnum].forgets=next;
     }
}

/*
Has player "usrnum" forgotten player "other"?  Looks for other's first
name on usrnum's forget list.  In LJNCMDA, cmd_invite() (19:5EFE,
19:609C) and cmd_whisper() (19:6B06) ask this with the receiving player
as usrnum and the sender as other, and do not deliver the invitation
or whisper when the answer is yes.  Returns 1 when the name is on the
list, 0 when it is not, when the list is empty, or when get_player()
finds no player record for "other" (it returns NULL, after logging an
internal error, for a channel number outside the valid range).  Read
only: nothing is changed.  The list holds first names (as FORGET stored
them), which is why the comparison is made with the player record's
firstname field and not with the account name.
*/
char EXPORT                        /*   returns 1 if forgotten, else 0     */
is_user_forgotten(                 /* is other on usrnum's forget list?    */
int usrnum,                        /*   channel whose list is searched     */
int other)                         /*   channel of the player looked for   */
{
     struct player *plr;           /* "other"'s player record              */
     struct forgetent *fe;         /* entry being compared                 */

     /* start at the first name of usrnum's list; nothing to do if empty */
     fe=ustate[usrnum].forgets;
     if (fe != NULL) {
          /* fetch the record of the player looked for */
          plr=get_player(other);
          if (plr != NULL) {
               /* compare each forgotten name with other's first name; the */
               /* match ignores case, as sameas() does                     */
               while (fe != NULL) {
                    if (sameas(fe->name,plr->firstname)) {
                         return(TRUE);
                    }
                    fe=fe->next;
               }
          }
     }
     return(FALSE);
}
