/***************************************************************************
 *                                                                         *
 *   LJNTELL.C                                                             *
 *                                                                         *
 *   MajorMUD message delivery.  Every piece of game text a player sees    *
 *   is first formatted into the kernel's prfbuf (prf(), prfmsg()) and     *
 *   then handed to one of the tell_ functions here.  tell_user() sends    *
 *   prfbuf to one channel, choosing between three ways of doing it: a     *
 *   plain transmit for ordinary terminals, a "gentext" dynapak for        *
 *   Worldgroup client/server users, and a split-screen ANSI mode that     *
 *   keeps the user's half-typed input line intact.  tell_group(),         *
 *   tell_gang(), tell_game() and tell_room() send the same prfbuf text    *
 *   to every player on a broadcast channel, in a gang, in the whole       *
 *   game or in one room, with the filters each kind of message needs      *
 *   (gossip and auction switches and rate limits, blindness, message      *
 *   level, colour, prompt).  Nearly every other file of the module calls  *
 *   these functions: tell_room() for what happens in a room (movement,    *
 *   combat, spells, speech), tell_game() for game-wide news, tell_user()  *
 *   for text meant for one player.  The screen set-up and tear-down for   *
 *   the split-screen mode are in LJNSUPP.C (start_screen_mode(),          *
 *   end_screen_mode()); this file only does the output side.              *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "gcspsrv.h"
#include "majormud.h"

#define TELLBUFSZ  10000           /* size of tell_user()'s work buffer    */
#define GTXHDRSIZ  31              /* bytes in front of the text in a      */
                                   /*   "gentext" dynapak (purpose         */
                                   /*   unknown); tell_user() only zeroes  */
                                   /*   the first one                      */
#define GTXPRIO    3               /* senddpk() priority of gentext text   */
#define ESCCHR     '\x1B'          /* the ANSI escape character            */
#define CTRL_A     '\x01'          /* Ctrl-A: see tell_user()              */

/*
The ANSI sequences that tell_user() wraps around split-screen output.  The
game text is shown in a "scrolling region" made of the top 21 screen rows
(rows 1-21), so that the player's input line, on the bottom rows 22-24,
is never scrolled away.  ESC[s saves the cursor, ESC[1;21r sets the
scrolling region, ESC[21;1f moves the cursor to row 21 column 1, ESC[K
erases that line, ESC[22;24r sets the region to rows 22-24 again, ESC[u
puts the cursor back where it was and ESC[0;37;40m is grey on black.
(The meaning of the row numbers is inferred from the sequences; the code
that sets up the split screen when a player enters the game is
start_screen_mode() in LJNSUPP.C, not this file.)  The pairs below only
differ in the erase and the colour reset.
*/

/* start of output: save the cursor, go to row 21 */
#define SCR_OPEN        "\x1B[s\x1B[1;21r" "\x1B[21;1f"

/* the same, and erase row 21 (no partial line is waiting there) */
#define SCR_OPEN_CLEAR  "\x1B[s\x1B[1;21r" "\x1B[21;1f\x1B[K"

/* end of output: input rows again, cursor back */
#define SCR_CLOSE       "\x1B[22;24r\x1B[u"

/* the same, and normal colour (no partial line is waiting) */
#define SCR_CLOSE_RESET "\x1B[22;24r\x1B[u\x1B[0;37;40m"

/*
tell_user()'s work buffer.  For a client/server user it holds the gentext
dynapak value (a 31-byte header, then the text); for a split-screen ANSI
user it collects one output line at a time.  The header is not filled in:
apart from its first byte it keeps zeros, or whatever a split-screen line
left there.  Only this file uses it (seg63:0000, the whole data segment
before the strings).
*/
static char tellbuf[TELLBUFSZ];

/*
Sends the text waiting in prfbuf to every player in the game who is tuned
to one broadcast channel (player.bchannel, see get_user_channel()), except
one terminal, normally the speaker's own (callers pass -1 to leave nobody
out).  Here "channel" is the player's chosen chat channel, while
except_unum is a terminal (line) number.  Used by the JOIN, LEAVE and
BROADCAST commands (cmd_join, cmd_leave, cmd_broadcast).  Each listener
gets the text followed by a fresh prompt.  Returns the number of players
told.

Side effects: prfbuf is emptied when the function ends (clrprf), so the
caller must format the message again before sending anything else.
*/
int EXPORT
tell_group(                        /* tell everyone on a broadcast channel */
char group,                        /*   broadcast channel number           */
int except_unum)                   /*   user number to leave out, or -1    */
{
     int i;
     int cnt;
     char *msgend;
#ifndef GCWINNT

#endif
     cnt=0;                        /* nobody told yet                      */
     /*
     tell_user() resets prfptr to the start of prfbuf when it is done, so
     remember where the message ends and restore that after each listener:
     the same text then goes to the next one.  (prfptr is where the next
     prf() call would append, so it also marks the end of the message.)
     */
     msgend=prfptr;
     /* look at every terminal in turn (i is the terminal number) */
     for (i=0 ; i < nterms ; i++) {
          /* only people who are playing, and not the one left out */
#ifdef GCWINNT
          if (!user_is_in_game(i)) {
               continue;
          }
          if (i == except_unum) {
               continue;
          }
          /* only people tuned to the wanted broadcast channel */
          if (get_user_channel(i) == group) {
               prf_prompt(i);           /* add this listener's prompt */
               tell_user(i);
               prfptr=msgend;           /* drop the prompt again and  */
               *prfptr='\0';            /*   keep only the message    */
               cnt++;
#else
          if (user_is_in_game(i) && i != except_unum) {
               /* only people tuned to the wanted broadcast channel */
               if (get_user_channel(i) == group) {
                    prf_prompt(i);           /* add this listener's prompt */
                    tell_user(i);
                    prfptr=msgend;           /* drop the prompt again and  */
                    *prfptr='\0';            /*   keep only the message    */
                    cnt++;
               }
#endif
          }
     }
     clrprf();                     /* the message has been delivered       */
     return(cnt);
}

/*
Sends the text waiting in prfbuf to every player in the game who belongs
to the named gang (player.gang, compared without regard to case), the
speaker included.  Used by the gang broadcast command (cmd_broadgang), by
joining a gang (join_gang), and by the main input handler
(ljngame_sttrou).  Each listener gets the text followed by a fresh
prompt.  Returns the number of players told.  The unum parameter is not
used: callers pass the speaker's channel, but the speaker is a member of
the gang and is told like everyone else.

Side effects: prfbuf is emptied when the function ends (clrprf).
*/
int EXPORT
tell_gang(                         /* tell every online member of a gang   */
char *gangname,                    /*   gang name                          */
int unum)                          /*   (not used)                         */
{
     int i;
     int cnt;
     char *msgend;
     struct player *plr;
#ifndef GCWINNT

#endif
     cnt=0;                        /* nobody told yet                      */
     msgend=prfptr;                /* end of the message (see tell_group)  */
     /* look at every terminal in turn (i is the terminal number) */
     for (i=0 ; i < nterms ; i++) {
          /* only people who are playing, with a character loaded */
          if (user_is_in_game(i)) {
               plr=get_player(i);
#ifdef GCWINNT
               if (plr != NULL && sameas(plr->gang,gangname)) {
                    prf_prompt(i);
                    tell_user(i);
                    prfptr=msgend;   /* back to the bare message     */
                    *prfptr='\0';
                    cnt++;
#else
               if (plr != NULL) {
                    /* same gang name, ignoring upper and lower case */
                    if (sameas(plr->gang,gangname)) {
                         prf_prompt(i);
                         tell_user(i);
                         prfptr=msgend;   /* back to the bare message     */
                         *prfptr='\0';
                         cnt++;
                    }
#endif
               }
          }
     }
     clrprf();
     return(cnt);
}

/*
Sends the text waiting in prfbuf to every player in the game, except one
channel (usually the player the message is about).  Used for game-wide
news: entrances and exits, gossip, auctions, deaths, sysop notices.  Many
places call it (cmd_gossip, cmd_auction, ljndun, the background updates).

mask is 0 (TGM_ALL) for a message nobody can switch off, or the player
flag that turns this kind of message off (PF_NOENTRYMSG, PF_NOGOSSIP,
PF_NOAUCTION); players who have set that flag are skipped.  Gossip and
auction lines are also rate limited per listener: each listener accepts
at most gossmax gossip lines (auctmax auction lines) per period, and the
counters gosscnt and auctcnt are counted up here (the background cycle
resets them, medium_update_character()).

prompt (TELL_PROMPT) adds each listener's prompt after the message.
sound picks a colour row of clrtbl[]: the code for the listener's palette
is sent first, unless sound is above maxclr (TELL_NOCOLOR).  Returns the
number of players told.

Side effects: the gosscnt or auctcnt counter of each listener who gets a
gossip or auction line goes up by one; prfbuf is emptied (clrprf).
*/
int EXPORT
tell_game(                         /* tell everyone in the game            */
int except_unum,                   /*   user number to leave out, or -1    */
unsigned mask,                     /*   flag that blocks it, or TGM_ALL    */
char prompt,                       /*   follow with the listener's prompt? */
unsigned char sound)               /*   clrtbl[] row, or TELL_NOCOLOR      */
{
     int i;
     int cnt;
     char *msgend;
     struct player *plr;
     char allowed;

     cnt=0;                        /* nobody told yet                      */
     msgend=prfptr;                /* end of the message (see tell_group)  */
     /* everyone in the game but the one left out */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && i != except_unum) {
               plr=get_player(i);
               /* skip listeners who switched this kind of message off */
               if (plr != NULL && !(plr->flags&mask)) {
                    /*
                    Gossip and auctions have a per-listener limit (the
                    point is presumably to stop a flood of lines
                    *(inferred)*); the counters start again each round
                    of medium_update_character().
                    */
                    switch (mask) {
                    case PF_NOGOSSIP:
                         /*
                         Under the gossip limit: count this one in.  (sic)
                         The test is <=, so a listener hears gossmax+1
                         lines per period; it is the original's test.
                         */
                         if (plr->gosscnt <= plr->gossmax) {
                              allowed=TRUE;
                              plr->gosscnt++;
                         }
                         else {
                              allowed=FALSE;
                         }
                         break;
                    case PF_NOAUCTION:
                         /* under the auction limit: count this one in */
                         if (plr->auctcnt <= plr->auctmax) {
                              allowed=TRUE;
                              plr->auctcnt++;
                         }
                         else {
                              allowed=FALSE;
                         }
                         break;
                    default:
                         allowed=TRUE;     /* no limit on other messages  */
                         break;
                    }
                    /* deliver it, with prompt and colour as asked */
                    if (allowed) {
                         if (prompt) {
                              prf_prompt(i);
                         }
                         /* colour code first, in the listener's palette */
                         if (sound <= maxclr) {
                              btuxmt(i,clrtbl[sound][plr->palette]);
                         }
                         tell_user(i);
                         prfptr=msgend;   /* back to the bare message     */
                         *prfptr='\0';
                         cnt++;
                    }
               }
          }
     }
     clrprf();
     return(cnt);
}

/*
Sends the text waiting in prfbuf to every player standing in one room
(map and room number), except up to two channels: typically the player
doing something and the player it is done to, who get their own wording.
This is how nearly every visible event reaches the other people in a room
(movement, combat, spells, actions, speech).

noise says how minor the message is (TRN_ALWAYS, TRN_MEDIUM, TRN_HIGH);
listeners who have set a lower message level (player.msglevel, MLV_) do
not get minor messages.  tell_blind (TRB_ALL) lets blinded players get it
too; otherwise players with ST_BLIND are skipped, because the message
describes something seen.  prompt and sound work as in tell_game().

Returns the number of listeners told who are not hidden.  (Callers such
as the speech code use the count to see whether anybody heard; why hidden
players are left out of it is inferred, not confirmed.)  Hidden listeners
still receive the text.

Side effects: prfbuf is emptied (clrprf).
*/
int EXPORT
#ifdef GCWINNT
tell_room(                         /* tell everyone in one room            */
long map,                          /*   map number of the room             */
long room,                         /*   room number                        */
int except_unum1,                  /*   user number to leave out, or -1    */
int except_unum2,                  /*   another to leave out, or -1        */
char noise,               /*   how minor: TRN_ALWAYS..TRN_HIGH    */
char tell_blind,                   /*   TRB_ALL: blinded players hear it   */
char prompt,                       /*   follow with the listener's prompt? */
unsigned char sound)               /*   clrtbl[] row, or TELL_NOCOLOR      */
#else
tell_room(                         /* tell everyone in one room            */
long map,                          /*   map number of the room             */
long room,                         /*   room number                        */
int except_unum1,                  /*   user number to leave out, or -1    */
int except_unum2,                  /*   another to leave out, or -1        */
unsigned char noise,               /*   how minor: TRN_ALWAYS..TRN_HIGH    */
char tell_blind,                   /*   TRB_ALL: blinded players hear it   */
char prompt,                       /*   follow with the listener's prompt? */
unsigned char sound)               /*   clrtbl[] row, or TELL_NOCOLOR      */
#endif
{
     int i;
#ifdef GCWINNT
     char *msgend;
#endif
     int cnt;
#ifndef GCWINNT
     char *msgend;
#endif
     struct player *plr;
#ifdef GCWINNT
     cnt=0;
     cnt=0;
     cnt=0;
     cnt=0;
#else

#endif
     cnt=0;                        /* nobody told yet                      */
     msgend=prfptr;                /* end of the message (see tell_group)  */
     /* every player in the game except the (up to) two left out */
     for (i=0 ; i < nterms ; i++) {
          if (user_is_in_game(i) && i != except_unum1 && i != except_unum2) {
               plr=get_player(i);
               /*
               The listener must be in the room, able to see it (or the
               message must not depend on sight), and must not have turned
               down messages this minor: a medium message needs the medium
               or high level, a minor one the high level.  (A lower number
               is a higher level: MLV_HIGH is 0.)
               */
               if (plr != NULL
                && plr->room == room && plr->map == map
                && (tell_blind || !(plr->status&ST_BLIND))
                && (noise <= TRN_ALWAYS
                 || (noise <= TRN_MEDIUM && plr->msglevel <= MLV_MEDIUM)
                 || (noise <= TRN_HIGH && plr->msglevel <= MLV_HIGH))) {
                    if (prompt) {
                         prf_prompt(i);
                    }
                    /* colour code first, in the listener's palette */
                    if (sound <= maxclr) {
                         btuxmt(i,clrtbl[sound][plr->palette]);
                    }
                    tell_user(i);
                    prfptr=msgend;        /* back to the bare message     */
                    *prfptr='\0';
                    if (!plr->hidden) {   /* hidden listeners not counted */
                         cnt++;
                    }
               }
          }
     }
     clrprf();
     return(cnt);
}

/*
Prepares game text for a Worldgroup client/server user, in place: a tab
becomes one space, and a backspace removes itself and the character
before it (unless it is at the start of the text).  tell_user() calls it
on prfbuf after stp4cs() has stripped the text for client output.  (The
SDK describes stp4cs() as "strip buffer for C/S output"; the emulator's
version drops every character outside 32-127, in which case there would
be no tabs or backspaces left here.  What the real kernel's version
keeps is not confirmed.)

Nothing is returned.  The text only ever gets shorter or stays as long,
so the buffer cannot overflow.
*/
void EXPORT
cleanup_data_for_cs(               /* resolve tabs and backspaces in text  */
char *text)                        /*   text to clean up (changed in place)*/
{
     char *start;
     char *dst;
#ifdef GCWINNT
     
#else
     char c;
#endif

     start=text;                   /* first character of the result        */
     dst=text;                     /* where the next result byte goes      */
     /* read with text, write the result back with dst (never ahead) */
     while (*text != '\0') {
          /*
          (sic) c is set here and never read: the original assigned it in
          the switch expression, and the default case below uses *text.
          */
#ifdef GCWINNT
          switch (*text) {
#else
          switch (c=*text) {
#endif
          case '\t':
               text++;
               *dst++=' ';         /* a tab is just one space              */
               break;
          case '\b':
               if (dst > start) {      /* rub out the last character      */
                    text++;
                    dst--;
                    *dst='\0';
               }
               else {
                    text++;            /* nothing to rub out: drop it     */
               }
               break;
          default:
               /*
               Any other character is kept.  (Written as *text, the same
               byte as c; the compiler reuses c for it.)
               */
               *dst++=*text;
               text++;
               break;
          }
     }
     *dst='\0';                    /* end the shortened text               */
}

/*
Sends the text waiting in prfbuf to one channel, then empties prfbuf.
Every message of the game ends up here, directly or through the other
tell_ functions.  There are three ways out:

1. A Worldgroup client/server user (ISGCSU) gets the text as a "gentext"
   dynapak (a named data packet that the kernel sends to a client program;
   see GCSPSRV.H) addressed to this module's agent ("WCCMMUD"; the agent
   side is in LJNMISC4.C), cleaned up with stp4cs() and
   cleanup_data_for_cs().  It is only sent while the channel's
   uflags[].ingame code is one of the known values.

2. A player who has the split-screen setting (PF_SPLITSCREEN) gets the
   text through an ANSI scrolling region: the top 21 lines show the game,
   while the bottom lines keep the player's input line undisturbed.  The
   text is rebuilt line by line in tellbuf: if-ANSI strings keep their
   ANSI part, cursor-left and erase-line sequences (ESC ... D, ESC ... K)
   are dropped, and every line is written at the column where the last
   partial line stopped (ustate[].echocol).  Nothing in 1.11p sets
   PF_SPLITSCREEN, so this path is normally unused.

3. Everyone else gets prfbuf as it is (btuxmt()).

Called from everywhere in the game, and by the tell_ functions above for
each listener.  Always returns 0.  Side effects: prfbuf is emptied
(prfptr goes back to its start); on the split-screen path
ustate[unum].echocol is updated; characters may be sent to the channel.
*/
int EXPORT
tell_user(                         /* send prfbuf to one channel           */
int unum)                          /*   channel number                     */
{
     struct player *plr;
     int src;
     int dst;
     int len;
     char inifansi;
     char inesc;
     char colbuf[8];
     unsigned char ctlcnt;
     unsigned char escpos;
     int started;
#ifdef GCWINNT
     struct flddef *fda=NULL;
#endif

     tellbuf[0]='\0';              /* first byte of the gentext header     */
#ifdef GCWINNT
     if (usroff(unum)->flags&ISGCSU) {
#else
     if (user[unum].flags&ISGCSU) {
#endif
          /*
          Client/server user: build the dynapak name (this system, our
          agent, the user's ID, suffix "gentext") and send the cleaned-up
          text behind the 31-byte header as its value.
          */
          setmem(namtmp,sizeof(struct saunam),0);   /* clear the name     */
          stzcpy(namtmp->sysid,msysid,SIDSIZ);      /* this system        */
          stzcpy(namtmp->appid,"WCCMMUD",AIDSIZ);   /* this module        */
          namtmp->flags=0;                          /* neither file nor   */
                                                    /*   client-local     */
          stp4cs(prfbuf);                  /* strip the text for the C/S  */
          stzcpy(namtmp->suffix,"gentext",SFXSIZ);
          cleanup_data_for_cs(prfbuf);     /* tabs and backspaces         */
          /* copy the text in behind the 31-byte header: the dynapak value */
          c2bcpy(tellbuf+GTXHDRSIZ,prfbuf,strlen(prfbuf));
          /* address it to this channel's user (login ID) */
          stzcpy(namtmp->usrid,uacoff(unum)->userid,UIDSIZ);
          /*
          Send only to a channel whose progress code is one of the three
          defined ones: outside the game, in the module or in the realm.
          Any other code gets nothing (no such code is known to be set,
          so the test probably never stops a message *(inferred)*).
          */
          switch (uflags[unum].ingame) {
          case UIG_OUTSIDE:
          case UIG_MODULE:
          case UIG_REALM:
#ifdef GCWINNT
               senddpk(unum,"WCCMMUD",GTXPRIO,namtmp,
                       strlen(prfbuf)+GTXHDRSIZ,tellbuf,fda);
                       break;
                       case UIG_VTMODULE:
                       case UIG_VTREALM:
                       /* a client/server terminal window */
                       if (bbsvernum == 2 && vtmsndok(unum)) {
                            vtmsend(uflags[unum].vtsrcid,strlen(prfbuf),prfbuf);
                                           }
                                           break;
                                      }
                                      prfptr=prfbuf;                /* prfbuf is empty again                */
#else
               senddpk(unum,"WCCMMUD",GTXPRIO,namtmp,
                       strlen(prfbuf)+GTXHDRSIZ,tellbuf);
               break;
          }
#endif
     }
     else {
          plr=get_player(unum);
          if (plr != NULL && (plr->flags&PF_SPLITSCREEN)
           && user_is_in_game(unum)) {
               /* split-screen ANSI output, rebuilt in tellbuf */
               inifansi=FALSE;     /* skipping an if-ANSI "|plain]" part   */
               inesc=FALSE;        /* inside an escape sequence            */
               ctlcnt=0;           /* invisible characters in this line    */
               escpos=0;           /* where the last escape sequence began */
               started=FALSE;      /* scrolling region set up yet?         */
               len=strlen(prfbuf);
               if (len != 0) {
                    dst=0;         /* length of the line built in tellbuf  */
                    /* go through prfbuf one character at a time */
                    for (src=0 ; src < len ; src++) {
                         /*
                         An if-ANSI string reads  ESC [ [ <ansi> | <plain> ]
                         for the kernel to pick one half.  This output is
                         ANSI, so the plain half is skipped.
                         */
                         if (inifansi && prfbuf[src] == '|') {
                              /* skip the plain-text part up to the ']' */
                              while (prfbuf[src] != ']' && src < len) {
                                   src++;
                              }
                              inifansi=FALSE;
                         }
                         else {
                              tellbuf[dst++]=prfbuf[src];  /* keep it     */
                              if (inesc) {
                                   ctlcnt++;   /* part of an escape code  */
                                   /* a letter ends the escape sequence */
                                   if ((prfbuf[src] >= 'A'
                                     && prfbuf[src] <= 'Z')
                                    || (prfbuf[src] >= 'a'
                                     && prfbuf[src] <= 'z')) {
                                        inesc=FALSE;
                                        /*
                                        Cursor left (D) and erase line (K)
                                        would break the scrolling region:
                                        take the whole sequence out again.
                                        With text already waiting on the
                                        line (echocol > 0) the column
                                        also starts again from 0, since
                                        such a sequence meant "begin a
                                        new line" (purpose inferred).
                                        */
                                        if (ustate[unum].echocol == 0) {
                                             if (prfbuf[src] == 'D'
                                              || prfbuf[src] == 'K') {
                                                  ctlcnt-=dst-escpos;
                                                  dst=escpos;
                                             }
                                        }
#ifdef GCWINNT
                                        else if (prfbuf[src] == 'D') {
                                             ctlcnt-=dst-escpos;
                                             dst=escpos;
                                             ustate[unum].echocol=0;
                                        }
                                        else if (prfbuf[src] == 'K') {
#else
                                        else if (prfbuf[src] == 'D'
                                              || prfbuf[src] == 'K') {
#endif
                                             ctlcnt-=dst-escpos;
                                             dst=escpos;
                                             ustate[unum].echocol=0;
                                        }
                                   }
                              }
                              if (prfbuf[src] == ESCCHR) {
                                   /* an escape sequence begins */
                                   inesc=TRUE;
                                   escpos=dst-1;   /* where ESC went      */
                                   ctlcnt++;
                                   /*
                                   Look ahead only when a whole if-ANSI
                                   opener, ESC [ [ ESC [ (5 characters),
                                   could still follow.
                                   */
                                   if (src+4 < len) {
                                        if (prfbuf[++src] == '['
                                         && prfbuf[src+1] == '[') {
                                             /*
                                             ESC [ [ ESC [ opens an
                                             if-ANSI string.  Keep one
                                             '[' (the output is then
                                             ESC [ <ansi>) and skip the
                                             next two characters, the
                                             inner ESC [ (inferred); the
                                             '|' that follows the ANSI
                                             part then drops the plain
                                             part.
                                             */
                                             src++;
                                             tellbuf[dst++]=prfbuf[src];
                                             ctlcnt++;
                                             src+=2;
                                             inifansi=TRUE;
                                        }
                                        else {
                                             /* an ordinary sequence: keep */
                                             /* the character after ESC    */
                                             tellbuf[dst++]=prfbuf[src];
                                             ctlcnt++;
                                        }
                                   }
                              }
                              else if (prfbuf[src] == '\b') {
                                   /* rub out the backspace and the */
                                   /* character before it (when     */
                                   /* there are more than two)      */
                                   if (dst > 2) {
                                        dst-=2;
                                   }
                              }
                              else if (prfbuf[src] == '\r'
                                    || prfbuf[src] == '\n') {
                                   /*
                                   End of a line: add the other line-end
                                   character after it (CR gets an LF,
                                   LF gets a CR).  Game text normally
                                   uses a lone CR for a new line
                                   (inferred).
                                   */
                                   if (prfbuf[src] == '\n') {
#ifdef GCWINNT
                                        tellbuf[dst++]='\r';
#else
                                        tellbuf[dst]='\r';
#endif
                                   }
                                   else {
#ifdef GCWINNT
                                        tellbuf[dst++]='\n';
#else
                                        tellbuf[dst]='\n';
#endif
                                   }
#ifndef GCWINNT
                                   dst++;
#endif
                                   tellbuf[dst]='\0';
                                   /* ... set up the scrolling region  */
                                   /* (save the cursor, rows 1-21, go  */
                                   /* to row 21; erase it when no      */
                                   /* partial line is waiting there)   */
                                   if (!started) {
                                        if (ustate[unum].echocol == 0) {
                                             btuxct(unum,
                                                  strlen(SCR_OPEN_CLEAR),
                                                  SCR_OPEN_CLEAR);
                                        }
                                        else {
                                             btuxct(unum,
                                                  strlen(SCR_OPEN),
                                                  SCR_OPEN);
                                        }
                                        started=TRUE;
                                   }
                                   /* ... move behind the partial line: */
                                   /* ESC [ n C moves the cursor n      */
                                   /* columns to the right              */
                                   if (ustate[unum].echocol > 0) {
                                        sprintf(colbuf,"\x1B[%dC",
                                                ustate[unum].echocol);
                                        btuxct(unum,strlen(colbuf),colbuf);
                                   }
                                   /* ... and send the line */
                                   btuxct(unum,dst,tellbuf);
                                   ustate[unum].echocol=0;
                                   dst=0;      /* start the next line     */
                                   ctlcnt=0;
                              }
                         }
                    }
                    /* a partial last line (no CR or LF at the end) */
                    if (dst > 0) {
                         /* set up the scrolling region, if not yet done */
                         if (!started) {
                              if (ustate[unum].echocol == 0) {
                                   btuxct(unum,
                                        strlen(SCR_OPEN_CLEAR),
                                        SCR_OPEN_CLEAR);
                              }
                              else {
                                   btuxct(unum,
                                        strlen(SCR_OPEN),
                                        SCR_OPEN);
                              }
                              started=TRUE;
                         }
                         /* move right behind the waiting partial line */
                         /* (ESC [ n C: n columns to the right)         */
                         if (ustate[unum].echocol > 0) {
                              sprintf(colbuf,"\x1B[%dC",
                                      ustate[unum].echocol);
                              btuxct(unum,strlen(colbuf),colbuf);
                         }
                         /*
                         A text ending in Ctrl-A is sent without it and
                         leaves the column at 0 (purpose inferred: the
                         caller ends the line itself); otherwise the next
                         text continues behind this one, so remember the
                         column (visible characters only).
                         */
                         if (tellbuf[dst-1] == CTRL_A) {
                              btuxct(unum,dst-1,tellbuf);
                              ustate[unum].echocol=0;
                         }
                         else {
                              btuxct(unum,dst,tellbuf);
                              ustate[unum].echocol+=dst-ctlcnt;
                         }
                    }
                    /*
                    Leave the scrolling region: rows 22-24 for input again,
                    cursor back where it was; reset the colour unless a
                    partial line is still waiting.
                    */
                    if (started) {
                         if (ustate[unum].echocol == 0) {
                              btuxct(unum,
                                   strlen(SCR_CLOSE_RESET),
                                   SCR_CLOSE_RESET);
                         }
                         else {
#ifdef GCWINNT
                              btuxct(unum,strlen(SCR_CLOSE),
                                                                 SCR_CLOSE);
                                                       }
                                                  }
                                             }
                                             prfptr=prfbuf;
#else
                              btuxct(unum,strlen(SCR_CLOSE),
                                     SCR_CLOSE);
                         }
                    }
               }
#endif
          }
          else {
               btuxmt(unum,prfbuf);      /* an ordinary terminal         */
#ifdef GCWINNT
               prfptr=prfbuf;
#endif
          }
     }
#ifndef GCWINNT
     prfptr=prfbuf;                /* prfbuf is empty again                */
#endif
     return(0);
}
