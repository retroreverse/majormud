/***************************************************************************
 *                                                                         *
 *   LJNGLOB2.C                                                            *
 *                                                                         *
 *   MajorMUD's colour table.  It holds clrtbl[], the colour prefix that   *
 *   the game prints in front of each kind of text (exit lists, the "Also  *
 *   here" list, the prompt, hit points, spell messages, players coming    *
 *   and going, social actions, telepathy, gossip and auctions) for each   *
 *   of the four colour palettes a player can choose with SET PALETTE,     *
 *   and maxclr, the highest row that has colours.  The file has no        *
 *   functions.  LJNTELL's tell_game() and tell_room(), the room display   *
 *   in LJNDISP, the spell messages in LJNSPELL and LJNROOMC, the prompt   *
 *   in LJNPRMPT, the social actions in LJNACTS and telepathy in LJNCMDA   *
 *   read the table; nothing in the module writes it.                      *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Colour prefixes that have no shared ANSI_ name in MAJORMUD.H (they occur
only in this file).  The other ten colours of the table come from the
header's ANSI_ group.  Every prefix is a Galacticomm "if-ANSI" string,
ESC [ [ <ANSI text> | <plain text> ]: users with ANSI get the colour
change, the others get space/backspace pairs that print nothing.
*/
/* bright magenta */
#define ANSI_LTMAGENTA "\x1B[[\x1B[1;35m| \b \b \b \b]"
/* black text on a white background: two if-ANSI strings that the */
/* compiler joins into one literal, with no NUL between them */
#define ANSI_BLKONWHT  "\x1B[[\x1B[0;30m| \b \b \b \b]" \
                       "\x1B[[\x1B[47m| \b \b \b]"
/* background back to black, text colour kept */
#define ANSI_BLKBACK   "\x1B[[\x1B[40m| \b \b \b]"

/*
NOCOLOR is a table entry that sends nothing: an empty string, not a NULL
pointer, so the callers can always hand the entry to prf() or btuxmt().
It has to be written "\0" (two zero bytes), not "".  BC 4.52's merging
of duplicate literals (-d) is a raw search of the literal bytes already
emitted: the first "\0" (row 3, palette 0) finds no 00 00 pair and is
emitted at seg65:0300, right after CYAN's terminator at 02FF; every later
"\0" then finds the pair 02FF-0300 and points at 02FF.  That is exactly
what the original holds.  Written "", every entry would instead point at
the first terminator in the pool (seg65:0296) and the data would differ.
*/
#define NOCOLOR "\0"               /* no colour change (empty string)      */

/*
The colour table, clrtbl[row][palette].  A row is one kind of game text
(named by the COL_ constants in MAJORMUD.H); a column is a colour
palette, the player's choice stored in player.palette (+0x7B4) and set
with SET PALETTE 0-3 ("You will now use colour palette number 0." ...
seg55:2BD9-2C8B).  WCCMMUD.DOC describes the palettes as: 0 medium
brightness, 1 dim, 2 the brightest, 3 a combination of 0 and 1.

The game indexes the table as clrtbl[row][plr->palette] (row*16 plus
palette*4 bytes) and prints the entry just before the text it colours.
tell_game() and tell_room() (LJNTELL, 24:02F5 and 24:0495) take the row
as their colour argument; the room display (LJNDISP), the spell messages
(LJNSPELL, LJNROOMC), the prompt (LJNPRMPT), social actions (LJNACTS)
and telepathy (LJNCMDA) read fixed rows.

Only rows 0-14 are filled.  Rows 15-39 are NULL pointers; nothing reads
them, because tell_game() and tell_room() send a colour only for rows up
to maxclr (14).  The row count 40 is inferred: every reference to the
table addresses it from seg65:0000, maxclr follows at 0280, and nothing
touches 00F0-027F, so the zero tail could be split differently with the
same bytes.  4 is the number of palettes.
*/
char *clrtbl[40][4]={
     /* row 0, COL_EXITS: the "Obvious exits:" label (11:21C0) */
     {ANSI_GREEN,ANSI_BROWN,ANSI_GREEN,ANSI_GREEN},
     /* row 1, COL_ALSOHERE: the "Also here:" label and the full stop */
     /* that ends the list (11:3EB7, 11:4210, 11:437B) */
     {ANSI_MAGENTA,ANSI_GREEN,ANSI_LTMAGENTA,ANSI_MAGENTA},
     /* row 2, COL_PROMPT: the prompt text, also printed after each */
     /* coloured value to return to it (LJNPRMPT, 29:07C0) */
     {ANSI_GREY,ANSI_GREY,ANSI_CYAN,ANSI_CYAN},
     /* row 3, COL_PROMPTVAL: prompt values (mana, and hit points */
     /* above half the maximum) */
     {NOCOLOR,NOCOLOR,ANSI_LTCYAN,ANSI_LTCYAN},
     /* row 4, COL_HPHURT: hit points at half or less, above a quarter */
     {ANSI_WHITE,ANSI_WHITE,ANSI_GREY,ANSI_GREY},
     /* row 5, COL_HPLOW: hit points at a quarter or less */
     {ANSI_LTRED,ANSI_LTRED,ANSI_LTRED,ANSI_LTRED},
     /* row 6, COL_SPELLGEN: messages of "General" spells */
     /* (spell.type SPT_GENERAL; 13:0282, 33:00A9) */
     {ANSI_LTBLUE,ANSI_LTBLUE,ANSI_LTCYAN,ANSI_LTCYAN},
     /* row 7, COL_SPELLOTH: messages of every other spell type */
     /* (attack, poison; 13:02A2, 33:00C9) */
     {ANSI_LTRED,ANSI_LTRED,ANSI_LTRED,ANSI_LTRED},
     /* row 8, COL_HERENAMES: the names listed after "Also here:" */
     /* (11:3EE9, 11:41DC, 11:4279) */
     {ANSI_LTMAGENTA,NOCOLOR,NOCOLOR,ANSI_LTMAGENTA},
     /* row 9, COL_MOVENAME: the name of a player who arrives or */
     /* leaves (move_user, 2:57F6); palette 2 shows it black on white */
     {ANSI_LTRED,ANSI_RED,ANSI_BLKONWHT,ANSI_LTRED},
     /* row 10, COL_LINEEND: the end of that movement line (2:5908); */
     /* palette 2 puts the background back to black here, after the */
     /* row 11 text kept row 9's white background */
     {NOCOLOR,NOCOLOR,ANSI_BLKBACK,NOCOLOR},
     /* row 11, COL_MOVETEXT: " just left to the ...", " walks into */
     /* the room from the ..." (2:58D9, 2:5A1F) */
     {ANSI_GREEN,ANSI_GREEN,NOCOLOR,ANSI_GREEN},
     /* row 12, COL_ACTION: social actions seen in the room (LJNACTS) */
     {ANSI_GREEN,ANSI_GREEN,ANSI_GREEN,ANSI_GREEN},
     /* row 13, COL_TELEPATH: the words of a telepathy, in the */
     /* receiver's palette (cmd_whisper, 19:6B7B) */
     {ANSI_GREY,ANSI_GREY,ANSI_GREY,ANSI_LTCYAN},
     /* row 14, COL_BROADCAST: gossip and auction lines (23:9861, 99C7) */
     {ANSI_MAGENTA,ANSI_CYAN,ANSI_LTMAGENTA,ANSI_LTCYAN},
};                                 /* rows 15-39 are left NULL             */

/*
The highest row that has colours.  tell_game() and tell_room() send
clrtbl[row][palette] only when row <= maxclr (signed compare, 24:02EE and
24:0479), so callers pass TELL_NOCOLOR (0xFF) for an uncoloured message,
and the NULL rows above 14 are never sent.  Nothing in the module changes
it (its only readers are those two compares and 23:390C).  The sysop
broadcast in cmd_sysop, the one that answers "You have spoken.", passes
maxclr+1 as its colour for the same purpose: no colour (23:390C).
*/
int maxclr=14;                     /* last clrtbl row in use               */
