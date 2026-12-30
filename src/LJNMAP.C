/***************************************************************************
 *                                                                         *
 *   LJNMAP.C                                                              *
 *                                                                         *
 *   The sysop's area map and a set of database dump routines.             *
 *   printmap() draws an ASCII map of the rooms around a starting room:    *
 *   process_room() walks outward from that room along its eight compass   *
 *   exits (up and down are not drawn), recursing at most nine levels      *
 *   deep, and records each room it reaches in an 18 by 8 grid of map      *
 *   cells; printmap() then prints the grid three text lines per row,      *
 *   with exit lines ('|', '-', '/', '\') between the rooms and a letter   *
 *   for each room's type, or the room numbers instead.  The output goes   *
 *   to the sysop's screen; a sysop command in LJNCMDB.C draws the map     *
 *   around the sysop's own room this way.                                 *
 *   Exits that players cannot normally see stay hidden unless the game    *
 *   runs in developer mode.  The rest of the file writes plain-text       *
 *   listings of the race, class, player, shop, item, spell and monster    *
 *   files; nothing in this build calls those dump routines.               *
 *                                                                         *
 *   The last two functions are the WCCTEXT text-block codec: text         *
 *   blocks are stored with every character shifted up by 0x20, and        *
 *   decode_text_block() undoes that when a block is read for display      *
 *   (LJNBUFF, LJNDISP).  They have nothing to do with the map.  In the    *
 *   DLL they sit between this file's last map or dump function and the    *
 *   first function of LJNMISC1, and neither of them loads a data          *
 *   segment or refers to anything else, so their bytes are the same       *
 *   whichever of the two files holds them.  The order of the relocation   *
 *   records of that code segment decides it: the compiler starts a new    *
 *   code record at the beginning of each file, and LJNMISC1's records     *
 *   begin at 16:1A0E, so these functions are the end of this file.        *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
Size of the sysop map.  The grid is indexed mapcells[x][y], with x
running west to east and y north to south, so the map is at most 18
rooms wide and 8 rooms deep.  process_room() and printmap() both keep
their coordinates inside these limits.
*/
#ifdef GCWINNT
#define MAPWIDTH       8           /* map columns, x = 0..7                */
#define MAPHEIGHT      15          /* map rows, y = 0..14                  */
#else
#define MAPWIDTH       18          /* map columns, x = 0..17               */
#define MAPHEIGHT       8          /* map rows, y = 0..7                   */
#endif

/*
Recursion limit of process_room().  The walk carries on only while the
depth count, read before it is raised, is at most this value, so at most
nine nested calls draw rooms (the first call sees 0, the ninth sees 8).
*/
#define MAXMAPDEPTH     8          /* deepest depth count that is drawn    */

#define TEXTSHIFT      0x20        /* WCCTEXT stores each character + this */
                                   /*   (apparently to scramble the file,  */
                                   /*   inferred)                          */

/*
Character-point scale used by the race listing (calc_tiered_cost() and
calc_race_cp_cost()).  A statistic is charged only for the amount by
which its race minimum falls short of STATBASE, in steps of TIERSIZE
points; each step costs one point more per point than the one before,
up to MAXTIERPRICE.  The meaning of 100 as the level that costs
nothing is inferred from the arithmetic alone.
*/
#define STATBASE      100          /* statistic level that costs nothing   */
#define TIERSIZE       10          /* points charged at one price          */
#define MAXTIERPRICE    4          /* highest price per point              */

/*
The dashed line that ends each entry of a database dump (62 dashes).
All the dumps below end an entry with the same line; the compiler keeps
one copy of the text, so how the original spelled it out in each place
cannot be told.
*/
#define DUMPRULE "------------------------------------------------" \
                 "--------------\n"

/* "ability name (value)" line of the database dumps */
#ifdef GCWINNT
STATIC void dump_ability(FILE *fp,USHORT ability,SHORT value);
#else
STATIC void dump_ability(FILE *fp,int ability,int value);
#endif

/* map grid helpers */
STATIC struct mapcell *get_map_cell(unsigned char x,unsigned char y);
STATIC int clear_map_cells(void);

/* WCCTEXT text-block codec (last two functions of the file) */
STATIC void encode_text_block(struct textblk *tb);

/* database dumps (no caller in this build) */
STATIC int calc_tiered_cost(int points,int mult);
STATIC int calc_race_cp_cost(struct race *race);
STATIC void dump_race_file(char *fname,int summary);
STATIC void dump_class_file(char *fname);
STATIC void dump_player_file(char *fname);
STATIC void dump_shop_file(char *fname);
STATIC void dump_item_file(char *fname,char brief);
STATIC void dump_spell_file(char *fname,char brief);
STATIC void dump_monster_file(char *fname,int mode);

/*
The file's variables.  They are the state of one map drawing and live
in a data segment of their own (the string literals follow them).  No
other file uses them, so all are static.  They are file-wide, not
locals, because the original kept them that way: the order of the
declarations below fixes their place in the data segment, so do not
reorder them.

mapcells is the map grid.  get_map_cell() is the only way into it, and
clear_map_cells() empties it before each drawing.

mapdepth counts how deeply process_room() is nested.  printmap()
expects it to be 0 when a drawing starts; if it is not, an earlier
drawing went wrong, and printmap() tells the sysop so and sets it to 0.

maprm is the room record that process_room() is working on, and mapdir
is its loop counter over the exits.  Nested calls overwrite both, which
is safe because each call finishes using them before it makes its first
recursive call.  (They would fit as locals of process_room(), but as
static locals without initialisers they would sit after mapcells in the
data segment, and the compiled file shows them before it.)

mapnum is the map number printmap() was asked to draw; process_room()
reads every room from that map.

The bytes cannot tell whether the original gave these variables zero
initialisers or none: the compiler places them identically either way.
They are written without initialisers.  mapdir is one byte, so the byte
after it is a gap that the compiler adds to start mapcells on an even
offset.
*/

#ifdef GCWINNT
static int mapdepth=0;             /* process_room() recursion depth       */
#else
static int mapdepth;               /* process_room() recursion depth       */
#endif
static struct room *maprm;         /* room process_room() is filling in    */
static unsigned char mapdir;       /* exit direction being copied (DIR_)   */
static struct mapcell mapcells[MAPWIDTH][MAPHEIGHT]; /* the map grid      */
static unsigned long mapnum;       /* map number of the rooms being drawn  */

/*
Writes one ability line of a database dump: the ability's name and
value, as "  name(value)".  Most abilities are plain numbers, but
ABL_DESCMSG ("Descriptive Message") holds the number of a WCCMSG message
instead of an amount, so for it the three texts of that message (shown
to the actor, the target and the room) are written as well, or a warning
when the message does not exist.

Called by the race, class, item, spell and monster dumps below, once for
each ability slot that is in use.  Returns nothing; its only effect is
the text written to fp.
*/
STATIC void
#ifdef GCWINNT
dump_ability(                      /* write "name(value)" for an ability   */
FILE *fp,                          /*   dump file being written            */
USHORT ability,                       /*   ability number (ABL_)              */
SHORT value)                         /*   ability value                      */
#else
dump_ability(                      /* write "name(value)" for an ability   */
FILE *fp,                          /*   dump file being written            */
int ability,                       /*   ability number (ABL_)              */
int value)                         /*   ability value                      */
#endif
{
     struct mudmsg *msg;
#ifndef GCWINNT

#endif
     /* the ability's name from the table, and its value */
     fprintf(fp,"  %s(%d)\n",abilnames[ability],value);
#ifndef GCWINNT

#endif
     /* abilities that need more than their value explained */
     switch (ability) {
     case ABL_DESCMSG:
          /* the value is a WCCMSG number (signed, so widened to long) */
          msg=get_message_data((long)value);
          if (msg != NULL) {
               fprintf(fp,"   DM1:%s\n   DM2:%s\n   DM3:%s\n",
                       msg->msgs[0],msg->msgs[1],msg->msgs[2]);
          }
          else {
               fprintf(fp,"  ! No messages for this value !\n");
          }
          break;
     }
}

/*
Returns the address of one square of the sysop map grid.  x is the
column (west to east) and y the row (north to south).  The callers
(clear_map_cells(), process_room() and printmap()) keep both inside
MAPWIDTH and MAPHEIGHT; nothing is checked here.  No side effects.
*/
STATIC struct mapcell *            /*   returns the cell's address         */
get_map_cell(                      /* address of map square x,y            */
unsigned char x,                   /*   column, 0..MAPWIDTH-1              */
unsigned char y)                   /*   row, 0..MAPHEIGHT-1                */
{
     return(&mapcells[x][y]);
}

/*
Empties the whole map grid before a new map is drawn: every square is
zeroed, so it has no room number (0 = nothing drawn there), no exits
and no symbol.  Called once by printmap().  Returns 1.

(sic) The function first tests the grid's address against NULL, which
can never fail, because mapcells is an array and not an allocated
pointer; this is probably left over from an earlier version that
allocated the grid, so the "return 0" path is never taken.
*/
STATIC int                         /*   returns 1 (0 never happens)        */
clear_map_cells(void)              /* zero every square of the map grid    */
{
     unsigned char x,y;

     if (mapcells != NULL) {       /* (sic) an array is never NULL         */
          /* zero every square, column by column */
          for (x=0 ; x < MAPWIDTH ; x++) {
               for (y=0 ; y < MAPHEIGHT ; y++) {
                    setmem(get_map_cell(x,y),sizeof(struct mapcell),0);
               }
          }
          return(1);
     }
     return(0);
}

/*
Draws one room into the map grid at column x, row y, and then, by
calling itself, every room reachable from it through its eight compass
exits (up and down cannot be shown on a flat map).  Each neighbour goes
into the adjacent square in the exit's direction: north is y-1, east is
x+1, and so on.  Called by printmap() with the starting room in the
middle of the grid, and by itself for each neighbour.  Returns nothing;
the result is the filled-in grid (mapcells).

A branch of the walk stops when:
  * nine calls are already nested (mapdepth counts the nesting; the
    test uses the count before it is raised, see MAXMAPDEPTH),
  * the square lies outside the grid,
  * the square already holds a room (so loops in the map end here, and
    the first route to reach a square wins),
  * the exit leads nowhere (room 0), or the room cannot be read from
    the map file mapnum (set by printmap()).

The room's exits are copied into the square so that printmap() can draw
the connecting lines.  Exits that a player cannot normally see or use
freely (spell, item, hidden, trap and timed exits) are left out unless
the game runs in developer mode (devmode); remote-action exits are
always left out.  The square's symbol shows the room type: S shop,
A arena, L monster lair, H hotel, C coliseum, and * for any other type.

maprm and mapdir are file variables, not locals, so each nested call
overwrites them; that is safe because they are only used before the
recursive calls begin.
*/
void EXPORT
process_room(                      /* map a room and its neighbours        */
long room,                         /*   room number, 0 = no room           */
signed char x,                     /*   grid column for it                 */
signed char y)                     /*   grid row for it                    */
{
     struct mapcell *cell;

     /*
     Take one more level of nesting (undone at the very end) and carry
     on only within the recursion limit and inside the grid.
     */
#ifdef GCWINNT
     if (mapdepth++ > MAXMAPDEPTH) {
          mapdepth--;
          return;
     }
          if (x < 0 || y < 0 || x >= MAPWIDTH || y >= MAPHEIGHT) {
               mapdepth--;
               return;
          }
#else
     if (mapdepth++ <= MAXMAPDEPTH
      && x >= 0 && y >= 0 && x < MAPWIDTH && y < MAPHEIGHT) {
#endif
          cell=get_map_cell(x,y);
#ifdef GCWINNT
          if (cell->roomnum != 0L) {
               mapdepth--;
               return;
          }
          if (room == 0L) {
               mapdepth--;
               return;
          }
     /* read the room; give up on this branch if it is missing */
     maprm=get_room_data(room,mapnum);
     if (maprm != NULL) {
          /* the square now belongs to this room */
          cell->roomnum=maprm->roomnum;
          /*
          Copy the exits that may be shown on the map, one
          direction at a time (DIR_ order: N S E W NE NW SE SW
          up down).  All ten are copied, but only the eight
          compass exits are followed and drawn.
          */
          for (mapdir=0 ; mapdir < NDIRS ; mapdir++) {
               switch (maprm->exittypes[mapdir]) {
               case EXIT_REMOTE:
                    cell->exits[mapdir]=0L;
                    cell->exittypes[mapdir]=EXIT_NORMAL;
                    break;
               case EXIT_SPELL:
               case EXIT_ITEM:
               case EXIT_HIDDEN:
               case EXIT_TRAP:
               case EXIT_TIMED:
                    if (!devmode) {
                         cell->exits[mapdir]=0L;
                         cell->exittypes[mapdir]=EXIT_NORMAL;
#else
          /* only an empty square (loops end here) and a real exit */
          if (cell->roomnum == 0L && room != 0L) {
               /* read the room; give up on this branch if it is missing */
               maprm=get_room_data(room,mapnum);
               if (maprm != NULL) {
                    /* the square now belongs to this room */
                    cell->roomnum=maprm->roomnum;
                    /*
                    Copy the exits that may be shown on the map, one
                    direction at a time (DIR_ order: N S E W NE NW SE SW
                    up down).  All ten are copied, but only the eight
                    compass exits are followed and drawn.
                    */
                    for (mapdir=0 ; mapdir < NDIRS ; mapdir++) {
                         switch (maprm->exittypes[mapdir]) {
                         case EXIT_SPELL:
                         case EXIT_ITEM:
                         case EXIT_HIDDEN:
                         case EXIT_TRAP:
                         case EXIT_TIMED:
                              /*
                              Secret exits are drawn only in developer
                              mode.  Otherwise they are blanked exactly
                              like remote-action exits: the case label
                              below sits inside this if so that both
                              share one copy of the blanking code, which
                              is how the original is laid out (16:01F7
                              jumps to the copy code at 0227 when devmode
                              is set and falls into 0204 otherwise).
                              */
                              if (!devmode) {
                         case EXIT_REMOTE:
                                   /* not drawn: no exit, a normal type */
                                   cell->exits[mapdir]=0L;
                                   cell->exittypes[mapdir]=EXIT_NORMAL;
                                   break;
                              }
                              /* developer mode: drawn like any exit */
                         default:
                              /* a visible exit: copy it as it is */
                              cell->exits[mapdir]=maprm->exits[mapdir];
                              cell->exittypes[mapdir]=maprm->exittypes[mapdir];
                              break;
                         }
                    }
                    /*
                    The letter that marks the room's type on the map;
                    normal, jail and library rooms all get a '*'.
                    */
                    switch (maprm->type) {
                    case ROOM_SHOP:
                         cell->symbol='S';
                         break;
                    case ROOM_ARENA:
                         cell->symbol='A';
                         break;
                    case ROOM_LAIR:
                         cell->symbol='L';
                         break;
                    case ROOM_HOTEL:
                         cell->symbol='H';
                         break;
                    case ROOM_COLLISEUM:
                         cell->symbol='C';
                         break;
                    case ROOM_NORMAL:
                    default:                /* jail, library, others */
                         cell->symbol='*';
#endif
                         break;
                    }
#ifdef GCWINNT
                    /* developer mode: drawn like any exit */
               default:
                    /* a visible exit: copy it as it is */
                    cell->exits[mapdir]=maprm->exits[mapdir];
                    cell->exittypes[mapdir]=maprm->exittypes[mapdir];
                    break;
#else
                    /*
                    Now follow each compass exit into the neighbouring
                    square, in the order N, NE, E, SE, S, SW, W, NW.  The
                    first room to claim a square keeps it, so this order
                    decides which route the map shows when two meet.
                    (sic) The EXIT_REMOTE tests can never be true,
                    because remote exits were zeroed above; the exit's
                    room number of 0 is what actually stops them.
                    */
                    if (cell->exittypes[DIR_NORTH] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_NORTH],x,y-1);
                    }
                    if (cell->exittypes[DIR_NE] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_NE],x+1,y-1);
                    }
                    if (cell->exittypes[DIR_EAST] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_EAST],x+1,y);
                    }
                    if (cell->exittypes[DIR_SE] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_SE],x+1,y+1);
                    }
                    if (cell->exittypes[DIR_SOUTH] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_SOUTH],x,y+1);
                    }
                    if (cell->exittypes[DIR_SW] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_SW],x-1,y+1);
                    }
                    if (cell->exittypes[DIR_WEST] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_WEST],x-1,y);
                    }
                    if (cell->exittypes[DIR_NW] != EXIT_REMOTE) {
                         process_room(cell->exits[DIR_NW],x-1,y-1);
                    }
#endif
               }
#ifdef GCWINNT
          }
          /*
          The letter that marks the room's type on the map;
          normal, jail and library rooms all get a '*'.
          */
          switch (maprm->type) {
          case ROOM_SHOP:
               cell->symbol='S';
               break;
          case ROOM_ARENA:
               cell->symbol='A';
               break;
          case ROOM_LAIR:
               cell->symbol='L';
               break;
          case ROOM_HOTEL:
               cell->symbol='H';
               break;
          case ROOM_COLLISEUM:
               cell->symbol='C';
               break;
          case ROOM_NORMAL:
          default:                /* jail, library, others */
               cell->symbol='*';
               break;
          }
          /*
          Now follow each compass exit into the neighbouring
          square, in the order N, NE, E, SE, S, SW, W, NW.  The
          first room to claim a square keeps it, so this order
          decides which route the map shows when two meet.
          (sic) The EXIT_REMOTE tests can never be true,
          because remote exits were zeroed above; the exit's
          room number of 0 is what actually stops them.
          */
          if (cell->exittypes[DIR_NORTH] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_NORTH],x,y-1);
          }
          if (cell->exittypes[DIR_NE] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_NE],x+1,y-1);
          }
          if (cell->exittypes[DIR_EAST] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_EAST],x+1,y);
          }
          if (cell->exittypes[DIR_SE] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_SE],x+1,y+1);
          }
          if (cell->exittypes[DIR_SOUTH] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_SOUTH],x,y+1);
          }
          if (cell->exittypes[DIR_SW] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_SW],x-1,y+1);
          }
          if (cell->exittypes[DIR_WEST] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_WEST],x-1,y);
          }
          if (cell->exittypes[DIR_NW] != EXIT_REMOTE) {
               process_room(cell->exits[DIR_NW],x-1,y-1);
#endif
          }
     }
     /* every way out of this call undoes its level of nesting */
     mapdepth--;
}

#ifdef GCWINNT
/*
Draws the sysop's area map around a room and sends it to the current
user (the sysop).  The rooms are collected by process_room(), starting
with the given room in the middle of a width by height grid (at most
MAPWIDTH by MAPHEIGHT; 0 means the largest, and anything larger is cut
down to it).  Each grid row is then printed as three text lines:
  * the top line shows the exits to the north-west, north and
    north-east as '\', '|' and '/';
  * the middle line shows the room itself between its west and east
    exits ('-'): its type letter (see process_room()), or 'X' for the
    starting room, or in numbers mode its room number;
  * the bottom line shows the exits to the south-west, south and
    south-east as '/', '|' and '\'.
Each square is 3 characters wide, or 10 in numbers mode.  Empty squares
print as blanks of the same width.

Side effects: the room file is selected with dfaSetBlk() for the whole
drawing and restored at the end; the map grid, mapnum and mapdepth are
overwritten; the text is queued with prf() and sent to the user with
tell_user().  Returns nothing.

The only caller is the sysop command in LJNCMDB (cmd_sysop at 23:549E),
which passes the sysop's room and map, "ljn$$tmp.map", 0 (letters, not
numbers), 26 and 7.  The map file name is never used (inferred: an
earlier version probably wrote the map to a file), so the map only goes
to the screen; the width of 26 is cut down to MAPWIDTH.
*/
#else
/*
Draws the sysop's area map around a room and sends it to the current
user (the sysop).  The rooms are collected by process_room(), starting
with the given room in the middle of a width by height grid (at most
MAPWIDTH by MAPHEIGHT; 0 means the largest, and anything larger is cut
down to it).  Each grid row is then printed as three text lines:
  * the top line shows the exits to the north-west, north and
    north-east as '\', '|' and '/';
  * the middle line shows the room itself between its west and east
    exits ('-'): its type letter (see process_room()), or 'X' for the
    starting room, or in numbers mode its room number;
  * the bottom line shows the exits to the south-west, south and
    south-east as '/', '|' and '\'.
Each square is 3 characters wide, or 10 in numbers mode.  Empty squares
print as blanks of the same width.

Side effects: the room file is selected with setbtv() for the whole
drawing and restored at the end; the map grid, mapnum and mapdepth are
overwritten; the text is queued with prf() and sent to the user with
tell_user().  Returns nothing.

The only caller is the sysop command in LJNCMDB (cmd_sysop at 23:549E),
which passes the sysop's room and map, "ljn$$tmp.map", 0 (letters, not
numbers), 26 and 7.  The map file name is never used (inferred: an
earlier version probably wrote the map to a file), so the map only goes
to the screen; the width of 26 is cut down to MAPWIDTH.
*/
#endif
void EXPORT
printmap(                          /* draw the sysop map around a room     */
long room,                         /*   room at the centre                 */
long map,                          /*   map number of the rooms            */
char *mapfile,                     /*   file name; never used              */
char numbers,                      /*   1 = show room numbers              */
signed char width,                 /*   grid width, 0 = MAPWIDTH           */
signed char height)                /*   grid height, 0 = MAPHEIGHT         */
{
     struct mapcell *cell;         /* square being printed                 */
     unsigned char y;              /* grid row being printed               */
     unsigned char x;              /* grid column being printed            */
     char cx;                      /* column of the starting room (the     */
     char cy;                      /* middle); cx and cy are plain char    */
                                   /* so that they compare as bytes        */

     /* keep the grid within the map array */
     if (width == 0 || width > MAPWIDTH) {
          width=MAPWIDTH;
     }
     if (height == 0 || height > MAPHEIGHT) {
          height=MAPHEIGHT;
     }
     /* the starting room goes in the middle square */
     cx=width/2;
     cy=height/2;
#ifdef GCWINNT
     /* the rooms are read from the room file; dfaRstBlk() below undoes this */
     dfaSetBlk(roombb);
     if (!clear_map_cells()) {
          dfaRstBlk();
          return;
     }
     else {
#else
     /* the rooms are read from the room file; rstbtv() below undoes this */
     setbtv(roombb);
     if (clear_map_cells()) {
#endif
          /* every process_room() call reads its rooms from this map */
          mapnum=map;
          /*
          A nesting count left over means an earlier drawing went
          wrong: tell the sysop, then start again from zero.
          */
          if (mapdepth != 0) {
               prf("Hmmm.. an error in the recursion!\r");
               tell_user(usrnum);
          }
          mapdepth=0;
          /* fill the grid, starting from the centre */
          process_room(room,cx,cy);
          /* print the grid row by row, three text lines per row */
          for (y=0 ; y < height ; y++) {
               /* top line: north-west, north and north-east exits */
               for (x=0 ; x < width ; x++) {
                    cell=get_map_cell(x,y);
                    prf(numbers ? "%c   %c   %c " : "%c%c%c",
                        cell->exits[DIR_NW] != 0L ? '\\' : ' ',
                        cell->exits[DIR_NORTH] != 0L ? '|' : ' ',
                        cell->exits[DIR_NE] != 0L ? '/' : ' ');
               }
               /* end of the line (the compiler shares this "\n" with */
               /* the end of the text "  %s(%d)\n" in dump_ability())  */
               prf("\n");
               /*
               Middle line: for each square, the west exit, the room
               and the east exit.  The room shows as its type letter, as
               'X' when it is the starting room, or as its number in
               numbers mode.  (sic) In numbers mode only the low word of
               the room number is passed for "%-5d" (hence the cast), so
               room numbers above 65535 show wrongly.
               */
               for (x=0 ; x < width ; x++) {
                    cell=get_map_cell(x,y);
                    if (cell->roomnum != 0L) {
                         prf(numbers ? "%c>%-5d<%c " : "%c%c%c",
                             cell->exits[DIR_WEST] != 0L ? '-' : ' ',
                             numbers ? (int)cell->roomnum
                                     : (cx == x && cy == y ? 'X'
                                                           : cell->symbol),
                             cell->exits[DIR_EAST] != 0L ? '-' : ' ');
                    }
                    else {
                         /* an empty square: blanks as wide as a room */
                         /* (the 3 blanks share the end of the 10)    */
                         prf(numbers ? "          " : "   ");
                    }
               }
               prf("\n");
               /* bottom line: south-west, south and south-east exits */
               for (x=0 ; x < width ; x++) {
                    cell=get_map_cell(x,y);
                    prf(numbers ? "%c   %c   %c " : "%c%c%c",
                        cell->exits[DIR_SW] != 0L ? '/' : ' ',
                        cell->exits[DIR_SOUTH] != 0L ? '|' : ' ',
                        cell->exits[DIR_SE] != 0L ? '\\' : ' ');
               }
               prf("\n");
          }
          /* send the finished map to the sysop */
          tell_user(usrnum);
     }
     /* give back the Btrieve file that was current before the drawing */
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

#ifdef GCWINNT
/*
Database dump routines.  Everything from here to the end of the file
writes a human-readable text listing of one of the game's data files:
races, classes, players, shops, items, spells and known monsters.  They
look like developer or sysop aids; no code in this build calls them, so
nothing a player or sysop does reaches them (inferred from the missing
callers).

All of them have the same shape.  The text file fname is created (an
old file of that name is overwritten) and the game's Btrieve file is
selected with dfaSetBlk(); then every record is read in order of key 0 and
written out as a block of text; finally the text file is closed and
dfaRstBlk() gives back the Btrieve file that was selected before.  The
records are walked with two macros of the kernel's dfaAcqLock():
dfaAcqLOLock() reads the record with the lowest key, and dfaAcqGTLock() reads the
next higher one, using the record just read as the key (key 0 is the
record's first field in all these files, so the record itself serves).
The macros yield 0 when there is no such record, which ends the loop.
There is no error handling: a file that cannot be created is not
noticed.

The race, class, item, spell and monster listings print each record's
ability slots through dump_ability().
*/
#else
/*
Database dump routines.  Everything from here to the end of the file
writes a human-readable text listing of one of the game's data files:
races, classes, players, shops, items, spells and known monsters.  They
look like developer or sysop aids; no code in this build calls them, so
nothing a player or sysop does reaches them (inferred from the missing
callers).

All of them have the same shape.  The text file fname is created (an
old file of that name is overwritten) and the game's Btrieve file is
selected with setbtv(); then every record is read in order of key 0 and
written out as a block of text; finally the text file is closed and
rstbtv() gives back the Btrieve file that was selected before.  The
records are walked with two macros of the kernel's obtbtvl():
alobtvl() reads the record with the lowest key, and agtbtvl() reads the
next higher one, using the record just read as the key (key 0 is the
record's first field in all these files, so the record itself serves).
The macros yield 0 when there is no such record, which ends the loop.
There is no error handling: a file that cannot be created is not
noticed.

The race, class, item, spell and monster listings print each record's
ability slots through dump_ability().
*/
#endif

/*
Character-point cost of a number of points, charged in price tiers: the
first TIERSIZE (10) points cost mult each, the next 10 cost mult+1 each,
and so on, but the price per point never goes above MAXTIERPRICE (4).
The last, partial tier is charged at the price then in force.  For
example, with mult 1, 25 points cost 10*1 + 10*2 + 5*3 = 45.  A negative
number of points gives a negative cost.  Calls itself once per tier.
Used only by calc_race_cp_cost() for the race listing.  Pure
calculation, no side effects.
*/
STATIC int                         /*   returns the cost in points         */
calc_tiered_cost(                  /* tiered character-point cost          */
int points,                        /*   points to charge for               */
int mult)                          /*   cost per point of the first tier   */
{
     int cost;

     /* the price per point never goes above the limit */
     if (mult > MAXTIERPRICE) {
          mult=MAXTIERPRICE;
     }
     if (points > TIERSIZE) {
          /* a full tier at this price, the rest at the next price up */
          cost=mult*TIERSIZE;
          points-=TIERSIZE;
          cost+=calc_tiered_cost(points,mult+1);
     }
     else {
          /* the last (possibly partial) tier */
          cost=points*mult;
     }
     return(cost);
}

/*
Character points a race is worth, judged by its six minimum statistics:
for each statistic, the distance of its minimum below STATBASE (100) is
charged with calc_tiered_cost() starting at 1 point per point, and the
six charges are added up, so the lower the minimums, the higher the
total.  Used only by the summary form of dump_race_file(), which compares
the result with the race's assigned character points.  Pure
calculation, no side effects.
*/
STATIC int                         /*   returns the total cost             */
calc_race_cp_cost(                 /* character-point worth of a race      */
struct race *race)                 /*   the race record                    */
{
     int cost;                     /* running total                        */
     int pts;                      /* one statistic's shortfall from 100   */

     cost=0;
     /*
     Each minimum statistic's shortfall from STATBASE is charged in
     tiers.  pts is a separate variable (inferred from the compiled
     code: each shortfall is worked out before the constant 1 is
     pushed, which a single nested expression would not do).
     */
     pts=STATBASE-race->minint;    /* intellect minimum                    */
     cost+=calc_tiered_cost(pts,1);
     pts=STATBASE-race->minwil;    /* wisdom minimum                       */
     cost+=calc_tiered_cost(pts,1);
     pts=STATBASE-race->minstr;    /* strength minimum                     */
     cost+=calc_tiered_cost(pts,1);
     pts=STATBASE-race->minhea;    /* health minimum                       */
     cost+=calc_tiered_cost(pts,1);
     pts=STATBASE-race->minagi;    /* agility minimum                      */
     cost+=calc_tiered_cost(pts,1);
     pts=STATBASE-race->mincha;    /* charm minimum                        */
     cost+=calc_tiered_cost(pts,1);
     return(cost);
}

/*
Writes a text listing of the race file (WCCRACE) to the file fname, in
race-number order (see the note above on the dump routines).  Nothing in
this build calls it.

With summary 0, each race gets a block: number and name, the six
minimum statistics, energy and restoration values, the ability slots
that are in use (see dump_ability()), and a dashed separator line.
With any other summary value, each race gets one line: its name, its
assigned character points, the points its minimum statistics are worth
(calc_race_cp_cost()) and the difference (worth minus assigned; the
meaning of the "Trnd" heading is not known).

(sic) The race field at +0x46 (basecp, the starting character points)
is printed both as "Percent Exp/Level" in the full block and as
"Asgn. CPS" in the summary; the race's experience percentage (exp,
+0x62) is not printed at all.  The full block evidently meant exp
(inferred).
*/
STATIC void
dump_race_file(                    /* list the race file as text           */
char *fname,                       /*   name of the text file to write     */
int summary)                       /*   0 full listing, else one line each */
{
     int rc;
     FILE *fp;
     int i;
     char shown;
     struct race rac;

     /* create (or overwrite) the listing file and select the race file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(racebb);
#else
     setbtv(racebb);
#endif

     /* every race record on key 0 (the race number), lowest first */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&rac,0) ; rc ; rc=dfaAcqGT(&rac,&rac,0)) {
#else
     for (rc=alobtvl(&rac,0,0) ; rc ; rc=agtbtvl(&rac,&rac,0,0)) {
#endif
          if (!summary) {
               /* the full block: number, name and the statistics */
               shown=0;
               fprintf(fp,"Number:     %-5d  Name:     %-30.30s\n",
                       rac.number,rac.name);
               fprintf(fp,"Intellect:  %-5d  Wisdom:   %-5d  "
                       "Strength: %-5d\n",
                       rac.minint,rac.minwil,rac.minstr);
               fprintf(fp,"Health:     %-5d  Agility:  %-5d  "
                       "Charm:    %-5d\n",
                       rac.minhea,rac.minagi,rac.mincha);
               fprintf(fp,"Max Energy: %-5d  Restored: %-5d "
                       "Percent Exp/Level: %-5d\n",
                       rac.maxenergy,rac.restored,rac.basecp);

               /* the ability slots that are in use, one per line */
               fprintf(fp,"Abilities: \n");
               for (i=0 ; i < NRECABILS ; i++) {
                    if (rac.abilities[i] != 0) {
                         dump_ability(fp,rac.abilities[i],rac.abilvals[i]);
                         shown=1;
                    }
               }
               if (!shown) {
                    fprintf(fp,"  None\n");
               }
               fprintf(fp,DUMPRULE);
          }
          else {
               /*
               The one-line summary: assigned points, the points the
               minimum statistics are worth, and how far apart they are.
               spr() formats each number into one of the kernel's
               rotating buffers, so all three can be used in one call.
               */
               fprintf(fp,"Name: %-20.20s  Asgn. CPS: %3.3s "
                       "Total reqd: %4.4s Trnd: %4.4s\n",
                       rac.name,spr("%d",rac.basecp),
                       spr("%d",calc_race_cp_cost(&rac)),
                       spr("%d",calc_race_cp_cost(&rac)-rac.basecp));
          }
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Writes a text listing of the class file (WCCCLASS) to the file fname,
one block per class, in class-number order (see the note above on the
dump routines): number and name, hit points, attack multiplier, energy
and experience values, magic (magery) group and level, combat value, the
best weapon and armour types the class may use, the ability slots that
are in use and a dashed separator line.  Nothing in this build calls it.
*/
STATIC void
dump_class_file(                   /* list the class file as text          */
char *fname)                       /*   name of the text file to write     */
{
     int rc;
     FILE *fp;
     int i;
     char shown;
     struct class cls;

     /* create (or overwrite) the listing file and select the class file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(classbb);
#else
     setbtv(classbb);
#endif

     /* every class record on key 0 (the class number), lowest first */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&cls,0) ; rc ; rc=dfaAcqGT(&cls,&cls,0)) {
#else
     for (rc=alobtvl(&cls,0,0) ; rc ; rc=agtbtvl(&cls,&cls,0,0)) {
#endif
          shown=0;
          /* the class's numbers, a few to a line */
          fprintf(fp,"Number:     %-5d  Name:         %-30.30s\n",
                  cls.number,cls.name);
          fprintf(fp,"Base HP:    %-5d  HP per level: %-5d  "
                  "Attack Mult:       %-5d\n",
                  cls.basehp,cls.hplevel,cls.attmult);
          fprintf(fp,"Max Energy: %-5d  Restored:     %-5d  "
                  "Percent Exp/Level: %-5d\n",
                  cls.maxenergy,cls.restored,cls.exp);
          fprintf(fp,"Magery Group: %15.15s-%-5d  Combat Value:    %-5d\n",
                  magerytypes[cls.magery],cls.magelvl,cls.combat);
          fprintf(fp,"Max Weapon Type: %15.15s  Max Armour Type: %15.15s\n",
                  weaponclasses[cls.weapon],armourtypes[cls.armour]);

          /* the ability slots that are in use, one per line */
          fprintf(fp,"Abilities: \n");
          for (i=0 ; i < NRECABILS ; i++) {
               if (cls.abilities[i] != 0) {
                    dump_ability(fp,cls.abilities[i],cls.abilvals[i]);
                    shown=1;
               }
          }
          if (!shown) {
               fprintf(fp,"  None\n");
          }
          fprintf(fp,DUMPRULE);
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Writes a text listing of the player file (WCCUSERS) to the file fname,
one block per character, in user-id order (see the note above on the
dump routines): the BBS user-id and the character's first name, race and
class names, experience and level, and a dashed separator line.
Nothing in this build calls it.
*/
STATIC void
dump_player_file(                  /* list the player file as text         */
char *fname)                       /*   name of the text file to write     */
{
     int rc;
     FILE *fp;
     struct player plr;

     /* create (or overwrite) the listing file and select the player file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(userbb);
#else
     setbtv(userbb);
#endif

     /* every character record on key 0 (the user-id), in order */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&plr,0) ; rc ; rc=dfaAcqGT(&plr,&plr,0)) {
#else
     for (rc=alobtvl(&plr,0,0) ; rc ; rc=agtbtvl(&plr,&plr,0,0)) {
#endif
          fprintf(fp,"Userid: %-30.30s  Local Name: %-30.30s\n",
                  plr.userid,plr.firstname);
          fprintf(fp,"Race:   %-30.30s  Class:      %-30.30s\n",
                  get_race_name(plr.race),get_class_name(plr.class));
          fprintf(fp,"Experience: %s  Level: %d\n",l2as(plr.exp),plr.level);
          fprintf(fp,DUMPRULE);
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Writes a text listing of the shop file (WCCSHOPS) to the file fname,
one block per shop, in shop-number order (see the note above on the dump
routines): number and name, the description (its second and third lines
only when they are not empty), the shop type and the range of levels it
trains, its price markup, whether it can be owned and expanded, for
training shops the class they train, and a dashed separator line.
Nothing in this build calls it.  The fields "ownable" and "expandable"
are read nowhere else in the module.
*/
STATIC void
dump_shop_file(                    /* list the shop file as text           */
char *fname)                       /*   name of the text file to write     */
{
     int rc;
     FILE *fp;
     struct shop shp;

     /* create (or overwrite) the listing file and select the shop file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(shopbb);
#else
     setbtv(shopbb);
#endif

     /* every shop record on key 0 (the shop number), lowest first */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&shp,0) ; rc ; rc=dfaAcqGT(&shp,&shp,0)) {
#else
     for (rc=alobtvl(&shp,0,0) ; rc ; rc=agtbtvl(&shp,&shp,0,0)) {
#endif
          /*
          (sic) shp.number is a long but is printed with "%-5d": all
          four bytes are pushed, so "%-5d" shows the low word, and then
          "%-30.30s" takes the high word and the name's offset as its far
          pointer, printing whatever lies there instead of the shop's
          name (the name pointer's own halves are never reached).
          */
          fprintf(fp,"Number:     %-5d  Name:         %-30.30s\n",
                  shp.number,shp.name);

          /* the description, skipping empty second and third lines */
          fprintf(fp,"Desc: %s\n",shp.desc[0]);
          if (strlen(shp.desc[1]) != 0) {
               fprintf(fp,"      %s\n",shp.desc[1]);
          }
          if (strlen(shp.desc[2]) != 0) {
               fprintf(fp,"      %s\n",shp.desc[2]);
          }

          /* type, training levels, markup and the two option flags */
          fprintf(fp,"Shop Type: %-15.15s   Levels: %5d - %-5d\n",
                  shoptypes[shp.type],shp.minlevel,shp.maxlevel);
          fprintf(fp,"Percent Markup: %-5d Ownable: %3.3s  "
                  "Expandable: %3.3s\n",
                  shp.markup,shp.ownable ? "Yes" : "No",
                  shp.expandable ? "Yes" : "No");

          /* a training shop also names the class it trains */
          if (shp.type == SHOP_TRAINING) {
               fprintf(fp,"Class for which Training is allowed: %s\n",
                       get_class_name(shp.trainclass));
          }
          fprintf(fp,DUMPRULE);
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Writes a text listing of the item file (WCCITEMS) to the file fname,
one block per item, in item-number order (see the note above on the dump
routines).  Nothing in this build calls it.

brief chooses the size of each block (0 full, non-zero short):
  0     number and name, the description and hidden description (their
        later lines only when not empty), level, copy limit and copies
        in play, type and default charges, cost, currency and wear
        location, accuracy, damage resistance, armour class, damage
        range, energy, weapon and armour types;
  else  number and name, and one line with type, cost and currency.
Both forms then list the ability slots in use, under an "Abilities:"
heading written only when there is at least one, and end with a dashed
separator line.

(sic) The item type is printed with itemtypes[itm.type], but that name
table has a stray extra entry ("Shield") at index 2, so every type from
2 up shows a wrong name: type 2 shows "Shield" and each later type shows
the name of the type before it.
*/
STATIC void
dump_item_file(                    /* list the item file as text           */
char *fname,                       /*   name of the text file to write     */
char brief)                        /*   0 full blocks, else short ones     */
{
     int rc;
     FILE *fp;
     int i;
     char shown;
     struct item itm;

     /* create (or overwrite) the listing file and select the item file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(itembb);
#else
     setbtv(itembb);
#endif

     /* every item record on key 0 (the item number), lowest first */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&itm,0) ; rc ; rc=dfaAcqGT(&itm,&itm,0)) {
#else
     for (rc=alobtvl(&itm,0,0) ; rc ; rc=agtbtvl(&itm,&itm,0,0)) {
#endif
          shown=0;
          fprintf(fp,"Number:     %-5s  Name:         %-30.30s\n",
                  l2as(itm.number),itm.name);
          if (!brief) {
               /* the description (up to six lines), skipping empty ones */
               fprintf(fp,"Desc: %s\n",itm.desc[0]);
               if (strlen(itm.desc[1]) != 0) {
                    fprintf(fp,"      %s\n",itm.desc[1]);
               }
               if (strlen(itm.desc[2]) != 0) {
                    fprintf(fp,"      %s\n",itm.desc[2]);
               }
               if (strlen(itm.desc[3]) != 0) {
                    fprintf(fp,"      %s\n",itm.desc[3]);
               }
               if (strlen(itm.desc[4]) != 0) {
                    fprintf(fp,"      %s\n",itm.desc[4]);
               }
               if (strlen(itm.desc[5]) != 0) {
                    fprintf(fp,"      %s\n",itm.desc[5]);
               }

               /* the hidden description (up to three lines), shown only */
               /* to players with enough detection (inferred from the     */
               /* item's level field, "detect power to show hiddesc")     */
               fprintf(fp,"Hidden Desc: %s\n",itm.hiddesc[0]);
               if (strlen(itm.hiddesc[1]) != 0) {
                    fprintf(fp,"             %s\n",itm.hiddesc[1]);
               }
               if (strlen(itm.hiddesc[2]) != 0) {
                    fprintf(fp,"             %s\n",itm.hiddesc[2]);
               }

               /* level, limit on copies, type, charges, cost and place; */
               /* (sic) itemtypes[] is shifted from type 2 up            */
               fprintf(fp,"Level: %-5d                Number Allowed: %-5d  "
                       "Active: %-5d\n",
                       itm.level,itm.limit,itm.active);
               fprintf(fp,"Item Type: %-15.15s  Default Charge: %-5d\n",
                       itemtypes[itm.type],itm.charges);
               fprintf(fp,"Cost: %5d %-15.15s  Location Worn: %s\n",
                       itm.cost,currnames[itm.currency],wornlocs[itm.worn]);
          }
          else {
               /* the short form: type and price on one line */
               /* (sic) itemtypes[] is shifted from type 2 up */
               fprintf(fp,"Item Type: %-15.15s  Cost: %5d %-15.15s\n",
                       itemtypes[itm.type],itm.cost,currnames[itm.currency]);
          }
          if (!brief) {
               /* combat values of weapons and armour */
               fprintf(fp,"Accuracy: %-5d          Damage Resistance: %-5d "
                       "Armour Rating: %-5d\n",
                       itm.accuracy,itm.dr,itm.ac);
               fprintf(fp,"Damage: %5d - %-5d        Energy to use: %-5d\n",
                       itm.mindmg,itm.maxdmg,itm.energy);
               fprintf(fp,"Weapon Type: %-15.15s   Armour Type: %-15.15s\n",
                       weapontypes[itm.wpntype],armourtypes[itm.armtype]);
          }

          /* the ability slots in use, with a heading before the first */
          for (i=0 ; i < NITEMABILS ; i++) {
               if (itm.abilities[i] != 0) {
                    if (!shown) {
                         fprintf(fp,"Abilities: \n");
                    }
                    dump_ability(fp,itm.abilities[i],itm.abilvals[i]);
                    shown=1;
               }
          }
          fprintf(fp,DUMPRULE);
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Writes a text listing of the spell file (WCCSPELS) to the file fname,
in spell-number order (see the note above on the dump routines).
Nothing in this build calls it.

brief chooses the size of each entry (0 full, non-zero short):
  0     a block per spell: number, name and command name, the two
        description lines (the second only when not empty), energy and
        minimum level, resist message, resisting statistic and magic
        (magery) group, value range and spell type, target, whether it
        uses the alternate messaging style, its three cast messages
        (WCCMSG), and the ability slots in use under an "Abilities:"
        heading written only when there is at least one;
  else  one line per spell: number, name, level and magery group.
Each entry ends with a dashed separator line.
*/
STATIC void
dump_spell_file(                   /* list the spell file as text          */
char *fname,                       /*   name of the text file to write     */
char brief)                        /*   0 full blocks, else one line each  */
{
     int rc;
     FILE *fp;
     struct mudmsg *msg;
     int i;
     char shown;
     struct spell spl;

     /* create (or overwrite) the listing file and select the spell file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(spellbb);
#else
     setbtv(spellbb);
#endif

     /* every spell record on key 0 (the spell number), lowest first */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&spl,0) ; rc ; rc=dfaAcqGT(&spl,&spl,0)) {
#else
     for (rc=alobtvl(&spl,0,0) ; rc ; rc=agtbtvl(&spl,&spl,0,0)) {
#endif
          shown=0;
          if (brief) {
               /* the short form: one line per spell */
               fprintf(fp,"Number %-5d  Name (%-30.30s) Level %d %s-%d\n",
                       spl.number,spl.name,spl.level,magerytypes[spl.magery],
                       spl.magelvl);
          }
          else {
               /* number, name and the command name it is cast by */
               fprintf(fp,"Number:     %-5d  Name:         %-30.30s (%s)\n",
                       spl.number,spl.name,spl.shortnm);

               /* the description, skipping an empty second line */
               fprintf(fp,"Desc: %s\n",spl.descs[0]);
               if (strlen(spl.descs[1]) != 0) {
                    fprintf(fp,"      %s\n",spl.descs[1]);
               }

               /* casting costs and requirements */
               fprintf(fp,"Energy Used: %-5d  Minimum Level to Use: %-5d\n",
                       spl.energy,spl.level);
               /*
               (sic) spl.resist is a long printed with "%5d": all four
               bytes are pushed, so every conversion after it on this
               line takes the wrong words and the statistic and magery
               names come out as garbage.
               */
               fprintf(fp,"Resist Message: %5d (%-15.15s) "
                       "Magery Group: %-15.15s-%d\n",
                       spl.resist,statnames[spl.resstat],
                       magerytypes[spl.magery],spl.magelvl);

               /* the spell's value range, type and target */
               fprintf(fp,"Min Value: %d  Max Value: %d  Type: %s\n",
                       spl.minval,spl.maxval,spelltypes[spl.type]);
               fprintf(fp,"Target: %s\n",spelltargets[spl.target]);
               if (spl.flags&SPF_ALTMSG) {
                    fprintf(fp,"Using alternate messaging style\n");
               }

               /* the cast messages: to the caster, the target and the room */
               msg=get_message_data(spl.msgnum);
               if (msg != NULL) {
                    fprintf(fp,"M1:%s\nM2:%s\nM3:%s\n",
                            msg->msgs[0],msg->msgs[1],msg->msgs[2]);
               }
               else {
                    fprintf(fp,"No message specified\n");
               }

               /* the ability slots in use, with a heading before the first */
               for (i=0 ; i < NRECABILS ; i++) {
                    if (spl.abilities[i] != 0) {
                         if (!shown) {
                              fprintf(fp,"Abilities: \n");
                         }
                         dump_ability(fp,spl.abilities[i],spl.abilvals[i]);
                         shown=1;
                    }
               }
          }
          fprintf(fp,DUMPRULE);
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Writes a text listing of the known-monster file (WCCKNMSR) to the file
fname, in monster-number order (see the note above on the dump
routines).  Nothing in this build calls it.

mode picks how much is written for each monster:
  0  everything: number and name, type, level, armour, experience, hit
     points, energy, regeneration, population limits, follower type,
     alignment, the ability slots in use and all five attack slots, then
     a dashed separator line;
  1  only the "Number: ... Name: ..." line (any value other than 0 and 2
     does the same);
  2  only the monsters that have spell attacks: their number and name
     and one "Spell" line per spell attack, then the separator.

Several values are printed with "%d" although the record holds them as
longs (level, experience, message numbers); see the (sic) notes in the
code.
*/
STATIC void
dump_monster_file(                 /* list the monster file as text        */
char *fname,                       /*   name of the text file to write     */
int mode)                          /*   0 full, 1 names, 2 spell attacks   */
{
     int rc;
     FILE *fp;
     int i;
     char shown;
     struct monster kmon;

     /* create (or overwrite) the listing file and select the monster file */
     fp=fopen(fname,"wt");
#ifdef GCWINNT
     dfaSetBlk(knmonbb);
#else
     setbtv(knmonbb);
#endif

     /* every monster record on key 0 (the monster number), lowest first */
#ifdef GCWINNT
     for (rc=dfaAcqLO(&kmon,0) ; rc ; rc=dfaAcqGT(&kmon,&kmon,0)) {
#else
     for (rc=alobtvl(&kmon,0,0) ; rc ; rc=agtbtvl(&kmon,&kmon,0,0)) {
#endif
          shown=0;

          /* every mode but 2 starts with the number and name line; */
          /* mode 2 writes it only for a monster with a spell attack  */
          if (mode != 2) {
               fprintf(fp,"Number:     %-5s  Name:         %-30.30s\n",
                       l2as(kmon.number),kmon.name);
          }
          if (mode == 0) {
               /*
               Full listing: the monster's statistics, a few to a line.
               (sic) level and exp are longs printed with "%d": all four
               bytes are pushed, so each "%d" shows only the low word and
               the next "%d" shows the high word, shifting every later
               value on that line by one.  "Turnable" is "Yes" for
               undead monsters (the record's undead flag is the one
               'Kill Dead' affects; that this is what "Turnable" means
               is inferred).
               */
               fprintf(fp,"Type: %-15.15s  Level: %5d Gen Num: %-5d\n",
                       montypes[kmon.montype],kmon.level,kmon.genindex);
               fprintf(fp,"Armour Rating: %-5d Leader Group: %-5d "
                       "Aggressiveness: %-5d\n",
                       kmon.ac,kmon.group,kmon.followpct);
               fprintf(fp,"Exp/Level: %-5d  Max HP: %-5d  "
                       "Max Energy: %-5d  Regen Rate: %-5d\n",
                       kmon.exp,kmon.maxhp,kmon.energy,kmon.hpregen);
               fprintf(fp,"Max Allowed: %-5d  Active: %-5d\n",
                       kmon.maxalive,kmon.curalive);
               fprintf(fp,"Follower: %-10.10s  Turnable: %-3.3s  "
                       "Alignment: %-15.15s\n",
                       followtypes[kmon.grouprole],
                       kmon.undead ? "Yes" : "No",
                       alignments[kmon.alignment]);

               /* the ability slots that are in use, one per line */
               fprintf(fp,"Abilities: \n");
               for (i=0 ; i < NRECABILS ; i++) {
                    if (kmon.abilities[i] != 0) {
                         dump_ability(fp,kmon.abilities[i],
                                      kmon.abilvals[i]);
                         shown=1;
                    }
               }
               if (!shown) {
                    fprintf(fp,"  None\n");
               }

               /*
               All five attack slots, used or not, under a column
               heading.  Each line gives the attack type, then Val1
               (the accuracy, or the spell number for a spell attack),
               the minimum and maximum damage (for a spell attack the
               cast percentage and cast level, going by the field notes
               in MAJORMUD.H), the WCCMSG numbers of the hit, deflect and
               miss messages (MS2..MS4), the energy the attack costs and
               its cumulative percentage chance.  The message numbers
               are longs, cast to int, so only their low words are
               shown.
               */
               shown=0;
               fprintf(fp,"Attacks:\n");
               for (i=0 ; i < NMONATTACKS ; i++) {
                    /*
                    Column heading, written once, before the first slot.
                    (sic) The trailing "%" of "EU %" is not doubled, so
                    fprintf() sees "%\n" as a broken conversion; what it
                    prints there depends on the C library.  ("EU" is
                    energy used; "%" is the chance.)
                    */
                    if (!shown) {
                         fprintf(fp,"Val1 Min Max MS2 MS3 MS4 EU %\n");
                         shown=1;
                    }
                    /* the attack type, padded to seven characters */
                    switch (kmon.atktypes[i]) {
                    case MATK_NORMAL:
                         fprintf(fp,"Normal ");
                         break;
                    case MATK_SPELL:
                         fprintf(fp,"Spell  ");
                         break;
                    case MATK_ROB:
                         fprintf(fp,"Rob    ");
                         break;
                    case MATK_NONE:
                         fprintf(fp,"None   ");
                         break;
                    default:                /* not a known attack type */
                         fprintf(fp,"%2d ????",kmon.atktypes[i]);
                         break;
                    }
                    /* the slot's numbers, in the heading's order (the */
                    /* heading's "Val1 Min Max MS2 MS3 MS4 EU %")        */
                    fprintf(fp,"%d %d %d %d %d %d %d %d\n",
                            kmon.atkaccs[i],kmon.atkmins[i],
                            kmon.atkmaxs[i],(int)kmon.hitmsgs[i],
                            (int)kmon.defmsgs[i],(int)kmon.missmsgs[i],
                            kmon.atkenergies[i],kmon.atkpcts[i]);
               }
               /*
               (sic) shown is always 1 here, because the heading above
               is written in the first pass of the loop, so this "None"
               line can never appear.  (Inferred: the author meant to
               flag slots that are in use.)
               */
               if (!shown) {
                    fprintf(fp,"  None\n");
               }

               /* separator line after each monster */
               fprintf(fp,DUMPRULE);
          }
          else if (mode == 2) {
               /*
               Spell attacks only: the monster's heading is written
               before its first spell attack, so monsters without one
               leave no trace in the file.  (shown is already 0 from the
               top of the loop; the original resets it all the same.)
               */
               shown=0;
               for (i=0 ; i < NMONATTACKS ; i++) {
                    if (kmon.atktypes[i] == MATK_SPELL) {
                         if (!shown) {
                              fprintf(fp,"Number:     %-5s  "
                                      "Name:         %-30.30s\n",
                                      l2as(kmon.number),kmon.name);
                              fprintf(fp,"Attacks:\n");
                              fprintf(fp,"      Val1 Min Max MS2 MS3 "
                                      "MS4 EU %\n");
                              shown=1;
                         }
                         fprintf(fp,"Spell %d %d %d %d %d %d %d %d\n",
                                 kmon.atkaccs[i],kmon.atkmins[i],
                                 kmon.atkmaxs[i],(int)kmon.hitmsgs[i],
                                 (int)kmon.defmsgs[i],
                                 (int)kmon.missmsgs[i],
                                 kmon.atkenergies[i],kmon.atkpcts[i]);
                    }
               }
               /* separator only after a monster that was listed */
               if (shown) {
                    fprintf(fp,DUMPRULE);
               }
          }
     }

     /* close the listing and put back the previous Btrieve file */
     fclose(fp);
#ifdef GCWINNT
     dfaRstBlk();
#else
     rstbtv();
#endif
}

/*
Encodes the text of a WCCTEXT text block for storage: every character of
the text (which starts after the 22-byte record header) is shifted up by
0x20, up to the terminating zero.  This is the exact inverse of the
next function, decode_text_block().  Nothing in this build calls it
(no call, relocation or pushed address refers to 16:1994); it was
probably kept from the code that wrote the WCCTEXT file *(inferred)*.
A NULL block is ignored.
*/
STATIC void
encode_text_block(                 /* shift a text block's text up by 0x20 */
struct textblk *tb)                /*   the text block to encode           */
{
     char *cp;

     /* a missing block is silently ignored */
     if (tb != NULL) {
          /* walk the text and shift every character up */
          for (cp=tb->text ; *cp != '\0' ; cp++) {
               *cp=*cp+TEXTSHIFT;
          }
     }
}

#ifdef GCWINNT
/*
Decodes the text of a WCCTEXT text block after it has been read: every
character of the text is shifted down by 0x20 (the stored form keeps
each character 0x20 higher, see encode_text_block()).  Called in
LJNBUFF by get_text_block(), and in LJNDISP by display_LONG_text() and
by display_LONG_text_to_room().  The block is changed in place; a NULL
block is ignored.
*/
#else
/*
Decodes the text of a WCCTEXT text block after it has been read: every
character of the text is shifted down by 0x20 (the stored form keeps
each character 0x20 higher, see encode_text_block()).  Called in
LJNBUFF by get_text_block(), and in LJNDISP by display_long_text() and
by display_long_text_to_room().  The block is changed in place; a NULL
block is ignored.
*/
#endif
void
decode_text_block(                 /* shift a text block's text down       */
struct textblk *tb)                /*   the text block to decode           */
{
     char *cp;

     /* a missing block is silently ignored */
     if (tb != NULL) {
          /* walk the text and shift every character back down */
          for (cp=tb->text ; *cp != '\0' ; cp++) {
               *cp=*cp-TEXTSHIFT;
          }
     }
}
