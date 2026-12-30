/***************************************************************************
 *                                                                         *
 *   LJNPEND.C                                                             *
 *                                                                         *
 *   Runs the lines that players type in the realm, and keeps the queue of *
 *   lines typed ahead.  execute_input() takes one line (already split     *
 *   into words by the kernel) and works out what it is: a refusal while   *
 *   the player waits to leave the game, an empty line, "x" to quit, a     *
 *   game command (LJNPARSE.C and LJNCMDS.C), the words of one of the      *
 *   room's "Text" or "Remote Action" exits, the room's own command text   *
 *   (LJNSPEC.C), the name of a spell in the player's spellbook, a social  *
 *   action (LJNACTS.C), or else speech, which is said to the room or      *
 *   yelled to the neighbouring rooms.                                     *
 *                                                                         *
 *   A player who types while a command delay is still running gets the    *
 *   line queued (add_delayed_command()) instead.  The background cycle    *
 *   (LJNBKGND.C) replays the queue one line at a time with                *
 *   execute_pending_command() once the delay is over, and                 *
 *   cleanup_pending_commands() throws the queue away when the player      *
 *   leaves the realm.  Queue nodes come from pools of 40 that are         *
 *   allocated when needed and recycled, never freed.                      *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
This file is compiled without the loop optimisation (-Ol) that the rest
of the module uses (MAKDLL.CFG: -Ob -Oe -Os -Ol -Op).  -Od switches every
optimisation off, and the pragma then switches the wanted ones on again:
-Ob -Oe -Os -Op and -O (jump optimisation, which the original's code
shows to have been on).  "-Ol-" is rejected by BC 4.52 and "-O-l" does
not give the original's bytes for the whole file, hence this spelling.
Evidence: with -Ol the compiler drops the jump to the test of the first
exit loop in execute_input() (18:0494 in the original), and in
add_delayed_command() it shares usrnum*173 between the test and the store
(the original works it out twice, 18:1371-139C).  Without -Ol both
compile exactly as in the original.
*/
#ifndef GCWINNT
#pragma option -Od -Ob -Oe -Os -Op -O
#endif

#define NPENDPOOL     40           /* queue nodes allocated in one go      */
#define PENDWARN      8            /* links walked: "slow down" warning    */
#define PENDMAX       12           /* links walked: line is dropped        */

/*
In development mode, a sysop who has turned on "SYSOP DEBUG BUFFERS" sees
the buffer statistics of each command once it has finished.  The original
repeats this check, as separate code, at each of the 14 places where
execute_input() finishes a command, so it is written here as a macro.
*/
#define SHOW_DEBUG_STATS()                                                  \
     if (devmode && uflags[usrnum].debug == DBG_BUFFERS) {                  \
          display_buffer_statistics();                                      \
     }

/* the pool of queue nodes */
STATIC struct pendcmd *alloc_pending_command(void);
STATIC void free_pending_command(struct pendcmd *cmd);

#ifdef GCWINNT
static struct pendcmd *freepend=NULL; /* free queue nodes, NULL = pool empty  */
#else
static struct pendcmd *freepend;   /* free queue nodes, NULL = pool empty  */
#endif
                                   /*   or not yet allocated               */

/*
Runs one line of input that the player on channel usrnum typed in the
realm (the kernel has already split it into margc/margv/input).  The
input handler (ljngame_sttrou) and the client/server agent
(mud_agent_write) call it with queued=0 for a line just typed;
execute_pending_command() calls it with queued=1 for a line taken from the
pending queue, which has been through stage 2 once already.

The line goes through the stages below, in this order, and the first one
that takes it ends the command.  Each stage is marked in the code.
  1. A player waiting to leave the game may only type BREAK.
  2. A fresh line typed while a command delay runs, or while older lines
     still wait, goes to the back of the pending queue.
  3. An empty line redraws the room (full status line) and the prompt.
  4. "x" asks to leave the game (cmd_quit()).
  5. A confused player's line may be lost (check_confusion()), except
     that in development mode a sysop's SYSOP command still gets through.
  6. The command parser (handle_commands()).
  7. The room's "Text" exits (typing the exit's words walks through it)
     and "Remote Action" exits (typing the words triggers an action in
     another room, perhaps using up a charge of a key item).
  8. The room's special command text (perform_special_command()).
  9. A spell name from the player's spellbook casts that spell.
 10. A muted player cannot speak; profanity is refused; social actions.
 11. Anything else is speech: said to the room, or yelled to the room and
     every room next to it.

Returns 1 when the line was dealt with (always, once the player's record
is found) and 0 when the record is missing (internal_error() is called).
Side effects: whatever the stage that took the line does.  The module's
message file is selected (setmbk()) for the whole call and restored
(rstmbk()) by every exit except two: the "Remote Action" exit, where
run_room_exit_action() restores it (except after a trap), and the social
actions exit, where nothing does (marked (sic) in the code).  In
development mode a sysop with SYSOP DEBUG BUFFERS sees the buffer
statistics after each command (SHOW_DEBUG_STATS()).
*/
int EXPORT
execute_input(                     /* run one line a player typed          */
char queued)                       /*   1 = line from the pending queue    */
{
     struct player *plr;           /* the player who typed the line        */
     struct room *rm;              /* the room he is in                    */
     struct room *destrm;          /* Remote Action: room that is acted on */
     struct mudmsg *mmsg;          /* exit words (a WCCMSG record)         */
     int i;                        /* exit number, DIR_ (0-9)              */
     int heard;                    /* how many players heard the speech    */
     int spellwords;               /* words of the line naming the spell   */
     char *text;                   /* what is said or yelled               */
     struct class *cls;            /* the player's class                   */
     int spellcnt;                 /* spells that fit the typed name       */
     struct item *itm;             /* the Remote Action key item           */
     long keynum;                  /* its item number, 0 = none needed     */
     int charges;                  /* uses left on the key item            */
     int itemwords;                /* words of the line naming the item    */
     char itemslot;                /* inventory slot it was found in       */
     int itemcnt;                  /* items that fit the name              */
     char itemname[30];            /* the key item's name                  */
     int rc;                       /* result of the parser or of cmd_cast  */

     /* developer status line: this channel is running a command */
     update_sysop_status(UST_COMMAND);
     /* a line from the queue starts its statistics here; a fresh line     */
     /* starts them in stage 2, once it is known to run at once            */
     if (devmode && queued && uflags[usrnum].debug == DBG_BUFFERS) {
          clear_statistics();
     }
     /*
     Back to the default flow control: any key resumes output, Ctrl-S (19)
     pauses it, and there is no page mode (GSBL btuxnf(), the default
     settings).  The help and list screens switch to page mode; this puts
     it back for the next command (purpose inferred).
     */
     btuxnf(usrnum,0,19);
     /* the player's character record; no record means not in the game */
     plr=get_player(usrnum);
     if (plr == NULL) {
          internal_error("playing",usrnum);
          return(0);
     }
     /* the player is active again: forget the inactivity warning (inf)    */
     ustate[usrnum].flags&=~USF_INACTWARN;
     /* MajorMUD's own messages are the current ones until rstmbk()        */
     setmbk(mudmb);

     /*
     Stage 1.  The player asked to leave (X) and is waiting out the delay
     before leaving.  BREAK cancels the exit; every other command is
     refused.  Nothing is done while the kernel is injecting a message
     into this channel (INJOIP).
     */
     if (plr->status&ST_EXITING) {
          if (!(usrptr->flags&INJOIP)) {
               if (margc == 0 || !sameas(margv[0],"break")) {
                    prf("You may not perform any commands while waiting "
                        "to exit!\r");
                    tell_user(usrnum);
               }
               else {
                    /* BREAK: with no lines queued the input echo, which */
                    /* add_delay() switched off, comes back on           */
                    if (!commands_pending(usrnum)) {
                         echonu(usrnum);
                    }
                    stop_users_exit(usrnum);
               }
          }
          rstmbk();
          return(1);
     }

     /*
     Stage 2.  A line typed while the player's command delay is still
     running, or while older lines wait in the queue, is queued so that
     commands run in the order they were typed.  The background cycle
     replays the queue (execute_pending_command()).  A line that comes
     from the queue (queued=1) skips this stage.
     */
     if (!queued) {
          if (plr->delay != 0 || commands_pending(usrnum)) {
               add_delayed_command();
               rstmbk();
               return(1);
          }
          /* the line runs now: start this command's statistics */
          if (devmode && uflags[usrnum].debug == DBG_BUFFERS) {
               clear_statistics();
          }
     }

     /*
     Stage 3.  An empty line (just Enter) shows the room again (the short
     description, with the arrival line) for players with the full status
     line, then the prompt.  Status line mode 4 is never set anywhere in
     1.11p; it is only compared here.  The last argument of
     display_room_desc() is never read.
     */
     if (margc == 0) {
          if ((plr->statline == SL_FULL || plr->statline == 4)
           && !(usrptr->flags&INJOIP)) {
               display_room_desc(usrnum,0,0,-1,1);
          }
          prf_prompt(usrnum);
          tell_user(usrnum);
          rstmbk();
          SHOW_DEBUG_STATS();
          return(1);
     }

     /*
     Stage 4.  "x" asks to leave the game.  cmd_quit() starts the exit
     (the player is told, and the exit happens after a short delay);
     it returns 1 when the prompt should be shown.
     */
     if (sameas(margv[0],"x")) {
          if (cmd_quit(plr) == 1) {
               prf_prompt(usrnum);
               tell_user(usrnum);
          }
          rstmbk();
          SHOW_DEBUG_STATS();
          return(1);
     }

     /*
     Stage 5.  check_confusion() decides whether a confused player loses
     this command (it has already told him and the room when it did).  In
     development mode a word that abbreviates "sysop" still reaches the
     parser, so the sysop can always get at the SYSOP command.
     */
     if (check_confusion(usrnum,plr)) {
          if (!devmode || !sameto(margv[0],"sysop")) {
               rstmbk();
               SHOW_DEBUG_STATS();
               return(1);
          }
     }

     /*
     Stage 6.  The command parser.  handle_commands() answers 0 when the
     first word is not a game command (or the command has no routine), 2
     when the player must still wait out a command delay (no prompt is
     shown), and anything else when the command was handled, in which
     case the prompt follows.
     */
     reset_multiple_options();
     rc=handle_commands();
     if (rc == 2) {
          rstmbk();
          SHOW_DEBUG_STATS();
          return(1);
     }
     if (rc != 0) {
          prf_prompt(usrnum);
          tell_user(usrnum);
          rstmbk();
          SHOW_DEBUG_STATS();
          return(1);
     }

     /* not a command: put back the spaces parsin() replaced, so that the  */
     /* whole line can be compared and spoken as typed                     */
     rstrin();
     rm=get_room_data(plr->room,plr->map);
     /* the room's words and special commands work for the living only     */
     if (rm != NULL && plr->hp > 0) {

          /*
          Stage 7.  The room's exits that react to typed words.  The
          exit's first parameter (exitpar1s) is a WCCMSG record whose
          three texts are the words that work.
          */
          for (i=0 ; i < NDIRS ; i++) {
               if (rm->exits[i] == 0) {
                    continue;      /* no exit in this direction            */
               }
               if (rm->exittypes[i] == EXIT_TEXT) {

                    /*
                    "Text" exit: typing one of the three texts walks the
                    player through the exit, unless he is held or knocked
                    down.  Walking ends sneaking and hiding.  The three
                    texts are handled by three identical blocks, as in the
                    original.  The line is dealt with once a text matches,
                    whether or not the player could move.
                    */
                    mmsg=get_message_data(rm->exitpar1s[i]);
                    if (mmsg == NULL) {
                         continue;
                    }
                    /* the first text */
                    if (sameas(input,mmsg->msgs[0])) {
                         if (plr->status2&ST2_HELD) {
                              prf("You can't seem to move anywhere!\r");
                              tell_user(usrnum);
                         }
                         else if (plr->status2&ST2_KNOCKEDDOWN) {
                              prf("You are too stunned to move anywhere!\r");
                              tell_user(usrnum);
                         }
                         else {
                              plr->status&=~ST_SNEAKING;
                              plr->hidden=0;
                              move_user(usrnum,i,4);   /* how 4: text exit */
                         }
                         rstmbk();
                         SHOW_DEBUG_STATS();
                         return(1);
                    }
                    /* the second text */
                    if (sameas(input,mmsg->msgs[1])) {
                         if (plr->status2&ST2_HELD) {
                              prf("You can't seem to move anywhere!\r");
                              tell_user(usrnum);
                         }
                         else if (plr->status2&ST2_KNOCKEDDOWN) {
                              prf("You are too stunned to move anywhere!\r");
                              tell_user(usrnum);
                         }
                         else {
                              plr->status&=~ST_SNEAKING;
                              plr->hidden=0;
                              move_user(usrnum,i,4);   /* how 4: text exit */
                         }
                         rstmbk();
                         SHOW_DEBUG_STATS();
                         return(1);
                    }
                    /* the third text */
                    if (sameas(input,mmsg->msgs[2])) {
                         if (plr->status2&ST2_HELD) {
                              prf("You can't seem to move anywhere!\r");
                              tell_user(usrnum);
                         }
                         else if (plr->status2&ST2_KNOCKEDDOWN) {
                              prf("You are too stunned to move anywhere!\r");
                              tell_user(usrnum);
                         }
                         else {
                              plr->status&=~ST_SNEAKING;
                              plr->hidden=0;
                              move_user(usrnum,i,4);   /* how 4: text exit */
                         }
                         rstmbk();
                         SHOW_DEBUG_STATS();
                         return(1);
                    }
               }
               else if (rm->exittypes[i] == EXIT_REMOTE) {

                    /*
                    "Remote Action" exit: typing one of the three texts
                    runs an action on an exit of the room this exit leads
                    to (like pulling a lever there).  exitpar3s is the
                    message to show, and exitpar2s says which action
                    (tens) and which exit of that room (units); both are
                    passed on to run_room_exit_action().  When exitpar4s
                    names an item, the player must carry it and the
                    action uses up one charge of it.
                    */
                    mmsg=get_message_data(rm->exitpar1s[i]);
                    if (mmsg == NULL) {
                         continue;
                    }
                    /* none of the three texts typed: not this exit */
                    if (!sameas(input,mmsg->msgs[0])
                     && !sameas(input,mmsg->msgs[1])
                     && !sameas(input,mmsg->msgs[2])) {
                         continue;
                    }
                    /* does the exit need a key item in the inventory? */
                    keynum=rm->exitpar4s[i];
                    if (keynum != 0) {
                         itm=get_item_data(keynum);
                         if (itm == NULL) {
                              continue;
                         }
                         /* look the key item up by its name in the       */
                         /* inventory; the candidate list is not shown    */
                         strcpy(itemname,itm->name);
                         itm=find_item_in_inventory(usrnum,itemname,&charges,
                                                    &itemwords,&itemslot,
                                                    &itemcnt,0);
                         terminate_multiple_matches(1);
                         if (itm == NULL) {
                              continue;    /* the player has no such item  */
                         }
                         /* the action costs the key one charge */
                         deduct_item_charge(usrnum,itm,&charges);
                    }
                    /* the room on the far side of the exit (same map) */
                    destrm=get_room_data(rm->exits[i],rm->mapnum);
                    if (destrm != NULL) {
                         /*
                         run_room_exit_action() shows the prompt, restores
                         the message file (rstmbk()) and shows the debug
                         statistics itself (LJNSUPP.C), so none of that is
                         done here.
                         */
                         run_room_exit_action(destrm,rm->exitpar3s[i],
                                              rm->exitpar2s[i]/10,
                                              rm->exitpar2s[i]%10);
                         return(1);
                    }
               }
          }

          /*
          Stage 8.  The room's own command text (a WCCTEXT block, for
          example "pull lever" in a room with a lever): when one of its
          patterns fits the line, its actions have run and the line is
          dealt with (a non-zero result means "handled"; inferred from
          the way the callers test it).
          */
          if (rm->cmdtext != 0
           && perform_special_command(usrnum,rm->cmdtext)) {
               prf_prompt(usrnum);
               tell_user(usrnum);
               rstmbk();
               SHOW_DEBUG_STATS();
               return(1);
          }
     }

     /*
     Stage 9.  A living, unparalysed player who types the name of a spell
     in his spellbook casts it, so that spells can be cast without typing
     CAST first.  The search takes whole names only (partial=0): the
     spell's short command name or its full name.  Kai classes use the
     Kai casting command (INVOKE), the others CAST; cmd_cast()'s last
     argument 0 says that the spell name starts at margv[0].
     */
     spellcnt=0;
     if (plr->hp > 0 && !(plr->status&ST_PARALYSED)
      && find_spell_in_spellbook(usrnum,input,&spellwords,0,&spellcnt)
         != NULL) {
          terminate_multiple_matches(1);
          cls=get_class_data(plr->class);
          if (cls != NULL) {
               rc=cmd_cast(plr,cls->magery == MAGERY_KAI ? CMD_INVOKE
                                                         : CMD_CAST,0);
               if (rc != 0) {
                    prf_prompt(usrnum);
                    tell_user(usrnum);
                    rstmbk();
                    SHOW_DEBUG_STATS();
                    return(1);
               }
          }
     }
     /* nothing cast: whatever the search listed is not shown */
     terminate_multiple_matches(1);

     /*
     Stage 10.  Three checks that keep a line from being spoken: a muted
     player cannot speak, the sysop may have profanity checking on, and a
     line that starts with a social action verb is an action.
     */
     if (plr->status&ST_MUTE) {
          /* re-apply the player's abilities, which recomputes ST_MUTE     */
          /* (purpose inferred: the mute may have worn off by now)         */
          update_dynamic_stats(plr);
          prf(ANSI_LTREDBLK);
          prf("You cannot speak!\r");
          prf_prompt(usrnum);
          tell_user(usrnum);
          rstmbk();
          SHOW_DEBUG_STATS();
          return(1);
     }
     /* profanity check (PROFCHEK option): the kernel's profan() rates it  */
     if (profchek && profan(input)) {
          prf(ANSI_CLRLINE);
          prf("You are using too much profanity - your message is not "
              "sent.\r");
          prf_prompt(usrnum);
          tell_user(usrnum);
          rstmbk();
          SHOW_DEBUG_STATS();
          return(1);
     }
     /*
     Social actions (WCCACTS): handle_ljn_actions() does all the output.
     (sic) This exit does not call rstmbk() as the others do, so the
     module's message file stays selected.  Presumably this is harmless
     because the kernel's other entry points select their own message
     file (inferred).
     */
     if (handle_ljn_actions()) {
          SHOW_DEBUG_STATS();
          return(1);
     }

     /*
     Stage 11.  Speech.  With "talk fast" on (SET TALK FAST), any line
     that does not start with the yell character (default ") or '/' is
     said to the room; a line starting with the talk character (default .)
     is always said, with the character dropped.  A line starting with the
     yell character is yelled.
     */
     text=input;
     heard=0;
     /* (the talk and yell character tests are written as ?: because the  */
     /* original computes them as a 0/1 byte before testing it)           */
     if ((get_user_talk_fast(usrnum)
       && input[0] != yellchar && input[0] != '/')
      || (input[0] == talkchar ? TRUE : FALSE)) {
          /* speaking gives the player away */
          plr->status&=~ST_SNEAKING;
          plr->hidden=0;
          prf(ANSI_CLRLINE);
          prf(ANSI_GREEN);
          if (input[0] == talkchar) {
               text=input+1;       /* skip the talk character              */
          }
          else {
               text=input;
          }
          /* the speaker is told below; the room hears him now */
          prf("%s says \"%s\"\r",get_user_name(usrnum),text);
          heard=tell_room(plr->map,plr->room,usrnum,-1,TRN_ALWAYS,TRB_ALL,
                          TELL_PROMPT,TELL_NOCOLOR);
     }
     else if (input[0] == yellchar ? TRUE : FALSE) {
          plr->status&=~ST_SNEAKING;
          plr->hidden=0;
          prf(ANSI_CLRLINE);
          prf(ANSI_GREEN);
          text=input+1;            /* skip the yell character              */
#ifdef GCWINNT
          prf("From %s (Yelling): \"%s\"\r",get_user_name(usrnum),input+1);
#else
          prf("From %s (Yelling): \"%s\"\r",get_user_name(usrnum),text);
#endif
          if (rm != NULL) {
               /* the player's own room hears who yelled ...               */
               heard=tell_room(rm->mapnum,rm->roomnum,usrnum,-1,TRN_ALWAYS,
                               TRB_ALL,TELL_PROMPT,TELL_NOCOLOR);
               /* ... and every room next to it hears the direction the    */
               /* yell came from (the reverse of the exit leading there)   */
               i=0;
               do {
                    if (rm->exits[i] != 0) {
                         prf(ANSI_CLRLINE);
                         prf(ANSI_GREEN);
                         if (revdir[i] == DIR_UP) {
                              prf("Someone yells from above \"%s\"\r",input+1);
                         }
                         else if (revdir[i] == DIR_DOWN) {
                              prf("Someone yells from below \"%s\"\r",input+1);
                         }
                         else {
                              prf("Someone yells from the %s \"%s\"\r",
                                  dirnames[revdir[i]],input+1);
                         }
                         heard|=tell_room(rm->mapnum,rm->exits[i],usrnum,-1,
                                          TRN_ALWAYS,TRB_ALL,TELL_PROMPT,
                                          TELL_NOCOLOR);
                    }
                    i++;
               } while (i < NDIRS);
          }
     }

     /*
     Tell the speaker what happened.  Without "talk fast", a line that
     nobody heard (this includes every line that was not speech at all,
     such as a mistyped command) just gets "Your command had no effect."
     Otherwise he gets "You say ..." or "You yell ...", or "Well
     Spoken..." if he chose brief talking (PS_BRIEFTALK).  (sic) With "talk
     fast" on, a line starting with '/' is neither said nor yelled above,
     yet the player is told "You say ...".
     */
     if (!get_user_talk_fast(usrnum) && heard == 0) {
          prf(ANSI_GREY);
          prf("Your command had no effect.\r");
     }
     else {
          plr->status&=~ST_SNEAKING;
          plr->hidden=0;
          prf(ANSI_GREEN);
          if (plr->settings&PS_BRIEFTALK) {
               prf("Well Spoken...\r");
          }
          else {
               prf("You %s \"%s\"\r",input[0] == yellchar ? "yell" : "say",
                   text);
          }
     }
     prf_prompt(usrnum);
     tell_user(usrnum);
     rstmbk();
     SHOW_DEBUG_STATS();
     return(1);
}

/*
Tells whether channel unum has command lines waiting in its pending
queue.  Returns 1 when there are, 0 when not.  The background cycle
(fast_update_character in LJNBKGND.C) uses it to decide when to replay a
line and when to turn the input echo back on, execute_input() uses it to
keep command order, and cmd_quit() uses it before the player leaves.
*/
char EXPORT
commands_pending(                  /* are lines queued for this channel?   */
int unum)                          /*   channel number                     */
{
     if (ustate[unum].pending != NULL) {
          return(1);
     }
     return(0);
}

/*
Takes a node for the pending queue from the free list.  The first call
(or any call after all nodes were in use) allocates a pool of NPENDPOOL
nodes in one zeroed block and chains them into the free list.  Nodes are
never given back to the heap, only to the free list
(free_pending_command()).  Returns the node, with its next link cleared,
or NULL when the allocation fails.  (sic) Once all nodes of a pool are in
use another pool is allocated, and the pools are never freed.
*/
STATIC struct pendcmd *
alloc_pending_command(void)        /* take a free pending-queue node       */
{
     struct pendcmd *cmd;          /* the node, or the walk along a pool   */
     int i;                        /* nodes chained so far                 */

     cmd=NULL;
#ifdef GCWINNT
     if (freepend != NULL) {
#else
     if (freepend == NULL) {
          /* the free list is empty: allocate a new pool, zeroed */
          freepend=(struct pendcmd *)alczer(NPENDPOOL*sizeof(struct pendcmd));
          if (freepend == NULL) {
               return(cmd);        /* out of memory: no node               */
          }
          /* chain the nodes of the pool one after the other, the last    */
          /* one ending the list                                          */
#endif
          cmd=freepend;
#ifdef GCWINNT
          freepend=cmd->next;
#else
          for (i=1 ; i < NPENDPOOL ; i++) {
               cmd->next=cmd+1;
               cmd=cmd->next;
          }
#endif
          cmd->next=NULL;
     }
#ifdef GCWINNT
     else {
          freepend=(struct pendcmd *)alczer(NPENDPOOL*sizeof(struct pendcmd));
          if (freepend != NULL) {
               cmd=freepend;
               for (i=1 ; i < NPENDPOOL ; i++) {
                    cmd->next=cmd+1;
                    cmd=cmd->next;
               }
               cmd->next=NULL;
               cmd=freepend;
               freepend=cmd->next;
               cmd->next=NULL;
          }
     }
#else
     /*
     Unlink the first free node and hand it out.  cmd and freepend are the
     same node here, so the pointer built below (cmd's segment, freepend's
     offset) is simply freepend: the statement does the same as
     "freepend=freepend->next".  It is written with MK_FP/FP_SEG/FP_OFF
     because that is the form found to compile to the original's bytes
     (18:10AE: mov es,[bp-2]; mov bx,[0]); the plain form gives a single
     les.  The node pools of LJNBKGND, LJNEXITS and LJNRSTK have the same
     pattern.  (inferred: how the original source wrote it is not known)
     */
     cmd=freepend;
     freepend=((struct pendcmd *)MK_FP(FP_SEG(cmd),FP_OFF(freepend)))->next;
     cmd->next=NULL;
#endif
     return(cmd);
}

/*
Gives a pending-queue node back to the free list, to be handed out again
by alloc_pending_command().  NULL is ignored.  Called when a queued line
has been run or thrown away.
*/
STATIC void
free_pending_command(              /* return a node to the free list       */
struct pendcmd *cmd)               /*   node, NULL is ignored              */
{
     if (cmd != NULL) {
          cmd->next=freepend;
          freepend=cmd;
     }
}

/*
Throws away every line still queued for channel unum and gives the nodes
back to the free list.  Called when the user leaves the realm
(cleanup_when_user_leaves in LJNUTIL.C), so that no typed-ahead command
runs for the next person on the channel.
*/
void EXPORT
cleanup_pending_commands(          /* empty a channel's pending queue      */
int unum)                          /*   channel number                     */
{
     struct pendcmd *cmd;          /* the node being released              */

     while (ustate[unum].pending != NULL) {
          cmd=ustate[unum].pending;
          ustate[unum].pending=cmd->next;
          free_pending_command(cmd);
     }
}

/*
Runs the oldest queued line of channel unum, as if the user had just typed
it.  Called by the background cycle (fast_update_character in LJNBKGND.C)
once the player's command delay has run out and commands_pending() says a
line waits.

The kernel did not echo the line when it was typed, because add_delay()
switched the channel's echo off while the player waits, so the line is
shown to him now.  A sysop with debugging on (any SYSOP DEBUG level except
off) also sees it marked "Pend:".  The line is then parsed (parsin()) and
run by execute_input(1), with the current-user context (curusr()) switched
to the channel and back afterwards.  When no more lines wait, the channel's
input echo is turned back on (echonu()).

Side effects: the node is released and input is overwritten.  The line
is never queued a second time (queued=1 skips the queueing stage), though
the command it runs may start a new command delay.
*/
void EXPORT
execute_pending_command(           /* run the oldest queued line           */
int unum)                          /*   channel number                     */
{
     struct pendcmd *next;         /* the rest of the queue                */
     int oldusr;                   /* the user whose turn it was before    */

     oldusr=usrnum;
     if (ustate[unum].pending != NULL) {
          /* take the first line off the queue into the input buffer */
          next=ustate[unum].pending->next;
          strcpy(input,ustate[unum].pending->text);
          free_pending_command(ustate[unum].pending);
          ustate[unum].pending=next;
          /* act as that user while the line runs */
          curusr(unum);
          prf("%s\r",input);       /* show the line as if typed now        */
          tell_user(unum);
          if (uflags[unum].debug != DBG_OFF) {
               prf("Pend: %s\r",input);
               tell_user(unum);
          }
          /* split the line into words again, then run it as queued */
          parsin();
          execute_input(1);
          curusr(oldusr);
#ifdef GCWINNT
          if (ustate[unum].pending == NULL) {
                    echonu(unum);
               }
#else
          if (ustate[unum].pending != NULL) {
               return;             /* more lines wait: echo stays off      */
#endif
          }
#ifdef GCWINNT
          else {
               echonu(unum);
          }
#else
     }
     /* the queue is empty: the player sees what he types again */
     echonu(unum);
#endif
}

/*
Queues the line in input for the current user (usrnum) instead of running
it now: his command delay is still running or other lines wait (stage 2
of execute_input()).  The spaces that parsin() replaced are put back and
the line is copied (at most 254 characters) onto the end of the user's
queue.  Nothing is shown to the player for a line that is queued.

The walk to the end of the queue counts the links it follows.  A line that
finds 9 or more lines already waiting (PENDWARN links) tells the user to
slow down, and one that finds 13 or more (PENDMAX links) is dropped with a
second message and its node freed.  The first line of an empty queue
needs no walk.  If no node can be allocated the line is lost silently.
*/
void EXPORT
add_delayed_command(void)          /* queue the current input line         */
{
     struct pendcmd *cmd;          /* the new queue node                   */
     struct pendcmd *last;         /* walk along the queue                 */
     int cnt;                      /* links followed so far                */

     cnt=0;
     cmd=alloc_pending_command();
     if (cmd == NULL) {
          return;                  /* no memory: the line is lost          */
     }
     /* copy the whole line, spaces put back, and end it with a NUL */
     rstrin();
     strncpy(cmd->text,input,sizeof(cmd->text)-1);
     cmd->text[sizeof(cmd->text)-1]='\0';
     cmd->next=NULL;
     if (ustate[usrnum].pending == NULL) {
          ustate[usrnum].pending=cmd;   /* first line in the queue         */
          return;
     }
     /* walk to the end of the queue, counting the links followed */
     last=ustate[usrnum].pending;
     while (last->next != NULL) {
          last=last->next;
          cnt++;
          if (cnt == PENDWARN) {
               prf("Why don't you slow down for a few seconds?\r");
               tell_user(usrnum);
          }
          if (cnt >= PENDMAX) {
               prf("You are typing too quickly - command ignored\r");
               tell_user(usrnum);
               free_pending_command(cmd);
               return;
          }
     }
     /* room in the queue: the new line goes last */
     last->next=cmd;
}
