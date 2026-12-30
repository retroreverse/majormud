/***************************************************************************
 *                                                                         *
 *   LJNMULT.C                                                             *
 *                                                                         *
 *   The "Please be more specific" list.  When a player types a name       *
 *   that matches more than one thing (an item in the inventory or on      *
 *   the floor, a shop item, a player, a monster, an action target), the   *
 *   search routines in LJNUTIL.C and LJNFIND.C call                       *
 *   add_multiple_option() once for every candidate.  The first call       *
 *   puts a heading into the kernel's output buffer (prfbuf); every call   *
 *   adds a "-- name" line.  The command that started the search then      *
 *   calls terminate_multiple_matches() to send the list to the player     *
 *   or throw it away.  execute_input() (LJNPEND.C) calls                  *
 *   reset_multiple_options() before each command so that every command    *
 *   starts with an empty list.                                            *
 *                                                                         *
 *   The list is never kept in a table of its own.  It is simply text      *
 *   that is being built up in prfbuf, the same buffer that all other      *
 *   game text goes through, so the only thing this file has to remember   *
 *   is how many names have been added (nmultopts).  The text is           *
 *   delivered, or dropped, by tell_user() (LJNTELL.C) and clrprf().       *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Number of candidates listed so far for the current command (seg62:0000,
the only variable in this file's data segment).  Zero means the heading
has not been written yet, so the next candidate must start the list with
it.  It is set back to zero by reset_multiple_options() (before every
command) and by terminate_multiple_matches() (when a list is finished).
The name is ours; the original's name does not survive in the DLL.
*/
#ifdef GCWINNT
static int nmultopts=0;            /* candidates listed so far, 0 = none   */
#else
static int nmultopts;              /* candidates listed so far, 0 = none   */
#endif

/*
Empties the list of candidates.  execute_input() (LJNPEND.C) calls this
before it runs each command line, so that a list left over from an
earlier command cannot carry its heading or its count into the next one.
Only the count is reset: the text of an unsent list lives in prfbuf and
is dealt with by terminate_multiple_matches().  Returns nothing.
*/
void EXPORT
reset_multiple_options(void)       /* start a new candidate list           */
{
     /* forget how many names were listed: the next one starts a list */
     nmultopts=0;
}

/*
Adds one candidate to the "Please be more specific" list in prfbuf.  The
name searches (get_item_from_name, get_shop_item_from_name,
get_user_number and the find_ functions of LJNFIND.C: action target,
inventory item, room item, spell in the spellbook) call it for every
thing whose name fits what the player typed (the item, player or
monster name).  The first candidate of a list is preceded by the
heading: the line is wiped (ANSI users only), the heading is shown in
bright red, and the colour is set back to grey for the names that
follow.  Each candidate is then written as "-- name" on a line of its
own.  Nothing is sent here; the caller decides later, by calling
terminate_multiple_matches(), whether the player sees the list.  The
"wipe the line" string is there so that a half-shown prompt does not
stand in front of the heading (its purpose, from the macro's comment in
MAJORMUD.H).

The ANSI_ strings are Galacticomm "if-ANSI" strings: an ANSI user gets
the colour codes, a user without ANSI gets only invisible filler
(space-backspace pairs, purpose inferred), so the heading text itself
is the same for everybody.  A "\r" ends a line in prfbuf.

Returns the number of candidates listed so far, counting this one
(every caller in 1.11p ignores it).  Side effects: appends text to
prfbuf; adds one to nmultopts.
*/
int EXPORT
add_multiple_option(               /* add a "did you mean" line            */
char *name)                        /*   name of the candidate              */
{
     /* first candidate of this command: write the heading */
     if (nmultopts == 0) {
          prf(ANSI_CLRLINE ANSI_LTRED);    /* erase line, then bright red  */
          prf("Please be more specific.  You could have meant any of "
              "these:\r");
          prf(ANSI_GREY);                  /* names in normal grey         */
     }
     /* count this candidate and list it under the heading */
     nmultopts++;
     prf("-- %s\r",name);
     return(nmultopts);
}

/*
Finishes the candidate list of the current command.  The search
routines have already added the candidates with add_multiple_option(),
so by now prfbuf holds the list and the caller knows how many things
matched.  What the callers do with it varies.  The clearest case is
sell_item (LJNUTIL.C, 2:9873-2:987F): when the name matched more than
one item (its count is above 1) it calls this with discard 0, so that
the player is shown the list and the command stops; otherwise it calls
it with discard 1, so that the list is thrown away and the command
carries on.  execute_input (LJNPEND.C) and the action search
(LJNACTS.C) always pass 1: they run a search only to find out whether
something matches, and the player must not see the list.  The commands
of LJNCMDA.C (attack, look, follow, open, ...) use the same two cases
together: after a find_ search, if the search flagged the name as
ambiguous (type&FTT_MULTIPLE) they call this with 0 and stop, and
otherwise with 1 and carry on (CONFIRMED, e.g. LJNCMDA.C lines 169-172).
find_item_in_inventory (LJNFIND.C line 756) calls it with 1 in the
middle of its own search, to drop the inventory candidates collected so
far when a key on the key ring fits the typed name better (the next
candidate then starts a new list with a new heading, because the count
is back at zero).  The remaining callers follow one of these patterns
*(inferred)*.

With discard set (nonzero) the whole of prfbuf is cleared with
clrprf(), which throws the list away without the player seeing it.
With discard zero, prfbuf (the list and anything else waiting in it) is
sent to the current user (usrnum, the player whose command is running)
with tell_user() (LJNTELL.C), which also empties the buffer.  Either
way the count goes back to zero, so the next search starts a new list
with a new heading.

Note that either way it is the whole of prfbuf that is cleared or sent,
not just the list: any text the command had already queued for the
player before the search is thrown away along with the list when
discard is set.

Returns the discard flag as it was passed in, widened to int (why it
returns it is unknown: no caller uses the value).  Side effects: may
send text to the current user; always empties prfbuf (clrprf() or
tell_user() does it) and zeroes nmultopts.
*/
int EXPORT
terminate_multiple_matches(        /* send or discard the candidate list   */
char discard)                      /*   nonzero = discard, 0 = send        */
{
     if (discard) {
          /* nobody should see the list: throw the buffer away */
          clrprf();
     }
     else {
          /* the player has to choose: show the list to them */
          tell_user(usrnum);
     }
     /* either way this list is finished; the next search starts afresh */
     nmultopts=0;
     return(discard);
}
