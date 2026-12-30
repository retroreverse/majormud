/***************************************************************************
 *                                                                         *
 *   LJNMISC4.C                                                            *
 *                                                                         *
 *   MajorMUD's Worldgroup client/server agent, application ID "WCCMMUD".  *
 *   The Worldgroup graphical client talks to a module through dynapaks    *
 *   (named values it reads and writes) rather than a terminal screen.     *
 *   init__wccmmud() registers this agent with the kernel when the module  *
 *   loads; from then on the kernel hands every dynapak request a client   *
 *   addresses to "WCCMMUD" to mud_agent_read() or mud_agent_write().      *
 *   Four dynapaks are served: sau:scan (show the list of players and      *
 *   return the player's record), sau:muduser (return the player's         *
 *   record), sau:gencmnd (run a line of text as a game command, as if     *
 *   typed) and sau:exitmud (quit the game).  The user must hold the       *
 *   PLAYKEY key, and is brought into the realm, with the usual entrance   *
 *   notice to the other players, on the first request.  Game text reaches *
 *   the client through tell_user() (LJNTELL.C), and commands run through  *
 *   execute_input() exactly like typed ones.                              *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "gcspsrv.h"
#include "majormud.h"
#include "wccmmud.h"

/*
The reply to a zero-length write of sau:muduser, built by
build_none_user_reply().  Its layout is known only from the code that
fills it (26:0018-0062).  The two text fields are 29 and 40 bytes long,
the sizes UIDSIZ-1 and SFXSIZ of GCSP.H (the user-ID and suffix fields of
a dynapak name), so they are named after those fields (inferred).  What
the client does with the reply is not known.
*/
struct noneusr {                   /* "<none>" user reply, 0x49 bytes      */
#ifdef GCWINNT
     long count;                   /*   +0x00 always 1 (meaning unknown)   */
#else
     int unk_0x00;                 /*   +0x00 always 1 (meaning unknown)   */
     int unk_0x02;                 /*   +0x02 always 0 (meaning unknown)   */
#endif
     char usrid[UIDSIZ-1];         /*   +0x04 "<none>", blank padded       */
     char suffix[SFXSIZ];          /*   +0x21 "<none>", blank padded       */
};

STATIC void *build_none_user_reply(void);
STATIC void agent_enter_realm(int unum);

/*
The agent that register_mud_agent() hands to the kernel (struct agent,
GCSPSRV.H): the application ID that clients address their dynapaks to,
then the four routines the kernel calls for them.  It takes 25 bytes
(seg67:0000-0018); the compiler then leaves one byte free so that
nonereply starts on an even offset (seg67:001A).
*/
static struct agent mudagent={     /* this module's client/server agent    */
     "WCCMMUD",                    /*   application ID clients address     */
     mud_agent_read,               /*   a client reads a dynapak           */
     mud_agent_write,              /*   a client writes a dynapak          */
     mud_agent_xferdone,           /*   file transfer done (none made)     */
     mud_agent_abort               /*   request aborted (nothing to undo)  */
};

static struct noneusr nonereply;   /* built by build_none_user_reply()     */

/*
Registers MajorMUD's client/server agent with the kernel, so that
Worldgroup clients can reach the game through dynapaks addressed to
"WCCMMUD".  Called once by init__wccmmud() when the module is loaded
(3:1DF7).
*/
void
register_mud_agent(void)           /* register the client/server agent     */
{
     register_agent(&mudagent);
}

/*
Fills in the "<none>" reply that mud_agent_write() sends when a client
writes sau:muduser with an empty value, and returns its address.  The
record is cleared, its first word is set to 1 and its second to 0, and
both text fields get "<none>" padded with blanks.  c2bcpy() (GCOMM.H)
copies a C string into a fixed-size, blank-padded field, the form that
client/server records use (inferred from its name and from its uses in
the SDK's client/server agents).  What the client does with this reply
is not known.
*/
STATIC void *                      /*   returns the address of nonereply   */
build_none_user_reply(void)        /* build the "<none>" user reply        */
{
     /* start from an all-zero record */
     setmem(&nonereply,sizeof(struct noneusr),0);
#ifdef GCWINNT
     nonereply.count=1L;                              /* meaning unknown */
#else
     nonereply.unk_0x02=0;                  /* (already 0 after the clear) */
     nonereply.unk_0x00=1;                              /* meaning unknown */
#endif
     /* "<none>" in both text fields, blank padded to their full size */
     c2bcpy(nonereply.usrid,"<none>",sizeof(nonereply.usrid));
     c2bcpy(nonereply.suffix,"<none>",sizeof(nonereply.suffix));
     return(&nonereply);
}

/*
The agent's read routine.  The kernel calls it when a Worldgroup client
asks to read a dynapak addressed to "WCCMMUD"; usrnum is then that
client's channel (inferred from the code, which uses usrnum throughout,
and from the agent model of GCSPSRV.H).  The user must hold the key named
by the PLAYKEY option, and is brought into the realm on the first request
(agent_enter_realm()).  Two dynapaks can be read:

  sau:scan     sends the list of players, the same text the SCAN command
               shows (tell_user() in LJNTELL.C delivers text to a client
               as a "gentext" dynapak), then answers the read with the
               player's whole record.
  sau:muduser  answers the read with the player's whole record
               (sizeof(struct player), 1998 bytes), if the player is
               loaded.

Anything else, or a user without the key, is rejected (rejectreq()).
The direction argument (equal, next or previous dynapak) is not used.
Quirk: after answering sau:scan the code falls through and rejects the
request as well; whether the kernel minds a reject after a reply is not
known.
*/
void
mud_agent_read(                    /* a client reads one of our dynapaks   */
int direction,                     /*   0=eq, 1=next, -1=previous (unused) */
struct saunam *dpknam)             /*   name of the dynapak to be read     */
{
     char *dpkstg;
     struct player *plr;
#ifdef GCWINNT
     struct flddef *fda=NULL;
#endif

     /*
     stdmchk() looks the key name up in a message of the current message
     block, so select MajorMUD's own (WCCMMUD.MSG) first.
     */
     setmbk(mudmb);
     /* only users who may play the game get an answer */
     if (stdmchk(PLAYKEY)) {
          /* the dynapak name as text, such as "sau:scan" */
          dpkstg=cnvs2d(dpknam);
#ifdef GCWINNT
          if (bbsvernum == 2 && samepatu(dpkstg,"sau:vterm ",FALSE)) {
               uflags[usrnum].vtsrcid=atol(dpknam->suffix);
               uflags[usrnum].ingame=UIG_VTMODULE;
               rstmbk();
               return;
          }
#endif
          agent_enter_realm(usrnum);            /* in the game from now on */
          if (sameas(dpkstg,"sau:scan")) {
               /*
               The list of players goes to the client as text; the
               answer to the read itself is the player record, as for
               sau:muduser.  Unlike that branch, this one does not test
               get_player() for NULL.
               */
               display_scan_of_users(0);     /* 0: the SCAN command's list */
               plr=get_player(usrnum);
#ifdef GCWINNT
               rsp2read(dpknam,sizeof(struct player),plr,fda);
#else
               rsp2read(dpknam,sizeof(struct player),plr);
#endif
          }
          if (sameas(dpkstg,"sau:muduser")) {
               /* the player's record, if the player is loaded */
               plr=get_player(usrnum);
               if (plr != NULL) {
#ifdef GCWINNT
                    rsp2read(dpknam,sizeof(struct player),plr,fda);
#else
                    rsp2read(dpknam,sizeof(struct player),plr);
#endif
                    rstmbk();
                    return;
               }
          }
     }
     /*
     No key, a dynapak this agent does not serve, or no player record:
     refuse the request.  A sau:scan request also ends up here, after its
     answer has been sent (see above).
     */
     rstmbk();
     rejectreq();
}

/*
The agent's write routine.  The kernel calls it when a Worldgroup client
writes a dynapak addressed to "WCCMMUD"; as for mud_agent_read(), usrnum
is the client's channel (inferred), the user must hold the PLAYKEY key
and is brought into the realm first.  Three dynapaks can be written:

  sau:muduser  with an empty value: answered with the "<none>" record of
               build_none_user_reply().
  sau:gencmnd  with a value: the value is a line of text that is run as
               a game command, exactly as if the player had typed it.
  sau:exitmud  the player quits the game (cmd_quit()).

Anything else is rejected.  Quirks kept from the original (marked sic
below): only the sau:gencmnd path restores the message block selected at
the start; sau:exitmud answers with success and then rejects the request
too; and the command text is copied into the kernel's input buffer
without checking its length.
*/
void
#ifdef GCWINNT
mud_agent_write(                   /* a client writes one of our dynapaks  */
struct saunam *dpknam,             /*   name of the dynapak written        */
USHORT length,                   /*   length of the value in bytes       */
void *value)                       /*   the value written                  */
#else
mud_agent_write(                   /* a client writes one of our dynapaks  */
struct saunam *dpknam,             /*   name of the dynapak written        */
unsigned length,                   /*   length of the value in bytes       */
void *value)                       /*   the value written                  */
#endif
{
     char *dpkstg;
     struct player *plr;
#ifdef GCWINNT
     struct flddef *fda=NULL;
     dpkstg=NULL;
     fda=NULL;
#else

#endif
     /* our message block, for the PLAYKEY key name (see the read side) */
     setmbk(mudmb);
     /* only users who may play the game get an answer */
     if (stdmchk(PLAYKEY)) {
          /* the dynapak name as text, such as "sau:gencmnd" */
          dpkstg=cnvs2d(dpknam);
#ifdef GCWINNT
          /* a line typed at a client/server terminal window */
          if (bbsvernum == 2 && sameas(dpkstg,"sau:vterm") && length > 0) {
               b2ccpy(input,value,length+1);
               parsin();
               ljngame_sttrou();
               rstmbk();
               rsp2write(TRUE,0,NULL,fda);
               return;
          }
#endif
          agent_enter_realm(usrnum);            /* in the game from now on */
          /* an empty write of sau:muduser: answer with "<none>" */
          if (sameas(dpkstg,"sau:muduser") && length == 0) {
               /*
               (sic) no rstmbk() here, nor on the sau:exitmud and reject
               paths below: only sau:gencmnd restores the message block
               that setmbk() selected above.
               */
#ifdef GCWINNT
               rsp2write(TRUE,sizeof(struct noneusr),build_none_user_reply(),fda);
#else
               rsp2write(TRUE,sizeof(struct noneusr),build_none_user_reply());
#endif
               return;
          }
          /* a game command typed in the client: run it like typed input */
          if (sameas(dpkstg,"sau:gencmnd") && length > 0) {
               /*
               (sic) length comes from the client and is not checked
               against the size of the kernel's input[] buffer (INPSIZ,
               256 bytes).  A value of 256 bytes or more would overrun
               input[] and the kernel data after it, unless the client/
               server layer limits the length before calling the agent
               (not known).  The SDK's own agents test the length first
               (CSREGIS.C: "length > 0 && length < maxlen"); bounding the
               copy to INPSIZ would remove the defect.  Kept as in the
               original for byte identity.
               */
               b2ccpy(input,value,length+1);    /* the text, as a C string */
               parsin();                /* split it into margc/margv words */
               execute_input(0);              /* run it as typed input (0) */
               update_sysop_status(UST_IDLE);   /* status line: idle again */
               rstmbk();
#ifdef GCWINNT
               rsp2write(TRUE,0,NULL,fda);                 /* success, no data */
#else
               rsp2write(TRUE,0,NULL);                 /* success, no data */
#endif
               return;
          }
          /* the client leaves the game */
          if (sameas(dpkstg,"sau:exitmud")) {
               plr=get_player(usrnum);
               cmd_quit(plr);        /* as the QUIT command (NULL is safe) */
               /* (sic) answered with success, then rejected as well */
#ifdef GCWINNT
               rsp2write(TRUE,0,NULL,fda);
#else
               rsp2write(TRUE,0,NULL);
#endif
          }
     }
     /* no key, or a dynapak this agent does not serve: refuse it */
     rejectreq();
}

/*
The agent's file-transfer-done routine.  The kernel calls it when a file
transfer started by the agent has finished; MajorMUD's dynapaks never
transfer files, so there is nothing to do.
*/
void
mud_agent_xferdone(void)           /* file transfer done: nothing to do    */
{
}

/*
The agent's abort routine.  The kernel calls it when a client request is
abandoned (GCSPSRV.H gives no more detail); MajorMUD keeps no state per
request, so there is nothing to undo.
*/
void
mud_agent_abort(void)              /* request aborted: nothing to undo     */
{
}

/*
Brings a client/server user into the realm when the first dynapak
request from its channel arrives (a terminal user gets the same notice
from LJNGAME, 3:637F).  If the channel is not in the game yet, the
player's record is loaded, everyone else in the game is told "<name>
just entered the Realm." (players who turned entrance messages off with
SET ENTRANCES are skipped), the channel is marked as in the realm and
the list of players is rebuilt.  On later calls it does nothing.  The
result of load_player() is not checked.
*/
STATIC void
agent_enter_realm(                 /* bring a C/S user into the game       */
int unum)                          /*   channel (user number)              */
{
     /* only the first time: the channel has not entered the game yet */
     if (uflags[unum].ingame == UIG_OUTSIDE) {
          load_player(unum);                /* read the record into memory */
          /* the notice for the others: wipe the line, then the name */
          prf(ANSI_CLRLINE);
          prf("%s just entered the Realm.\r",get_user_name(unum));
          /*
          To everyone in the game but this channel, except players who
          set PF_NOENTRYMSG; each gets a fresh prompt and no colour code.
          */
          tell_game(unum,PF_NOENTRYMSG,TELL_PROMPT,TELL_NOCOLOR);
          uflags[unum].ingame=UIG_REALM;               /* now in the realm */
          rebuild_user_list();         /* show the player in the user list */
     }
}
