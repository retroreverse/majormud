/***************************************************************************
 *                                                                         *
 *   LJNSPDAT.C                                                            *
 *                                                                         *
 *   MajorMUD private spell-record copies.  The spell cache in LJNBUFF     *
 *   (get_spell_data()) hands out pointers into a small set of shared      *
 *   cache slots, and the next lookup may reuse the slot and overwrite     *
 *   the record.  Code that casts or uses a spell over several steps       *
 *   (LJNSPELL, LJNUSE, LJNACMB, LJNCMDB, LJNSPEC) therefore asks this     *
 *   file for a private 253-byte copy with alloc_get_spell_data() and      *
 *   gives it back with free_spell_data() when it is done.  This matters   *
 *   most when one spell sets off another: an item with a one-time-cast    *
 *   ability, a spell that chains to a second spell or casts one when      *
 *   it ends, or an automatic (autocombat) cast.  Returned copies          *
 *   are kept in a pool and handed out again, so the module does not       *
 *   keep asking the kernel for memory while spells are being cast.        *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
One entry of the pool of spare spell buffers (8 bytes, allocated with
alczer() and never given back).  The pool is a singly linked list.  An
entry either holds a spare buffer or, once that buffer has been handed out
again, a NULL pointer; empty entries stay in the list and are filled again
by the next free_spell_data().  Every entry is therefore either "a spare
buffer waiting" or "empty", and the number of entries equals the most
spell copies that have ever been out at the same time.
*/
struct poolslot {                  /* spell buffer pool entry, 8 bytes     */
     struct spell *spl;            /* +0x00  spare buffer, NULL when empty */
     struct poolslot *next;        /* +0x04  next entry, NULL at the end   */
};

STATIC struct spell *alloc_spell_buffer(void);

/*
The file's only variable (ds78:0000-0003, the whole data segment; the
file has no string literals).  It points at the first pool entry and
starts out NULL (an empty pool: the first spell copy of a session is
always a fresh allocation).  New entries are added at the front.  Only
this file uses it.
*/
#ifdef GCWINNT
static struct poolslot *splpool=NULL; /* pool of spare spell buffers, or NULL */
#else
static struct poolslot *splpool;   /* pool of spare spell buffers, or NULL */
#endif

/*
Hands out an empty spell buffer (253 bytes, the size of a WCCSPELS
record).  A spare buffer that free_spell_data() put back into the pool is
used first: the first pool entry that holds one gives it up and is left
empty.  When the pool has no spare buffer, a new zero-filled one is
allocated with alczer() (which does not return when memory runs out, so
the result is never NULL in practice).  Its only caller is the function
below that makes a spell copy, alloc_get_spell_data(), which then fills
the buffer.  A buffer taken from the pool still holds whatever spell it
held last time; that does not matter, because the caller overwrites all
253 bytes at once.
*/
STATIC struct spell *              /*   returns the buffer                 */
alloc_spell_buffer(void)           /* get a buffer from the pool or memory */
{
     struct poolslot *slot;
     struct spell *spl;

     /* walk the pool from the front, looking for an entry that still */
     /* holds a spare buffer                                           */
     for (slot=splpool ; slot != NULL ; slot=slot->next) {
          if (slot->spl != NULL) {
               /* take the buffer; the entry stays in the pool, now empty, */
               /* so that free_spell_data() can fill it again later         */
               spl=slot->spl;
               slot->spl=NULL;
               return(spl);
          }
     }
     /* no spare buffer anywhere in the pool (or the pool is still empty): */
     /* allocate a fresh, zero-filled one, one spell record in size         */
     spl=(struct spell *)alczer(sizeof(struct spell));
     return(spl);
}

/*
Gives back a spell copy obtained from alloc_get_spell_data() and clears
the caller's pointer.  The buffer is not released: it is parked in the
first empty pool entry, or, when every entry is in use, in a new entry
added at the front of the pool, so that alloc_spell_buffer() can hand it
out again.  Only when not even the 8-byte pool entry can be allocated is
the buffer given back to the kernel with galfree(); since alczer() never
returns NULL (Developer's Guide), that branch cannot actually be taken.
Called by the spell casting code (LJNSPELL), item use (LJNUSE),
auto-combat (LJNACMB), CAST (LJNCMDB) and the special room actions
(LJNSPEC) once they are done with a spell.  Callers use it as
free_spell_data(&spl) straight after the cast, so the pointer they hold
is cleared and cannot be used (or freed) a second time.  Nothing here
checks that *spellp is non-NULL: handing in a NULL pointer would park a
NULL in the pool, which only wastes (or adds) an empty entry (inferred
from the code).  In practice no caller does that: the callers whose code
is in src/ (LJNUSE, LJNACMB, LJNSPEC) only give back a copy that
alloc_get_spell_data() returned and that was not NULL.
*/
void EXPORT
free_spell_data(                   /* return a spell copy to the pool      */
struct spell **spellp)             /*   the caller's pointer; set to NULL  */
{
     struct poolslot *slot;
     struct poolslot *newslot;

     /* walk the pool from the front: park the buffer in the first entry */
     /* that is empty (its spare buffer was handed out again), if any    */
     for (slot=splpool ; slot != NULL ; slot=slot->next) {
          if (slot->spl == NULL) {
               slot->spl=*spellp;
               *spellp=NULL;
               return;
          }
     }
     /* every entry already holds a spare buffer (or the pool is empty): */
     /* grow the pool with a new 8-byte entry at the front               */
     newslot=(struct poolslot *)alczer(sizeof(struct poolslot));
     if (newslot != NULL) {
          newslot->next=splpool;
          splpool=newslot;
          newslot->spl=*spellp;
#ifdef GCWINNT
               *spellp=NULL;
               return;
          }
#else
     }
     else {
          /* no memory for a pool entry: release the buffer itself */
          /* (defensive only: alczer() never returns NULL)          */
#endif
          galfree(*spellp);
#ifdef GCWINNT
          *spellp=NULL;
#else
     }
     /* in every case the caller's pointer is cleared, so the copy cannot */
     /* be used, or given back, a second time                             */
     *spellp=NULL;
#endif
}

/*
Returns a private copy of spell record spellnum, which the caller keeps
while it casts or applies the spell, and must give back with
free_spell_data().  The record is looked up in the shared spell cache of
LJNBUFF (get_spell_data(), 10:4183), whose slots a later lookup may
overwrite, and is copied into a buffer from alloc_spell_buffer().

Called whenever a spell is about to be cast: from an item with a
one-time-cast ability (LJNUSE), by the autocombat repeat (LJNACMB), by the
CAST command (LJNCMDB), by a special room action (LJNSPEC) and inside the
casting code itself (LJNSPELL) for the chained and end-of-spell casts.  In
all of these other spells are looked up while the first one is still being
worked on, which is why the cache pointer is not good enough (inferred
from the callers).

Returns NULL when the spell is not in WCCSPELS: the cache lookup fails
when the Btrieve read in load_spell_into_buffer() (10:40F7) finds no such
record.  Callers should test for NULL; most do, but use_monster_target()
in LJNUSE reads the result without testing it (a preserved defect of that
caller, not of this function).  The second NULL test, on the buffer, is
defensive only: alloc_spell_buffer() always returns one.  The copy is
independent of the cache: changes made to it are not written back to
WCCSPELS (nothing in this file does so; inferred).
*/
struct spell * EXPORT              /*   returns the copy, or NULL          */
alloc_get_spell_data(              /* get a private copy of a spell record */
int spellnum)                      /*   spell number (WCCSPELS key)        */
{
     struct spell *cached;
     struct spell *spl;

     /* find the record in the shared spell cache (NULL: no such spell) */
     cached=get_spell_data(spellnum);
     if (cached != NULL) {
          /* copy the whole 253-byte record into a buffer of our own; the */
          /* copy includes the cache slot's 'modified' flag byte (+0xFB), */
          /* which is never used in the copy (inferred: nothing writes    */
          /* private copies back)                                         */
          spl=alloc_spell_buffer();
          if (spl != NULL) {
               memcpy(spl,cached,sizeof(struct spell));
               return(spl);
          }
     }
     /* unknown spell (or, defensively, no buffer): the caller gets NULL */
     return(NULL);
}
