/***************************************************************************
 *                                                                         *
 *   LJNMISC2.C                                                            *
 *                                                                         *
 *   Registration and activation code generators.  Each generator turns    *
 *   the BBS registration number (bturno) and some other input into a      *
 *   short scrambled text code, which the caller compares with a code the  *
 *   sysop was sold: the player-limit activation code (LJNMISC1), the code *
 *   for an IP address listed in WCCDMA.SYS (LJNSUPP) and the add-on codes *
 *   (LJNUTIL).  Three more generators have no caller in this build.       *
 *   Every generator writes into its own static buffer in this file's data *
 *   segment and returns a pointer to it, so a result stays valid only     *
 *   until the same generator is called again.  Nothing here decides       *
 *   whether a code is good: the generators only produce the code that     *
 *   the sysop should have been given, and the callers compare.  The       *
 *   scrambling constants (salts, positions, letter ranges) are arbitrary  *
 *   values of the original author and must stay exactly as they are,      *
 *   because every code ever sold depends on them.                         *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/* lengths the generators insist on, and code lengths they produce */
#define BTURNO_LEN         8       /* digits in the registration number    */
#define ADDON_KEY_LEN      10      /* letters in an add-on's key           */
#define CODE_LEN           10      /* letters in most finished codes       */
#define DRAGON_CODE_LEN    16      /* letters in the Dragon's Teeth code   */

/* add-on numbers that get their own treatment */
#define ADDON_DRAGONS_TEETH 2L     /* add-on 2, see get_addon_name()       */

/* byte values used by the scrambling */
#define ASCII_DEL          0x7F    /* DEL, the highest 7-bit character;    */
                                   /*   stands in for a zero byte, and is  */
                                   /*   the fold limit of the activation   */
                                   /*   code                               */
#define COUNTED_WRAP       250     /* (sic) added when a subtraction in    */
                                   /*   make_counted_code goes below 0;    */
                                   /*   250, not 256                       */
#define COUNTED_DIGITS     8       /* digits of s that make_counted_code   */
                                   /*   subtracts from the code            */

/* helpers that scramble a code string in place */
STATIC void mix_code_bytes(char *s,char salt);
STATIC void fold_code_letters(char *s,char add_low,char sub_high);
STATIC void swap_code_bytes(char *s,int i,int j);

/* generators with no caller in this build */
STATIC char *make_palindrome_code_a(char *s);
#ifndef GCWINNT
STATIC char *make_counted_code(char *s,int n);
#endif
STATIC char *make_palindrome_code_b(char *s);

/*
The result buffers, one per generator, in the order of the generators
below.  None of them has an initialiser, so they all lie in the
uninitialised part of data segment 57 (ds57:0000-00F8), followed only by
the two format strings "%d" and "%ld".  The sizes are the distances to
the next buffer *(inferred from the layout; two are confirmed by the
setmem() lengths in the code)*.
*/
static char palabuf[31];           /* ds57:0000  make_palindrome_code_a()  */
static char actbuf[40];            /* ds57:001F  make_activation_code()    */
static char cntbuf[40];            /* ds57:0047  make_counted_code()       */
static char cntnum[20];            /* ds57:006F  its number, as digits     */
static char tcpbuf[50];            /* ds57:0083  make_tcpip_code()         */
static char palbbuf[31];           /* ds57:00B5  make_palindrome_code_b()  */
static char addbuf[37];            /* ds57:00D4  make_addon_code()         */

/*
First of the three scrambling helpers.  Every generator except
make_activation_code() uses it.  It walks the code string once, front to
back, and changes each character according to the character that follows
it (the following character is still the original one, because it is
changed only on the next step).  All the arithmetic is on bytes, so
results wrap around at 256.

  * when a character equals the next one, it is shifted by "salt" minus
    its position (1 for the first character, 2 for the second, ...), so
    that runs of equal characters do not survive into the code;
  * on odd positions (1st, 3rd, ...) the next character's bits are ORed
    into it; on even positions the complement of the next character's
    bits is ORed into it (the last character, followed by the
    terminator, is left alone by both);
  * a character that has become 0 is replaced by 0x7F, so that the
    string is never cut short.

The string is changed in place; its length does not change.  Each
generator passes its own salt, which is one of the arbitrary constants
of the original.  The helper only runs inside the code generators, when
a code is worked out for a comparison; it touches no game data.
*/
STATIC void
mix_code_bytes(                    /* scramble a code string in place      */
char *s,                           /*   code string, changed in place      */
char salt)                         /*   shift for runs of equal characters */
{
     char pos;                     /* 1-based position of the character    */
     char odd;                     /* 1 on odd positions, 0 on even ones   */
#ifndef GCWINNT

#endif
     /* start before the first character; the first position is odd */
     pos=0;
     odd=1;
     while (*s != '\0') {
          pos++;
          /* break up runs: a character equal to the next is shifted */
#ifdef GCWINNT
          if (*s == s[1]) {
#else
          if (s[1] == *s) {
#endif
               *s+=(char)(salt-pos);
          }
          /* alternate between ORing in the next character's bits and */
          /* ORing in their complement; the last character has no     */
          /* next one (the terminator) and stays as it is             */
          if (odd) {
               /* odd position: OR in the next character */
               if (s[1] != '\0') {
                    *s|=s[1];
               }
               odd=0;
          }
          else {
               /* even position: OR in the complement of the next one */
               odd=1;
               if (s[1] != '\0') {
                    *s=~s[1]|*s;
               }
          }
          /* never let a character become the string terminator */
          if (*s == '\0') {
               *s=ASCII_DEL;
          }
          /* on to the next character */
          s++;
     }
}

/*
Second scrambling helper.  Brings every character of the code string
into the range of the capital letters 'A'..'Z': a character below 'A'
has "add_low" added to it, a character above 'Z' has "sub_high"
subtracted from it.  Characters are bytes without a sign, so those with
the top bit set count as above 'Z'.  A character far outside the range
needs several steps, so the passes repeat until a whole pass changes
nothing.  The generators pass steps between 4 and 11, much less than
the 26 letters, so a step never jumps over the range and the loop
always ends *(deduced from the constants used)*.  A code that has been
through this helper consists of capital letters only (every generator
except make_activation_code() ends with it).
*/
STATIC void
fold_code_letters(                 /* force a code into the letters A..Z   */
char *s,                           /*   code string, changed in place      */
char add_low,                      /*   added to characters below 'A'      */
char sub_high)                     /*   subtracted from those above 'Z'    */
{
     char changed;                 /* 1 when the last pass changed a char  */
     char *cp;                     /* character being looked at            */

     do {
          /* one pass over the whole string; nothing changed yet */
          changed=0;
          for (cp=s ; *cp != '\0' ; cp++) {
               /* too low: move it up */
               if (*cp < 'A') {
                    changed=1;
                    *cp+=add_low;
               }
               /* too high: move it down */
               else if (*cp > 'Z') {
                    changed=1;
                    *cp-=sub_high;
               }
          }
     /* go round again while the last pass still moved a character */
     } while (changed == 1);
}

/*
Third scrambling helper: exchanges the characters at positions i and j
of the code string (counting from 0).  The positions are not checked
against the length of the string: the callers rely on their codes being
long enough, and nothing stops a position beyond the end of the string
or of the buffer.
*/
STATIC void
swap_code_bytes(                   /* exchange two characters of a code    */
char *s,                           /*   code string, changed in place      */
int i,                             /*   position of the first character    */
int j)                             /*   position of the second character   */
{
     char tmp;                     /* holds s[i] while it is overwritten   */

     /* the usual three-step exchange through a temporary */
     tmp=s[i];
     s[i]=s[j];
     s[j]=tmp;
}

/*
Code generator with no caller in this build (dead code, kept because
it is in the original; what it was meant for is unknown).  Builds a
palindrome from the input, i.e. the input followed by the input
reversed ("1234" gives "12344321"), scrambles it with the three helpers
and keeps the first 10 characters, all capital letters.  The input must
be short enough that the palindrome fits palabuf (at most 15
characters; nothing checks it).  It should have at least 5 characters:
the palindrome then has the 10 characters that the cut keeps, and the
swap of positions 2 and 6 lands inside the text.  With a shorter input
the swap and the cut reach past the end of the text *(inferred from the
code; no caller exists)*.  Returns palabuf.

The backward copy compares only the offset parts of two pointers
(CONFIRMED, 20:08E5-08E8, "cmp ax,[bp+6]; jae").  That is correct while
the input does not start at offset 0 of its segment.
*/
STATIC char *                      /*   returns palabuf                    */
make_palindrome_code_a(            /* 10-letter code from a palindrome     */
char *s)                           /*   input text                         */
{
     char *src;                    /* reads the input                      */
     char *dst;                    /* writes the palindrome into palabuf   */

     /* start at the beginning of the input and of the result buffer */
     src=s;
     dst=palabuf;
     /* copy the input forwards ... */
     while (*src != '\0') {
          *dst=*src;
          dst++;
          src++;
     }
     /* ... and then backwards: step back from the terminator onto the */
     /* last character and copy down to the first one                  */
#ifdef GCWINNT
     src--;
     while (src >= s) {
          *dst=*src;
          dst++;
          src--;
#else
     while (--src >= s) {
          *dst++=*src;
#endif
     }
     *dst='\0';
     /* swap characters 2 and 6 (counted from 0) ... */
     swap_code_bytes(palabuf,2,6);
     /* ... mix with the salt 21 (an arbitrary constant of the author) ... */
     mix_code_bytes(palabuf,21);
     /* ... fold into capital letters: a character below 'A' gets 11 */
     /* added, one above 'Z' gets 7 subtracted (also arbitrary) ...  */
     fold_code_letters(palabuf,11,7);
     /* ... and cut the code to its first 10 characters */
     palabuf[CODE_LEN]='\0';
     return(palabuf);
}

/*
Generates the player-limit activation code.  It is called by
LJNMISC1's check_activation_code(), which passes the BBS registration
number (bturno) and a candidate player limit n, counting down from the
current limit (256 at start-up), and compares the result with the
activation code the sysop entered: the first n whose code matches
becomes the new limit (see that function for the details).

The code is built from the text "<length of s plus n><s>": for an
8-digit registration number and n=32 that is "40" followed by the
number.  (The code has 10 characters for a limit n of 2 to 91 and 11
from 92 on, because the sum has two and then three digits.)  Each
character is then changed according to its position, counting from 0:

  * positions that are not a multiple of 3: n is subtracted;
  * odd multiples of 3 (3, 9, 15, ...): n is added;
  * even multiples of 3 (0, 6, 12, ...): the character stays.

The result is doubled (as a byte, so it wraps at 256).  A value above
0x7F then has 0x7F subtracted, a value below '!' (0x21) has 0x21
added, and a '~' becomes a space.  The purpose is evidently to keep
the characters in the visible ASCII range *(inferred)*.  The string
never gets a terminator in the middle, because every value that
would be 0 is lifted to '!'; its length does not change.  The result
characters lie in 0x21..0x7E, with a space where a '~' stood, and the
arithmetic can also give 0x7F (DEL) *(inferred from the arithmetic)*.
Returns actbuf.

Like every code in this file it is a pure function of its inputs: the
same registration number and player limit always give the same code,
which is how a code that was sold stays valid.

Nothing checks the length of s: actbuf holds 39 characters, and the
caller passes the 8-digit registration number.
*/
char *                             /*   returns actbuf (a static buffer)   */
make_activation_code(              /* the player-limit activation code     */
char *s,                           /*   BBS registration number (bturno)   */
int n)                             /*   candidate player limit             */
{
     int i;                        /* length first, then the position      */

     /* start the code with the length of s plus n, in decimal */
     i=strlen(s)+n;
     sprintf(actbuf,"%d",i);
     strcat(actbuf,s);
     /* change every character by its position and by n; the length of */
     /* the string is asked again each time round, and stays the same   */
     for (i=0 ; i < strlen(actbuf) ; i++) {
          if (i%3 != 0) {
               /* not a multiple of 3: subtract n, then double */
               actbuf[i]=(actbuf[i]-n)*2;
          }
          else if (i%2 != 0) {
               /* odd multiple of 3: add n, then double */
               actbuf[i]=(actbuf[i]+n)*2;
          }
          else {
               /* even multiple of 3 (including 0): just double */
               actbuf[i]=actbuf[i]*2;
          }
          /* the doubled value is an even byte; fold anything above 0x7F */
          /* back down by 0x7F (the result is then at most 0x7F) ...     */
          if (actbuf[i] > ASCII_DEL) {
               actbuf[i]-=ASCII_DEL;
          }
          /* ... lift anything below '!' (0x21) over the control */
          /* characters and the space ...                          */
          if (actbuf[i] < '!') {
               actbuf[i]+='!';
          }
          /* ... and a '~' (0x7E) is replaced by a space */
          if (actbuf[i] == '~') {
               actbuf[i]=' ';
          }
     }
     return(actbuf);
}

/*
Code generator with no caller in this build (dead code, kept because
it is in the original); what it was meant for is unknown.  The name
"counted" comes from the foundation phase *(inferred from its use of
the number n)*, not from the original, whose name is unknown.  It starts
like make_activation_code(): the number "length of s plus n" in decimal
is written to cntnum, and the text "<number><s><number><s>" goes to
cntbuf, changed character by character in the same way.  Then:

  * the first 8 digits of s, each taken as a number 0..9, are
    subtracted from characters 0..7 and again from characters 8..15
    (s must have at least 8 characters, digits expected);
  * characters 5 and 8 (counting from 0) are exchanged with characters
    len-7 and len-12, and the string goes through mix_code_bytes();
  * the digits of the number are subtracted from the first characters
    once more, and the result is folded into capital letters.

Where a subtraction goes below zero, 250 is added (not 256, so this is
not a plain wrap-around within the byte range; the author probably
meant 256 *(inferred)*).  The code is cut to 10 characters.  Returns
cntbuf.  Nothing checks the lengths: s and the number together must fit
half of cntbuf (19 characters).
*/
#ifdef GCWINNT
char *                             /*   returns cntbuf                     */
#else
STATIC char *                      /*   returns cntbuf                     */
#endif
make_counted_code(                 /* 10-letter code from s and a number   */
char *s,                           /*   input text, at least 8 digits      */
int n)                             /*   number mixed into the code         */
{
     int i;                        /* length first, then the position      */
     int len;                      /* length of the text in cntbuf         */
     int dig;                      /* digit value being subtracted         */
     int val;                      /* character value after subtracting    */

     /* the number "length of s plus n", and the text built from it:  */
     /* number, s, number, s                                          */
     i=strlen(s)+n;
     sprintf(cntnum,"%d",i);
     strcpy(cntbuf,cntnum);
     strcat(cntbuf,s);
     strcat(cntbuf,cntnum);
     strcat(cntbuf,s);
     /* change every character by its position and by n, exactly as */
     /* make_activation_code() does                                 */
     for (i=0 ; i < strlen(cntbuf) ; i++) {
          if (i%3 != 0) {
               cntbuf[i]=(cntbuf[i]-n)*2;
          }
          else if (i%2 != 0) {
               cntbuf[i]=(cntbuf[i]+n)*2;
          }
          else {
               cntbuf[i]=cntbuf[i]*2;
          }
          if (cntbuf[i] > ASCII_DEL) {
               cntbuf[i]-=ASCII_DEL;
          }
          if (cntbuf[i] < '!') {
               cntbuf[i]+='!';
          }
          if (cntbuf[i] == '~') {
               cntbuf[i]=' ';
          }
     }
     /* subtract the first 8 digits of s from characters 0..7 and from */
     /* characters 8..15 (n is reused as the loop counter; the number  */
     /* is not needed any more)                                        */
     for (n=0 ; n < COUNTED_DIGITS ; n++) {
          /* this digit of s as a value 0..9 (no check that it is one) */
          dig=s[n]-'0';
          /* subtract it; (sic) below zero 250 is added, not 256 */
          val=cntbuf[n]-dig;
          if (val < 0) {
               val+=COUNTED_WRAP;
          }
          cntbuf[n]=val;
          /* the same digit from the character 8 places on */
          val=cntbuf[n+COUNTED_DIGITS]-dig;
          if (val < 0) {
               val+=COUNTED_WRAP;
          }
          cntbuf[n+COUNTED_DIGITS]=val;
     }
     /* exchange characters 5 and 8 with two counted from the end, then */
     /* mix with the salt 11 (arbitrary)                                 */
     len=strlen(cntbuf);
     swap_code_bytes(cntbuf,5,len-7);
     swap_code_bytes(cntbuf,8,len-12);
     mix_code_bytes(cntbuf,11);
     /* subtract the digits of the number from the first characters, */
     /* with the same wrap of 250                                    */
     for (n=0 ; n < strlen(cntnum) ; n++) {
          val=cntbuf[n];
          dig=cntnum[n]-'0';
          val-=dig;
          if (val < 0) {
               val+=COUNTED_WRAP;
          }
          cntbuf[n]=val;
     }
     /* capital letters only (below 'A' add 9, above 'Z' subtract 9), */
     /* 10 characters long                                             */
     fold_code_letters(cntbuf,9,9);
     cntbuf[CODE_LEN]='\0';
     return(cntbuf);
}

/*
Generates the code that authorises a connection from a given IP
address.  The caller, user_ip_is_authorized() in LJNSUPP (called from
ljngame_sttrou), finds the line of WCCDMA.SYS that starts with the
user's IP address (the channel's TCP_IP text variable), takes the next
word of that line (at most 8 characters) and the rest of the line, and
passes the address and that word here.  The result must equal the rest
of the line, otherwise the connection is not authorised
(lookup_ip_in_wccdma_sys() reads the file).

The code is "<part><text><part reversed><text reversed>".  Four pairs
of characters are exchanged and the string goes through the helper
function mix_code_bytes().  Then the code is shortened to half its
length by adding to each character k the character at position 2k+1
(a last character without a partner is dropped), and it is folded into
capital letters.  The code is therefore half as long as the text it
was made from, 23 characters for an address of 15 characters and a word
of 8.  The registration number is passed in "bturno" but never used
(CONFIRMED: its two argument words, [bp+6] and [bp+8], are never read),
so the code for an IP address does not depend on it.  Returns tcpbuf.

Nothing checks the lengths: tcpbuf holds 49 characters, which is enough
for an address of 15 characters and a word of 8 (the caller cuts the
word to 8).  The swap positions assume a text of at least 14
characters, which any dotted address and a word give *(inferred)*.
The two backward copies compare only the offset parts of the pointers
(CONFIRMED, 20:0CCC-0CCF and 20:0CEB-0CEE), so they would not stop if
a string started at offset 0 of its segment; the strings that the
caller passes are a stack buffer and the text variable's value
*(the second inferred)*.
*/
char *                             /*   returns tcpbuf (a static buffer)   */
make_tcpip_code(                   /* the code for an IP address           */
char *bturno,                      /*   BBS registration number (unused)   */
char *text,                        /*   the IP address text                */
char *part)                        /*   the word after it in WCCDMA.SYS    */
{
     char *dst;                    /* writes the code into tcpbuf          */
     char *tp;                     /* reads "text"                         */
     char *pp;                     /* reads "part"                         */
     int len;                      /* length of the code                   */

     /* clear the result buffer, so that no old code is left in it */
     setmem(tcpbuf,sizeof(tcpbuf),0);
     dst=tcpbuf;
     tp=text;
     pp=part;
     /* "part" forwards, then "text" forwards ... */
     while (*pp != '\0') {
          *dst++=*pp++;
     }
     pp--;                         /* back onto part's last character      */
     while (*tp != '\0') {
          *dst++=*tp++;
     }
     /* ... then "part" backwards and "text" backwards */
     while (pp >= part) {
          *dst++=*pp--;
     }
     tp--;                         /* back onto text's last character      */
     while (tp >= text) {
          *dst++=*tp--;
     }
     *dst='\0';
     /* exchange four pairs of characters: the first of each pair is */
     /* counted from the start of the code, the second from its end  */
     /* (len-1 is the last character); then mix with the salt 19     */
     /* (all of these numbers are arbitrary constants of the author) */
     len=strlen(tcpbuf);
     swap_code_bytes(tcpbuf,2,len-3);
     swap_code_bytes(tcpbuf,5,len-8);
     swap_code_bytes(tcpbuf,8,len-1);
     swap_code_bytes(tcpbuf,13,len-13);
     mix_code_bytes(tcpbuf,19);
     /* halve the code: character k gets the character at 2k+1 added */
     /* (dst is the character k, tp the one at 2k+1)                  */
     dst=tcpbuf;
     tp=tcpbuf;
     tp++;                         /* start at character 1                 */
     while (*tp != '\0') {
          *dst=*dst+*tp;
          dst++;
          tp++;
          /* skip the character in between, if there is one */
          if (*tp != '\0') {
               tp++;
          }
     }
     /* the code ends after the last sum */
     *dst='\0';
     /* capital letters only: below 'A' add 4, above 'Z' subtract 9 */
     fold_code_letters(tcpbuf,4,9);
     return(tcpbuf);
}

/*
Code generator with no caller in this build (dead code, kept because
it is in the original).  The same as make_palindrome_code_a() with
other scrambling constants: palindrome of the input, characters 1 and 5
exchanged, mixed, folded into capital letters and cut to 10 characters.
The same limits apply (at most 15 characters of input, at least 5 for a
full code, nothing checked, and a backward copy that compares only the
offsets of the pointers).  Returns palbbuf.
*/
STATIC char *                      /*   returns palbbuf                    */
make_palindrome_code_b(            /* second palindrome code variant       */
char *s)                           /*   input text                         */
{
     char *src;                    /* reads the input                      */
     char *dst;                    /* writes the palindrome into palbbuf   */

     src=s;
     dst=palbbuf;
     /* copy the input forwards, then backwards (as in the code above) */
     while (*src != '\0') {
          *dst=*src;
          dst++;
          src++;
     }
#ifdef GCWINNT
     src--;
     while (src >= s) {
          *dst=*src;
          dst++;
          src--;
#else
     while (--src >= s) {
          *dst++=*src;
#endif
     }
     *dst='\0';
     /* swap characters 1 and 5 (counted from 0) ... */
     swap_code_bytes(palbbuf,1,5);
     /* ... mix with the salt 20 ... */
     mix_code_bytes(palbbuf,20);
     /* ... fold into capital letters (add 10 below 'A', subtract 10 */
     /* above 'Z') ...                                                */
     fold_code_letters(palbbuf,10,10);
     /* ... and cut the code to its first 10 characters */
     palbbuf[CODE_LEN]='\0';
     return(palbbuf);
}

/*
Generates the activation code of an add-on.  It is called by the
LJNUTIL function is_addon_activated(), which passes the BBS registration
number (bturno), the add-on number and a 10-character secret key that it
holds for each add-on.  The caller then looks for the result in
WCCADDON.SYS, the file of codes that the sysop was sold, with
match_addon_sys_text() in LJNMISC1.  (The number that WCCADDON.SYS uses
for an add-on is not always the add-on number: add-on 2 is number 1
there.)  Returns NULL, which the caller treats as "not activated",
unless the key has exactly 10 characters and the registration number
exactly 8.

The code is "<bturno><key><bturno reversed><key reversed>" (36
characters).  The decimal digits of the add-on number are then added
to it repeatedly: to the first characters, then, skipping one
character, to the next ones, and so on to the end.  Two pairs of
characters are exchanged.  Add-on 2 (Dragon's Teeth, as named by the
function get_addon_name()) exchanges a third pair and gets a code of 16
characters; every other add-on exchanges a different third pair and
gets a 10-character code.  Both are mixed (salt 22) and folded into
capital letters (below 'A' add 7, above 'Z' subtract 7), and the code is
cut at the length given.  Returns addbuf.

The loops that copy the code backwards compare only the offset parts of
the pointers (CONFIRMED, 20:0F2E-0F31 and 20:0F4D-0F50), so they would
not stop if bturno or the key started at offset 0 of its segment; the
caller passes the kernel's registration number text (bturno) and a
stack array, which do not *(inferred)*.
*/
char *                             /*   returns addbuf, or NULL            */
make_addon_code(                   /* the activation code of an add-on     */
char *bturno,                      /*   BBS registration number, 8 digits  */
long addon,                        /*   add-on number                      */
char *key)                         /*   the add-on's 10-character key      */
{
     char *dst;                    /* writes the code into addbuf          */
     char *kp;                     /* reads the key                        */
     char *bp;                     /* reads bturno, later the digits       */
     char digits[16];              /* the add-on number in decimal         */

     /* refuse keys and registration numbers of the wrong length */
#ifdef GCWINNT
     if (strlen(key) != ADDON_KEY_LEN) {
          return(NULL);
     }
     if (strlen(bturno) != BTURNO_LEN) {
#else
     if (strlen(key) != ADDON_KEY_LEN || strlen(bturno) != BTURNO_LEN) {
#endif
          return(NULL);
     }
     /* clear the result buffer, so that no old code is left in it, */
     /* and write the add-on number as text                          */
     setmem(addbuf,sizeof(addbuf),0);
     sprintf(digits,"%ld",addon);
     dst=addbuf;
     kp=key;
     bp=bturno;
     /* registration number and key forwards ... */
     while (*bp != '\0') {
          *dst++=*bp++;
     }
     bp--;                         /* back onto bturno's last character    */
     while (*kp != '\0') {
          *dst++=*kp++;
     }
     /* ... then both backwards */
     while (bp >= bturno) {
          *dst++=*bp--;
     }
     kp--;                         /* back onto the key's last character   */
     while (kp >= key) {
          *dst++=*kp--;
     }
     *dst='\0';
     /*
     Add the digits of the add-on number to the code, again and again:
     the first digit goes to the first character, the next to the next
     one, and so on; after each run of digits one character is skipped
     and the run starts again (add-on 12 changes characters 0 and 1,
     skips 2, changes 3 and 4, skips 5, ...).  (sic) When the
     code ends in the middle of a run, the outer loop's dst++ steps over
     the terminator and the loop goes on past it.  With a 36-character
     code that cannot happen for add-on numbers of one or two digits
     (runs of 1+1 or 2+1 characters divide 36), which covers every
     add-on the module asks for.
     */
     for (dst=addbuf ; *dst != '\0' ; dst++) {
          for (bp=digits ; *dst != '\0' && *bp != '\0' ; bp++,dst++) {
               *dst+=*bp-'0';
          }
     }
     /* exchange two pairs of characters (the same for every add-on): */
     /* characters 1 and 19, and characters 7 and 18                   */
     swap_code_bytes(addbuf,1,19);
     swap_code_bytes(addbuf,7,18);
     if (addon == ADDON_DRAGONS_TEETH) {
          /* Dragon's Teeth: one more pair (13 and 27), then mix and */
          /* fold as for the others, and keep a 16-character code     */
          swap_code_bytes(addbuf,13,27);
          mix_code_bytes(addbuf,22);
          fold_code_letters(addbuf,7,7);
          addbuf[DRAGON_CODE_LEN]='\0';
     }
     else {
          /* every other add-on: another pair (3 and 10), mix and fold */
          /* the same way, and keep a 10-character code                */
          swap_code_bytes(addbuf,3,10);
          mix_code_bytes(addbuf,22);
          fold_code_letters(addbuf,7,7);
          addbuf[CODE_LEN]='\0';
     }
     return(addbuf);
}
