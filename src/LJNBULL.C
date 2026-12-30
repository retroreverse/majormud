/***************************************************************************
 *                                                                         *
 *   LJNBULL.C                                                             *
 *                                                                         *
 *   MajorMUD sysop bulletin.  The bulletin is a short message from the    *
 *   sysop, kept in the text file WCCSYSOP.BUL: a title line (38           *
 *   characters fit, see display_sysop_bulletin()), then the message       *
 *   text.  display_sysop_bulletin() shows it to a player as the player    *
 *   enters the game (called by LJNGAME), and edit_sysop_bulletin() lets   *
 *   the sysop rewrite it in the BBS's own full-screen editor (sysop menu  *
 *   command B); when the editor finishes, sysop_bulletin_done() saves     *
 *   the result and returns the sysop to the MajorMUD sysop prompt.  All   *
 *   three use the kernel's per-channel volatile data area (vdaptr) as     *
 *   the text buffer, so nothing is kept between calls except the file.    *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

#define BULFILE  "WCCSYSOP.BUL"    /* the bulletin's text file             */

/*
Layout of the bulletin in the vdaptr scratch area, which is how the BBS
editor (bgnedt()) is given it: the message text first, then the title
("topic") right behind it.  Both sizes include the terminating '\0'.
1921 is 24 lines of 80 columns plus the '\0', the size the Developer's
Guide recommends for bgnedt() (a multiple of 80, plus 1).  Together the
two make the 0x7A9 (1961) bytes that LJNGAME's initialisation asks for
with dclvda(0x7A9) (3:1B66).
*/
#define BULTXTSIZ 1921             /* message text, vdaptr[0..1920]        */
#define BULTOPSIZ 40               /* title, vdaptr[1921..1960]            */

/* where the title starts in the vdaptr area */
#define BULTOPIC  (vdaptr+BULTXTSIZ)

#ifdef GCWINNT
static FILE *bulfp=NULL;           /* WCCSYSOP.BUL while it is open        */
#else
static FILE *bulfp;                /* WCCSYSOP.BUL while it is open        */
#endif

/*
Shows the sysop bulletin to the current player.  LJNGAME's input handler
calls it at the moment the player enters the game: it has just started
the game's polling routine and set the substate to SUBST_PLAYING
(3:6283-6289); right after this call it announces tournament play if
that is switched on.  When WCCSYSOP.BUL does not exist nothing is shown
(a MajorMUD that has never had a bulletin written is silent).  Otherwise
the file's first line is read as the title and the rest of the file as
the message text, both into the vdaptr scratch area, and the two are
sent to the player in grey: the title on a line of its own, then the
text.

The file is cut to what fits the buffers: the title to 38 characters and
the text to 1921 bytes; anything longer in the file is ignored.
Returns nothing.  Side effects: the vdaptr area is overwritten (it is
only scratch space, so nothing else is harmed), and the output buffer is
sent to the player with tell_user().
*/
void EXPORT
display_sysop_bulletin(void)       /* show WCCSYSOP.BUL to the player      */
{
     int len;

     /* open the bulletin for reading as text ("rt"); without the file
        there is nothing to show                                          */
     bulfp=fopen(BULFILE,"rt");
     if (bulfp != NULL) {
          /* clear the whole text and title area first, so that the text
             read below always ends in a '\0'                              */
          setmem(vdaptr,BULTXTSIZ+BULTOPSIZ,0);
          /*
          The first line of the file is the title.  fgets() keeps the
          line end, so the last character read is cut off.  (A title
          line of 39 or more characters loses its 39th character
          instead, and the rest of that line is read as text.)  So 38
          characters is the longest title that is shown whole, although
          the editor probably lets the sysop type 39 (the title buffer
          is 40 bytes with its '\0'; inferred).  An empty file leaves
          title and text empty, so the player sees only the grey
          colour and two carriage returns.
          */
          fgets(BULTOPIC,BULTOPSIZ,bulfp);
          len=strlen(BULTOPIC);
          if (len > 0) {
               BULTOPIC[len-1]='\0';
          }
          /*
          Everything after the title line is the message text, up to
          BULTXTSIZ bytes.  (sic) A text that fills all BULTXTSIZ bytes
          has no '\0' of its own and runs straight on into the title
          when it is printed.
          */
          fread(vdaptr,1,BULTXTSIZ,bulfp);
          fclose(bulfp);
          /* grey is set first (ANSI_GREY is an "if ANSI" string, so a
             plain-text terminal gets no escape codes); then the title
             and the text, each followed by a carriage return            */
          prf(ANSI_GREY);
          prf("%s\r",BULTOPIC);
          prf("%s\r",vdaptr);
          /* send what prf() collected to the player's screen            */
          tell_user(usrnum);
     }
}

/*
The editor's "when done" routine for the bulletin (the whndun argument
that edit_sysop_bulletin() gives to bgnedt()).  The BBS calls it when the
sysop leaves the full-screen editor: quitex is 0 when the sysop chose to
save the text and ED_QUITEX (MAJORBBS.H) when the sysop abandoned it.  A
saved bulletin is written back to WCCSYSOP.BUL: the title on the first
line, then the text with the editor's '\r' line ends turned into '\n',
and then a closing line end (but see the (sic) note below: it is written
more often than the code evidently meant).  Either way the sysop is
put back into MajorMUD at the sysop prompt.  Returns 1, which tells the
editor "done, my state is restored and I have prompted the user"
(Developer's Guide, bgnedt()).

Nothing is checked about the text itself: whatever the sysop typed is
saved, and an abandoned edit leaves the old file untouched.  If the file
cannot be opened for writing the edit is lost without a message.
Side effects: the editor is closed on the sysop's channel, usrptr->state
changes, WCCSYSOP.BUL is rewritten (saving only), the sysop prompt is
sent, and '\r' characters in the vdaptr text are changed to '\n'.
*/
#ifdef GCWINNT
SHORT EXPORT
sysop_bulletin_done(               /* editor finished: save the bulletin   */
SHORT quitex)                      /*   0 = save, ED_QUITEX = abandon      */
#else
int EXPORT
sysop_bulletin_done(               /* editor finished: save the bulletin   */
int quitex)                        /*   0 = save, ED_QUITEX = abandon      */
#endif
{
     char *cp;

     /*
     Leave the editor's full-screen mode and give the channel back to
     MajorMUD: mudstt is the state number register_module() gave the
     module.  Only the state is restored here; the substate is left as
     the editor set it (the Developer's Guide asks a whndun routine to
     restore both; the effect is not verified).
     */
     send_screen_end_code(usrnum);
     usrptr->state=mudstt;
     if (quitex == 0) {
          /* the sysop saved: rewrite the bulletin file from scratch
             ("wt" empties it) as text                                    */
          bulfp=fopen(BULFILE,"wt");
          if (bulfp != NULL) {
               /* the editor ends lines with '\r'; a text file wants '\n'
                  (the loop stops at the '\0' that ends the text)         */
               for (cp=vdaptr ; *cp != '\0' ; cp++) {
                    if (*cp == '\r') {
                         *cp='\n';
                    }
               }
               /* title line first                                         */
               fprintf(bulfp,"%s\n",BULTOPIC);
               /*
               Then the text.  cp now points at the text's '\0', so
               cp[-1] is its last character: add a '\n' only when the
               text does not already end with one.  (sic) For an empty
               text cp[-1] is the byte just before the vdaptr area; the
               read is harmless but meaningless.  (sic) The format also
               ends with a '\n' of its own, so the file always ends with
               one line end more than was evidently meant: a text that
               already ends in a line end gets an extra blank line, and
               a text without one gets two line ends.  Saving an
               unchanged bulletin again may therefore lengthen it by a
               blank line each time (inferred from the code; not run).
               */
               fprintf(bulfp,"%s%s\n",vdaptr,cp[-1] == '\n' ? "" : "\n");
               fclose(bulfp);
          }
     }
     /* back at the MajorMUD sysop menu: show its prompt, then reset to
        the normal colour, and send both to the sysop                    */
     prf("\r" PROMPT_SYSOP);
     prf(ANSI_NORMAL);
     tell_user(usrnum);
     /* 1 = "I have restored my state and prompted the user"             */
     return(1);
}

/*
Sysop menu command B: edit the sysop bulletin (LJNGAME's input handler,
3:5A25, which runs it when the first letter of the sysop's command is
'B').  Loads the current bulletin from WCCSYSOP.BUL into the vdaptr
scratch area (title and text, as display_sysop_bulletin() does) or, when
there is none yet, starts an empty text titled "Attention!".  Then it
opens the BBS's full-screen editor on it; the editor takes over the
channel, and sysop_bulletin_done() runs when the sysop leaves it.

Returns nothing; the real work finishes later, in sysop_bulletin_done(),
which is only reached through the editor.  Side effects: the vdaptr area
is overwritten and the sysop's channel is handed to the editor.
*/
void EXPORT
edit_sysop_bulletin(void)          /* sysop menu: edit the bulletin        */
{
     int len;

     /* tell the sysop's terminal that an editor session starts (what the
        code does on the wire is not known, so this meaning is inferred;
        sysop_bulletin_done() sends the matching "end" code)             */
     send_screen_start_code(usrnum);
     bulfp=fopen(BULFILE,"rt");
     if (bulfp != NULL) {
          /* existing bulletin: the title from the first line, with its
             line end cut off (same rule as display_sysop_bulletin())      */
          fgets(BULTOPIC,BULTOPSIZ,bulfp);
          len=strlen(BULTOPIC);
          if (len > 0) {
               BULTOPIC[len-1]='\0';
          }
          /*
          The rest of the file is the text.  (sic) Unlike
          display_sysop_bulletin(), this does not clear the area first,
          and fread() adds no '\0', so the editor sees whatever an
          earlier use of vdaptr left behind the text, up to the next
          '\0'.  (sic) In the same way, an empty file makes fgets()
          return without writing anything, so the title is whatever the
          area held before.
          */
          fread(vdaptr,1,BULTXTSIZ,bulfp);
          fclose(bulfp);
     }
     else {
          /* no bulletin yet: an empty text with a default title           */
          vdaptr[0]='\0';
          strcpy(BULTOPIC,"Attention!");
     }
     /* start the editor: text of up to BULTXTSIZ bytes at vdaptr, title of
        up to BULTOPSIZ bytes right behind it; sysop_bulletin_done() is
        called when the sysop leaves; flags 0 = no special editor
        options (neither the title nor the text is cleared on entry)      */
     bgnedt(BULTXTSIZ,vdaptr,BULTOPSIZ,BULTOPIC,sysop_bulletin_done,0);
}
