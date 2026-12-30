/***************************************************************************
 *                                                                         *
 *   LJNPARSE.C                                                            *
 *                                                                         *
 *   MajorMUD command word parser.  parse_command() takes the first word   *
 *   a player typed in the realm and works out, letter by letter, which    *
 *   game command it is.  Most commands may be abbreviated ("AT" for       *
 *   ATTACK, "INVO" for INVOKE); the accepted forms are listed with the    *
 *   CMD_ codes in majormud.h.  It stores the command's code through its   *
 *   first argument (CMD_NONE when nothing matches) and returns 1 on a     *
 *   match, 0 otherwise.  Words starting with P, R, S, T, U and W are      *
 *   handed to the helpers parse_p_command() ... parse_w_command().        *
 *   handle_commands() (LJNCMDS) runs the command for the code, and        *
 *   several command functions call parse_command() again on their own     *
 *   arguments.  The file has no variables and no text of its own.         *
 *                                                                         *
 **************************************************************************/

#include "gcomm.h"
#include "majorbbs.h"
#include "majormud.h"

/*
This file has no data of its own.  The code never reads its data segment:
it only loads DS at the top of each function (huge model; 7 loads of
seg38, 5:0007 and the like), and its empty data segment ends up at
seg38:0000, where LJNBKGND's variables begin.  So
nothing is declared here and the functions use no string literals.

All seven functions are exported (EXPORT, majormud.h); there are no
file-local (STATIC) functions and no function-static variables.
*/

/*
Works out which game command a player typed.  word is the first word of
the player's input in the realm; parse_command() looks at it letter by
letter, ignoring case, and stores the command's code through cmd: one of
the CMD_ numbers in majormud.h (CMD_NONE when the word is no command).
It returns 1 when a command was recognised and 0 when not.

It is called by handle_commands() (LJNCMDS) for the lines players type in
the game, and also by ljngame_sttrou(), ljndun(), find_user_name() and
several cmd_...() functions (cmd_look, cmd_open, cmd_bash, cmd_lock, ...)
on words of their own.  The cmd_...() functions call it on the word after
the command ("LOOK NORTH", "OPEN EAST") to find out whether it names a
direction: codes 0-9 (CMD_NORTH ... CMD_DOWN, the ones below CMD_NONE) are
the same numbers as the DIR_ exit directions in majormud.h, so such a code
can index room.exits[] directly (LJNCMDA.C).  The uses in LJNGAME
(ljngame_sttrou, ljndun, find_user_name) were not checked for this file.

How it works.  The code is one big decision tree with no tables: a switch
on the first letter, and below it, for every further letter, either a
switch on that letter or a test for the one letter that may follow.  As
soon as the letters typed so far identify a command, its code is stored
in *cmd; then, if the word ends there, the parser stops and that is the
result.  Otherwise the next letter is checked, and a letter that does not
fit sets CMD_NONE.  That is how abbreviations work: "AT", "ATT", "ATTA",
"ATTAC" and "ATTACK" all give CMD_ATTACK, while "ATX" or "ATTACKS" give
no command.  (A comment such as not "ATT"... beside a CMD_NONE gives the
letters matched so far, ending with the one that did not fit.)  How short
a word may be is decided command by command (the CMD_ list in majormud.h
shows every accepted form).  A few words take any text after their first
letter: "'" and "-" (broadcast), "/" (whisper) and ">" (direct message).
Words starting with P, R, S, T, U and W are handed to the helpers
parse_p_command() ... parse_w_command(), which work in the same way.

Original quirks, kept as they were (marked (sic) where they happen):
  * KILLBLOW: after "KIL" the parser expects L-L-B-L-O, so KIL, KILL and
    KILLLBLO work but KILLBLOW typed in full is no command.
  * BORROW: after the full word it checks word[6] and then word[8]
    (instead of word[7]), so "BORROW" plus two more characters is still
    BORROW, and "BORROW" plus one character reads one byte past the end
    of the word.
  * VERBOSE: any word starting with "VERB" means VERBOSE, whatever
    follows; and any word starting with "VERS" means VERSION.
  * NORTH and QUIT may only be typed as "N"/"Q" or in full: "NO", "NOR"
    and "NORT" are no command, and "QU", "QUI" and "QUIE" mean QUIET.
*/
int EXPORT
parse_command(                     /* which command does a word name?      */
int *cmd,                          /*   where to store the CMD_ code       */
char *word)                        /*   the word the player typed          */
{
#ifndef GCWINNT
     /* nothing recognised yet */
#endif
     *cmd=CMD_NONE;
#ifndef GCWINNT
     /* an empty word is no command */
#endif
     if (word[0] != '\0') {
#ifndef GCWINNT
          /* what follows depends on the first letter */
#endif
          switch (toupper(word[0])) {
#ifndef GCWINNT
          case '\'':
          case '-':
               /* "'text" and "-text" broadcast the text to everyone */
               *cmd=CMD_BROADCAST;
               break;
#endif
          case '?':
#ifndef GCWINNT
               /* "?" on its own asks for help */
#endif
               *cmd=CMD_HELP;
#ifndef GCWINNT
               /* "?" must end here: anything longer is no command */
#endif
               if (word[1] != '\0') {
                    *cmd=CMD_NONE;
               }
               break;
          case '>':
#ifndef GCWINNT
               /* ">text" sends a direct message to another player */
#endif
               *cmd=CMD_DIRECTMSG;
               break;
          case '/':
#ifndef GCWINNT
               /* "/name text" whispers to another player */
#endif
               *cmd=CMD_WHISPER;
               break;
#ifdef GCWINNT
          case '\'':
          case '-':
               *cmd=CMD_BROADCAST;
               break;
#endif
          case 'A':
#ifdef GCWINNT
               *cmd=CMD_ATTACK;
#else
               /*
               "A"...: ATTACK, BASH, ACTION, AID, APPRAISE, ARM, ASK, AUCTION,
               AUTOCOMBAT
               */
               *cmd=CMD_ATTACK;             /* "A" on its own means ATTACK */
#endif
               if (word[1] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "A"? */
#endif
               switch (toupper(word[1])) {
               case 'T':
#ifndef GCWINNT
                    /* "AT" to "ATTACK": ATTACK */
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'T':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'A':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'C':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'K':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[2]) != 'T') {
                         *cmd=CMD_NONE;                    /* not "ATT"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[3] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[3]) != 'A') {
                         *cmd=CMD_NONE;                   /* not "ATTA"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'C') {
                         *cmd=CMD_NONE;                  /* not "ATTAC"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'K') {
                         *cmd=CMD_NONE;                 /* not "ATTACK"... */
                         break;
                    }
                    /* "ATTACK" must end here: anything longer is no command */
                    if (word[6] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               case 'C':
#ifndef GCWINNT
                    /* "AC" to "ACTION": ACTION */
#endif
                    *cmd=CMD_ACTION;
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'T':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'I':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'O':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'N':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[2]) != 'T') {
                         *cmd=CMD_NONE;                    /* not "ACT"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[3] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[3]) != 'I') {
                         *cmd=CMD_NONE;                   /* not "ACTI"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'O') {
                         *cmd=CMD_NONE;                  /* not "ACTIO"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'N') {
                         *cmd=CMD_NONE;                 /* not "ACTION"... */
                         break;
                    }
                    /* "ACTION" must end here: anything longer is no command */
                    if (word[6] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               case 'U':
#ifndef GCWINNT
                    /* "AU"...: ATTACK, AUCTION, AUTOCOMBAT */
                    /* "AU" on its own: ATTACK */
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifndef GCWINNT
                    /* which letter follows "AU"? */
#endif
                    switch (toupper(word[2])) {
                    case 'C':
#ifndef GCWINNT
                         /* "AUC" to "AUCTION": AUCTION */
#endif
                         *cmd=CMD_AUCTION;
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'T':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'I':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'O':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'N':
                                             if (word[7] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[3]) != 'T') {
                              *cmd=CMD_NONE;              /* not "AUCT"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[4] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[4]) != 'I') {
                              *cmd=CMD_NONE;             /* not "AUCTI"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'O') {
                              *cmd=CMD_NONE;            /* not "AUCTIO"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'N') {
                              *cmd=CMD_NONE;           /* not "AUCTION"... */
                              break;
                         }
                         /*
                         "AUCTION" must end here: anything longer is no command
                         */
                         if (word[7] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    case 'T':
#ifndef GCWINNT
                         /* "AUT" to "AUTOCOMBAT": AUTOCOMBAT */
#endif
                         *cmd=CMD_AUTOCOMBAT;
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'O':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'C':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'O':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'M':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'B':
                                                  if (word[8] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[8])) {
                                                  case 'A':
                                                       if (word[9] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[9])) {
                                                       case 'T':
                                                            if (word[10] != '\0') {
                                                                 *cmd=CMD_NONE;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[3]) != 'O') {
                              *cmd=CMD_NONE;              /* not "AUTO"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'P':
                    *cmd=CMD_APPRAISE;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'P':
                         if (word[3] == '\0') {
#else
                         if (word[4] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'R':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'A':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'I':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'S':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'E':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[4]) != 'C') {
                              *cmd=CMD_NONE;             /* not "AUTOC"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'L':
                    *cmd=CMD_BASH;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'L':
                         if (word[3] == '\0') {
#else
                         if (word[5] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'O':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'U':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'T':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[5]) != 'O') {
                              *cmd=CMD_NONE;            /* not "AUTOCO"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'I':
                    *cmd=CMD_AID;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'D':
                         if (word[3] != '\0') {
#else
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'M') {
                              *cmd=CMD_NONE;           /* not "AUTOCOM"... */
                              break;
                         }
                         if (word[7] == '\0') {
                              break;
                         }
                         if (toupper(word[7]) != 'B') {
                              *cmd=CMD_NONE;          /* not "AUTOCOMB"... */
                              break;
                         }
                         if (word[8] == '\0') {
                              break;
                         }
                         if (toupper(word[8]) != 'A') {
                              *cmd=CMD_NONE;         /* not "AUTOCOMBA"... */
                              break;
                         }
                         if (word[9] == '\0') {
                              break;
                         }
                         if (toupper(word[9]) != 'T') {
                              *cmd=CMD_NONE;        /* not "AUTOCOMBAT"... */
                              break;
                         }
                         /*
                         "AUTOCOMBAT" must end here: anything longer is no
                         command
                         */
                         if (word[10] != '\0') {
#endif
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
                    break;
#ifndef GCWINNT
               case 'P':
                    /* "AP" to "APPRAISE": APPRAISE */
                    *cmd=CMD_APPRAISE;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'P') {
                         *cmd=CMD_NONE;                    /* not "APP"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'R') {
                         *cmd=CMD_NONE;                   /* not "APPR"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'A') {
                         *cmd=CMD_NONE;                  /* not "APPRA"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'I') {
                         *cmd=CMD_NONE;                 /* not "APPRAI"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'S') {
                         *cmd=CMD_NONE;                /* not "APPRAIS"... */
                         break;
                    }
                    if (word[7] == '\0') {
                         break;
                    }
                    if (toupper(word[7]) != 'E') {
                         *cmd=CMD_NONE;               /* not "APPRAISE"... */
                         break;
                    }
                    /*
                    "APPRAISE" must end here: anything longer is no command
                    */
                    if (word[8] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'L':
                    /* "AL" to "ALLOUT": BASH */
                    *cmd=CMD_BASH;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'L') {
                         *cmd=CMD_NONE;                    /* not "ALL"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'O') {
                         *cmd=CMD_NONE;                   /* not "ALLO"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'U') {
                         *cmd=CMD_NONE;                  /* not "ALLOU"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'T') {
                         *cmd=CMD_NONE;                 /* not "ALLOUT"... */
                         break;
                    }
                    /* "ALLOUT" must end here: anything longer is no command */
                    if (word[6] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'I':
                    /* "AI" to "AID": AID */
                    *cmd=CMD_AID;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'D') {
                         *cmd=CMD_NONE;                    /* not "AID"... */
                         break;
                    }
                    /* "AID" must end here: anything longer is no command */
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
#endif
               case 'S':
#ifndef GCWINNT
                    /* "AS" to "ASK": ASK */
#endif
                    *cmd=CMD_ASK;
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'K':
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
#else
                    if (toupper(word[2]) != 'K') {
                         *cmd=CMD_NONE;                    /* not "ASK"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
#else
                    }
                    /* "ASK" must end here: anything longer is no command */
                    if (word[3] != '\0') {
#endif
                         *cmd=CMD_NONE;
#ifdef GCWINNT
                         break;
#endif
                    }
                    break;
               case 'R':
#ifndef GCWINNT
                    /* "AR" to "ARM": ARM */
#endif
                    *cmd=CMD_ARM;
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'M':
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
#else
                    if (toupper(word[2]) != 'M') {
                         *cmd=CMD_NONE;                    /* not "ARM"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
#else
                    }
                    /* "ARM" must end here: anything longer is no command */
                    if (word[3] != '\0') {
#endif
                         *cmd=CMD_NONE;
#ifdef GCWINNT
                         break;
#endif
                    }
                    break;
               case 'A':
#ifndef GCWINNT
                    /* "AA": BASH */
#endif
                    *cmd=CMD_BASH;
#ifndef GCWINNT
                    /* "AA" must end here: anything longer is no command */
#endif
                    if (word[2] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
#ifdef GCWINNT
                    *cmd=CMD_NONE;
#else
                    *cmd=CMD_NONE;                 /* no other letter fits */
#endif
                    break;
               }
               break;
          case 'B':
#ifdef GCWINNT
               *cmd=CMD_NONE;
#else
               /*
               "B"...: BACKRANK, BACKSTAB, BANKBOOK, BASH, BROADGANG, BORROW,
               BROADCAST, BREAK, BRIEF, BUY
               */
               *cmd=CMD_NONE;              /* "B" on its own is no command */
#endif
               if (word[1] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "B"? */
#endif
               switch (toupper(word[1])) {
               case 'A':
#ifndef GCWINNT
                    /* "BA"...: BACKRANK, BACKSTAB, BANKBOOK, BASH */
                    /* "BA" on its own: no command */
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifndef GCWINNT
                    /* which letter follows "BA"? */
#endif
                    switch (toupper(word[2])) {
                    case 'C':
#ifndef GCWINNT
                         /* "BAC"...: BACKRANK, BACKSTAB */
                         /* "BAC" on its own: no command */
#endif
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'K':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'R':
                                   *cmd=CMD_BACKRANK;
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'A':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'N':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'K':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'S':
                                   *cmd=CMD_BACKSTAB;
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'T':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'A':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'B':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[3]) != 'K') {
                              *cmd=CMD_NONE;              /* not "BACK"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    case 'S':
                         *cmd=CMD_BASH;
                         if (word[3] == '\0') {
#else
                         /* "BACK" on its own: no command */
                         if (word[4] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'H':
                              if (word[4] != '\0') {
#else
                         /* which letter follows "BACK"? */
                         switch (toupper(word[4])) {
                         case 'R':
                              /* "BACKR" to "BACKRANK": BACKRANK */
                              *cmd=CMD_BACKRANK;
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'A') {
                                   *cmd=CMD_NONE;       /* not "BACKRA"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'N') {
                                   *cmd=CMD_NONE;      /* not "BACKRAN"... */
                                   break;
                              }
                              if (word[7] == '\0') {
                                   break;
                              }
                              if (toupper(word[7]) != 'K') {
                                   *cmd=CMD_NONE;     /* not "BACKRANK"... */
                                   break;
                              }
                              /*
                              "BACKRANK" must end here: anything longer is no
                              command
                              */
                              if (word[8] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'S':
                              /* "BACKS" to "BACKSTAB": BACKSTAB */
                              *cmd=CMD_BACKSTAB;
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'T') {
                                   *cmd=CMD_NONE;       /* not "BACKST"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'A') {
                                   *cmd=CMD_NONE;      /* not "BACKSTA"... */
                                   break;
                              }
                              if (word[7] == '\0') {
                                   break;
                              }
                              if (toupper(word[7]) != 'B') {
                                   *cmd=CMD_NONE;     /* not "BACKSTAB"... */
                                   break;
                              }
                              /*
                              "BACKSTAB" must end here: anything longer is no
                              command
                              */
                              if (word[8] != '\0') {
#endif
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
#ifndef GCWINNT
                    case 'S':
                         /* "BAS" to "BASH": BASH */
                         *cmd=CMD_BASH;
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'H') {
                              *cmd=CMD_NONE;              /* not "BASH"... */
                              break;
                         }
                         /*
                         "BASH" must end here: anything longer is no command
                         */
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
#endif
                    case 'N':
#ifndef GCWINNT
                         /* "BAN" to "BANKBOOK": BANKBOOK */
#endif
                         *cmd=CMD_BANKBOOK;
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'K':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'B':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'O':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'O':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'K':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[3]) != 'K') {
                              *cmd=CMD_NONE;              /* not "BANK"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[4] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[4]) != 'B') {
                              *cmd=CMD_NONE;             /* not "BANKB"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'O') {
                              *cmd=CMD_NONE;            /* not "BANKBO"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'O') {
                              *cmd=CMD_NONE;           /* not "BANKBOO"... */
                              break;
                         }
                         if (word[7] == '\0') {
                              break;
                         }
                         if (toupper(word[7]) != 'K') {
                              *cmd=CMD_NONE;          /* not "BANKBOOK"... */
                              break;
                         }
                         /*
                         "BANKBOOK" must end here: anything longer is no
                         command
                         */
                         if (word[8] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    case 'L':
#ifndef GCWINNT
                         /* "BAL" to "BALANCE": BANKBOOK */
#endif
                         *cmd=CMD_BANKBOOK;
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'A':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'N':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'C':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'E':
                                             if (word[7] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[3]) != 'A') {
                              *cmd=CMD_NONE;              /* not "BALA"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'O':
                    *cmd=CMD_BORROW;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'R':
                         if (word[3] == '\0') {
#else
                         if (word[4] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'R':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'O':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'W':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        if (word[8] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[4]) != 'N') {
                              *cmd=CMD_NONE;             /* not "BALAN"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'R':
                    if (word[2] != '\0') {
                         switch (toupper(word[2])) {
                         case 'I':
                              *cmd=CMD_BRIEF;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'F':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'E':
                              *cmd=CMD_BREAK;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'A':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'K':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'O':
                              *cmd=CMD_BROADCAST;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'A':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'D':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'C':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'A':
                                                  if (word[7] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[7])) {
                                                  case 'S':
                                                       if (word[8] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[8])) {
                                                       case 'T':
                                                            if (word[9] != '\0') {
                                                                 *cmd=CMD_NONE;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        case 'G':
                                             *cmd=CMD_BROADGANG;
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'A':
                                                  if (word[7] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[7])) {
                                                  case 'N':
                                                       if (word[8] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[8])) {
                                                       case 'G':
                                                            if (word[9] != '\0') {
                                                                 *cmd=CMD_NONE;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (word[5] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                    }
                    else {
                         *cmd=CMD_BROADCAST;
                    }
                    break;
               case 'U':
                    *cmd=CMD_BUY;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'Y':
                         if (word[3] != '\0') {
#else
                         if (toupper(word[5]) != 'C') {
                              *cmd=CMD_NONE;            /* not "BALANC"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'E') {
                              *cmd=CMD_NONE;           /* not "BALANCE"... */
                              break;
                         }
                         /*
                         "BALANCE" must end here: anything longer is no command
                         */
                         if (word[7] != '\0') {
#endif
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
                    break;
#ifndef GCWINNT
               case 'O':
                    /* "BO"...: BORROW */
                    *cmd=CMD_BORROW;       /* "BO" on its own means BORROW */
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'R') {
                         *cmd=CMD_NONE;                    /* not "BOR"... */
                         break;
                    }
                    /* "BOR" on its own: BORROW */
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'R') {
                         *cmd=CMD_NONE;                   /* not "BORR"... */
                         break;
                    }
                    /* "BORR" on its own: BORROW */
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'O') {
                         *cmd=CMD_NONE;                  /* not "BORRO"... */
                         break;
                    }
                    /* "BORRO" on its own: BORROW */
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'W') {
                         *cmd=CMD_NONE;                 /* not "BORROW"... */
                         break;
                    }
                    /* "BORROW" on its own: BORROW */
                    if (word[6] == '\0') {
                         break;
                    }
                    /*
                    (sic) "BORROW" should end here, but after word[6] the code
                    tests word[8] instead of word[7].  So "BORROW" plus two
                    more characters is still BORROW, three or more give no
                    command, and with exactly one more character the result
                    depends on the byte after the end of the word, which is
                    read here
                    */
                    if (word[8] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'R':
                    /* "BR"...: BROADCAST, BREAK, BRIEF, BROADGANG */
                    /* "BR" on its own means BROADCAST (the else below) */
                    if (word[2] != '\0') {
                         /* which letter follows "BR"? */
                         switch (toupper(word[2])) {
                         case 'I':
                              /* "BRI" to "BRIEF": BRIEF */
                              *cmd=CMD_BRIEF;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'E') {
                                   *cmd=CMD_NONE;         /* not "BRIE"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'F') {
                                   *cmd=CMD_NONE;        /* not "BRIEF"... */
                                   break;
                              }
                              /*
                              "BRIEF" must end here: anything longer is no
                              command
                              */
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'E':
                              /* "BRE" to "BREAK": BREAK */
                              *cmd=CMD_BREAK;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'A') {
                                   *cmd=CMD_NONE;         /* not "BREA"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'K') {
                                   *cmd=CMD_NONE;        /* not "BREAK"... */
                                   break;
                              }
                              /*
                              "BREAK" must end here: anything longer is no
                              command
                              */
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'O':
                              /* "BRO"...: BROADCAST, BROADGANG */
                              /* "BRO" on its own means BROADCAST */
                              *cmd=CMD_BROADCAST;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'A') {
                                   *cmd=CMD_NONE;         /* not "BROA"... */
                                   break;
                              }
                              /* "BROA" on its own: BROADCAST */
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'D') {
                                   *cmd=CMD_NONE;        /* not "BROAD"... */
                                   break;
                              }
                              /* "BROAD" on its own: BROADCAST */
                              if (word[5] == '\0') {
                                   break;
                              }
                              /* which letter follows "BROAD"? */
                              switch (toupper(word[5])) {
                              case 'C':
                                   /* "BROADC" to "BROADCAST": BROADCAST */
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[6]) != 'A') {
                                        *cmd=CMD_NONE; /* not "BROADCA"... */
                                        break;
                                   }
                                   if (word[7] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[7]) != 'S') {
                                        /* not "BROADCAS"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   if (word[8] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[8]) != 'T') {
                                        /* not "BROADCAST"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   /*
                                   "BROADCAST" must end here: anything longer
                                   is no command
                                   */
                                   if (word[9] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              case 'G':
                                   /* "BROADG" to "BROADGANG": BROADGANG */
                                   *cmd=CMD_BROADGANG;
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[6]) != 'A') {
                                        *cmd=CMD_NONE; /* not "BROADGA"... */
                                        break;
                                   }
                                   if (word[7] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[7]) != 'N') {
                                        /* not "BROADGAN"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   if (word[8] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[8]) != 'G') {
                                        /* not "BROADGANG"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   /*
                                   "BROADGANG" must end here: anything longer
                                   is no command
                                   */
                                   if (word[9] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;  /* no other letter fits */
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;       /* no other letter fits */
                              break;
                         }
                         break;
                    }
                    else {
                         *cmd=CMD_BROADCAST;            /* "BR" on its own */
                    }
                    break;
               case 'U':
                    /* "BU" to "BUY": BUY */
                    *cmd=CMD_BUY;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'Y') {
                         *cmd=CMD_NONE;                    /* not "BUY"... */
                         break;
                    }
                    /* "BUY" must end here: anything longer is no command */
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
#endif
               case 'S':
#ifndef GCWINNT
                    /* "BS": BACKSTAB */
#endif
                    *cmd=CMD_BACKSTAB;
#ifndef GCWINNT
                    /* "BS" must end here: anything longer is no command */
#endif
                    if (word[2] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'G':
#ifndef GCWINNT
                    /* "BG": BROADGANG */
#endif
                    *cmd=CMD_BROADGANG;
#ifndef GCWINNT
                    /* "BG" must end here: anything longer is no command */
#endif
                    if (word[2] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
#ifdef GCWINNT
                    *cmd=CMD_NONE;
#else
                    *cmd=CMD_NONE;                 /* no other letter fits */
#endif
                    break;
               }
               break;
          case 'C':
#ifdef GCWINNT
               *cmd=CMD_NONE;
#else
               /* "C"...: CAST, CLOSE, CREATE */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "C" on its own means CAST (the else below) */
#endif
               if (word[1] != '\0') {
#ifndef GCWINNT
                    /* which letter follows "C"? */
#endif
                    switch (toupper(word[1])) {
                    case 'A':
#ifndef GCWINNT
                         /* "CA" to "CAST": CAST */
#endif
                         *cmd=CMD_CAST;
                         if (word[2] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[2])) {
                         case 'S':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'T':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[2]) != 'S') {
                              *cmd=CMD_NONE;               /* not "CAS"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[3] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[3]) != 'T') {
                              *cmd=CMD_NONE;              /* not "CAST"... */
                              break;
                         }
                         /*
                         "CAST" must end here: anything longer is no command
                         */
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    case 'L':
#ifndef GCWINNT
                         /* "CL" to "CLOSE": CLOSE */
#endif
                         *cmd=CMD_CLOSE;
                         if (word[2] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[2])) {
                         case 'O':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'S':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'E':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[2]) != 'O') {
                              *cmd=CMD_NONE;               /* not "CLO"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[3] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[3]) != 'S') {
                              *cmd=CMD_NONE;              /* not "CLOS"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'E') {
                              *cmd=CMD_NONE;             /* not "CLOSE"... */
                              break;
                         }
                         /*
                         "CLOSE" must end here: anything longer is no command
                         */
                         if (word[5] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    case 'R':
#ifndef GCWINNT
                         /* "CR" to "CREATE": CREATE */
#endif
                         *cmd=CMD_CREATE;
                         if (word[2] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[2])) {
                         case 'E':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'A':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'E':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[2]) != 'E') {
                              *cmd=CMD_NONE;               /* not "CRE"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[3] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[3]) != 'A') {
                              *cmd=CMD_NONE;              /* not "CREA"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'T') {
                              *cmd=CMD_NONE;             /* not "CREAT"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'E') {
                              *cmd=CMD_NONE;            /* not "CREATE"... */
                              break;
                         }
                         /*
                         "CREATE" must end here: anything longer is no command
                         */
                         if (word[6] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
#ifndef GCWINNT
                    break;
#endif
               }
               else {
#ifdef GCWINNT
                    *cmd=CMD_CAST;
#else
                    *cmd=CMD_CAST;                       /* "C" on its own */
#endif
               }
               break;
          case 'D':
#ifdef GCWINNT
               *cmd=CMD_NONE;
#else
               /*
               "D"...: DOWN, DEFEND, DEMOTE, DEPOSIT, DISARM, DISBAND, DISMISS,
               DONATE, DRAG, DRINK, DROP
               */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "D" on its own means DOWN (the else below) */
#endif
               if (word[1] != '\0') {
#ifndef GCWINNT
                    /* which letter follows "D"? */
#endif
                    switch (toupper(word[1])) {
                    case 'R':
#ifndef GCWINNT
                         /* "DR"...: DRAG, DRINK, DROP */
                         /* "DR" on its own: no command */
#endif
                         if (word[2] == '\0') {
                              break;
                         }
#ifndef GCWINNT
                         /* which letter follows "DR"? */
#endif
                         switch (toupper(word[2])) {
                         case 'I':
#ifndef GCWINNT
                              /* "DRI" to "DRINK": DRINK */
#endif
                              *cmd=CMD_DRINK;
                              if (word[3] == '\0') {
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'N':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'K':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
#else
                              if (toupper(word[3]) != 'N') {
                                   *cmd=CMD_NONE;         /* not "DRIN"... */
#endif
                                   break;
#ifdef GCWINNT
                              default:
                                   *cmd=CMD_NONE;
#else
                              }
                              if (word[4] == '\0') {
#endif
                                   break;
#ifndef GCWINNT
                              }
                              if (toupper(word[4]) != 'K') {
                                   *cmd=CMD_NONE;        /* not "DRINK"... */
                                   break;
                              }
                              /*
                              "DRINK" must end here: anything longer is no
                              command
                              */
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
#endif
                              }
                              break;
                         case 'O':
#ifndef GCWINNT
                              /* "DRO" to "DROP": DROP */
#endif
                              *cmd=CMD_DROP;
                              if (word[3] == '\0') {
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'P':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
#else
                              if (toupper(word[3]) != 'P') {
                                   *cmd=CMD_NONE;         /* not "DROP"... */
#endif
                                   break;
#ifdef GCWINNT
                              default:
#else
                              }
                              /*
                              "DROP" must end here: anything longer is no
                              command
                              */
                              if (word[4] != '\0') {
#endif
                                   *cmd=CMD_NONE;
#ifdef GCWINNT
                                   break;
#endif
                              }
                              break;
                         case 'A':
#ifndef GCWINNT
                              /* "DRA" to "DRAG": DRAG */
#endif
                              *cmd=CMD_DRAG;
                              if (word[3] == '\0') {
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'G':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
#else
                              if (toupper(word[3]) != 'G') {
                                   *cmd=CMD_NONE;         /* not "DRAG"... */
#endif
                                   break;
                              }
#ifdef GCWINNT
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'O':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'W':
                              *cmd=CMD_DOWN;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'N':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'N':
                              *cmd=CMD_DONATE;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'A':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'E':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'E':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'P':
                              *cmd=CMD_DEPOSIT;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'O':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'S':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'I':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'T':
                                                  if (word[7] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'F':
                              *cmd=CMD_DEFEND;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'N':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'D':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'M':
                              *cmd=CMD_DEMOTE;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'O':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'E':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'I':
                         *cmd=CMD_DISARM;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'S':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'A':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'R':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'M':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'M':
                                   *cmd=CMD_DISMISS;
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'I':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'S':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'S':
                                                  if (word[7] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'B':
                                   *cmd=CMD_DISBAND;
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'A':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'N':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'D':
                                                  if (word[7] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
               }
               else {
                    *cmd=CMD_DOWN;
               }
               break;
          case 'E':
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'A':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'S':
                              *cmd=CMD_EAST;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'T':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'T':
                              *cmd=CMD_EAT;
                              if (word[3] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'Q':
                         *cmd=CMD_EQUIP;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'U':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'I':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'P':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'X':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'I':
                              *cmd=CMD_EXITS;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'T':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'S':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'P':
                              *cmd=CMD_EXPERIENCE;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'R':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'I':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'E':
                                                  if (word[7] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[7])) {
                                                  case 'N':
                                                       if (word[8] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[8])) {
                                                       case 'C':
                                                            if (word[9] == '\0') {
                                                                 break;
                                                            }
                                                            switch (toupper(word[9])) {
                                                            case 'E':
                                                                 if (word[10] != '\0') {
                                                                      *cmd=CMD_NONE;
                                                                 }
                                                                 break;
                                                            default:
                                                                 *cmd=CMD_NONE;
                                                                 break;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
               }
               else {
                    *cmd=CMD_EAST;
               }
               break;
          case 'F':
               *cmd=CMD_NONE;
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'I':
                    *cmd=CMD_FIRE;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'R':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'E':
#else
                              /*
                              "DRAG" must end here: anything longer is no
                              command
                              */
#endif
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'O':
                    *cmd=CMD_FOLLOW;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'L':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'L':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'O':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'W':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'R':
                         *cmd=CMD_NONE;
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'C':
                              *cmd=CMD_BASH;
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'E':
                                   if (word[5] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'G':
                              *cmd=CMD_FORGIVE;
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'E':
                                   *cmd=CMD_FORGET;
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'T':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'I':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'V':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'E':
                                             if (word[7] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'E':
                    *cmd=CMD_FEEDBACK;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'E':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'D':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'B':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'A':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'C':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'K':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'R':
                    *cmd=CMD_FRONTRANK;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
#endif
                    case 'O':
#ifdef GCWINNT
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'N':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'T':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'R':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'A':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'N':
                                                  if (word[8] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[8])) {
                                                  case 'K':
                                                       if (word[9] != '\0') {
                                                            *cmd=CMD_NONE;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'G':
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'B':
                         *cmd=CMD_BROADGANG;
#else
                         /* "DO"...: DONATE, DOWN */
                         /* "DO" on its own: no command */
#endif
                         if (word[2] == '\0') {
                              break;
                         }
#ifndef GCWINNT
                         /* which letter follows "DO"? */
#endif
                         switch (toupper(word[2])) {
#ifndef GCWINNT
                         case 'W':
                              /* "DOW" to "DOWN": DOWN */
                              *cmd=CMD_DOWN;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'N') {
                                   *cmd=CMD_NONE;         /* not "DOWN"... */
                                   break;
                              }
                              /*
                              "DOWN" must end here: anything longer is no
                              command
                              */
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'N':
                              /* "DON" to "DONATE": DONATE */
                              *cmd=CMD_DONATE;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'A') {
                                   *cmd=CMD_NONE;         /* not "DONA"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'T') {
                                   *cmd=CMD_NONE;        /* not "DONAT"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'E') {
                                   *cmd=CMD_NONE;       /* not "DONATE"... */
                                   break;
                              }
                              /*
                              "DONATE" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
#endif
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
                    case 'E':
#ifdef GCWINNT
                         *cmd=CMD_GET;
#else
                         /* "DE"...: DEFEND, DEMOTE, DEPOSIT */
                         /* "DE" on its own: no command */
#endif
                         if (word[2] == '\0') {
                              break;
                         }
#ifndef GCWINNT
                         /* which letter follows "DE"? */
#endif
                         switch (toupper(word[2])) {
#ifndef GCWINNT
                         case 'P':
                              /* "DEP" to "DEPOSIT": DEPOSIT */
                              *cmd=CMD_DEPOSIT;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'O') {
                                   *cmd=CMD_NONE;         /* not "DEPO"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'S') {
                                   *cmd=CMD_NONE;        /* not "DEPOS"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'I') {
                                   *cmd=CMD_NONE;       /* not "DEPOSI"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'T') {
                                   *cmd=CMD_NONE;      /* not "DEPOSIT"... */
                                   break;
                              }
                              /*
                              "DEPOSIT" must end here: anything longer is no
                              command
                              */
                              if (word[7] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'F':
                              /* "DEF" to "DEFEND": DEFEND */
                              *cmd=CMD_DEFEND;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'E') {
                                   *cmd=CMD_NONE;         /* not "DEFE"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'N') {
                                   *cmd=CMD_NONE;        /* not "DEFEN"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'D') {
                                   *cmd=CMD_NONE;       /* not "DEFEND"... */
                                   break;
                              }
                              /*
                              "DEFEND" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'M':
                              /* "DEM" to "DEMOTE": DEMOTE */
                              *cmd=CMD_DEMOTE;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'O') {
                                   *cmd=CMD_NONE;         /* not "DEMO"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'T') {
                                   *cmd=CMD_NONE;        /* not "DEMOT"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'E') {
                                   *cmd=CMD_NONE;       /* not "DEMOTE"... */
                                   break;
                              }
                              /*
                              "DEMOTE" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;       /* no other letter fits */
                              break;
                         }
                         break;
                    case 'I':
                         /* "DI"...: DISARM, DISBAND, DISMISS */
                         *cmd=CMD_DISARM;  /* "DI" on its own means DISARM */
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'S') {
                              *cmd=CMD_NONE;               /* not "DIS"... */
                              break;
                         }
                         /* "DIS" on its own: DISARM */
                         if (word[3] == '\0') {
                              break;
                         }
                         /* which letter follows "DIS"? */
                         switch (toupper(word[3])) {
                         case 'A':
                              /* "DISA" to "DISARM": DISARM */
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'R') {
                                   *cmd=CMD_NONE;        /* not "DISAR"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'M') {
                                   *cmd=CMD_NONE;       /* not "DISARM"... */
                                   break;
                              }
                              /*
                              "DISARM" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'M':
                              /* "DISM" to "DISMISS": DISMISS */
                              *cmd=CMD_DISMISS;
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'I') {
                                   *cmd=CMD_NONE;        /* not "DISMI"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'S') {
                                   *cmd=CMD_NONE;       /* not "DISMIS"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'S') {
                                   *cmd=CMD_NONE;      /* not "DISMISS"... */
                                   break;
                              }
                              /*
                              "DISMISS" must end here: anything longer is no
                              command
                              */
                              if (word[7] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'B':
                              /* "DISB" to "DISBAND": DISBAND */
                              *cmd=CMD_DISBAND;
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'A') {
                                   *cmd=CMD_NONE;        /* not "DISBA"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'N') {
                                   *cmd=CMD_NONE;       /* not "DISBAN"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'D') {
                                   *cmd=CMD_NONE;      /* not "DISBAND"... */
                                   break;
                              }
                              /*
                              "DISBAND" must end here: anything longer is no
                              command
                              */
                              if (word[7] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;       /* no other letter fits */
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;            /* no other letter fits */
                         break;
                    }
                    break;
               }
               else {
                    *cmd=CMD_DOWN;                       /* "D" on its own */
               }
               break;
          case 'E':
               /* "E"...: EAST, EAT, EQUIP, EXITS, EXPERIENCE */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "E" on its own means EAST (the else below) */
               if (word[1] != '\0') {
                    /* which letter follows "E"? */
                    switch (toupper(word[1])) {
                    case 'A':
                         /* "EA"...: EAST, EAT */
                         /* "EA" on its own: no command */
                         if (word[2] == '\0') {
                              break;
                         }
                         /* which letter follows "EA"? */
                         switch (toupper(word[2])) {
                         case 'S':
                              /* "EAS" to "EAST": EAST */
                              *cmd=CMD_EAST;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'T') {
                                   *cmd=CMD_NONE;         /* not "EAST"... */
                                   break;
                              }
                              /*
                              "EAST" must end here: anything longer is no
                              command
                              */
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
#endif
                         case 'T':
#ifndef GCWINNT
                              /* "EAT": EAT */
                              *cmd=CMD_EAT;
                              /*
                              "EAT" must end here: anything longer is no
                              command
                              */
#endif
                              if (word[3] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
#ifdef GCWINNT
                    case 'I':
                         *cmd=CMD_GIVE;
#else
                    case 'Q':
                         /* "EQ" to "EQUIP": EQUIP */
                         *cmd=CMD_EQUIP;
#endif
                         if (word[2] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[2])) {
                         case 'V':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[2]) != 'U') {
                              *cmd=CMD_NONE;               /* not "EQU"... */
#endif
                              break;
                         }
#ifndef GCWINNT
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'I') {
                              *cmd=CMD_NONE;              /* not "EQUI"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'P') {
                              *cmd=CMD_NONE;             /* not "EQUIP"... */
                              break;
                         }
                         /*
                         "EQUIP" must end here: anything longer is no command
                         */
                         if (word[5] != '\0') {
                              *cmd=CMD_NONE;
                         }
#endif
                         break;
#ifdef GCWINNT
                    case 'U':
                         *cmd=CMD_GUARD;
#else
                    case 'X':
                         /* "EX"...: EXITS, EXPERIENCE */
                         /* "EX" on its own: no command */
#endif
                         if (word[2] == '\0') {
                              break;
                         }
#ifndef GCWINNT
                         /* which letter follows "EX"? */
#endif
                         switch (toupper(word[2])) {
#ifdef GCWINNT
                         case 'A':
#else
                         case 'I':
                              /* "EXI" to "EXITS": EXITS */
                              *cmd=CMD_EXITS;
#endif
                              if (word[3] == '\0') {
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'R':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'D':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
#else
                              if (toupper(word[3]) != 'T') {
                                   *cmd=CMD_NONE;         /* not "EXIT"... */
#endif
                                   break;
                              }
#ifndef GCWINNT
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'S') {
                                   *cmd=CMD_NONE;        /* not "EXITS"... */
                                   break;
                              }
                              /*
                              "EXITS" must end here: anything longer is no
                              command
                              */
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'L':
                         if (word[2] == '\0') {
                              break;
                         }
                         *cmd=CMD_GLOBAL;
                         switch (toupper(word[2])) {
                         case 'O':
#else
                         case 'P':
                              /* "EXP" to "EXPERIENCE": EXPERIENCE */
                              *cmd=CMD_EXPERIENCE;
#endif
                              if (word[3] == '\0') {
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'B':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'A':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'L':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
#else
                              if (toupper(word[3]) != 'E') {
                                   *cmd=CMD_NONE;         /* not "EXPE"... */
#endif
                                   break;
#ifdef GCWINNT
                              default:
                                   *cmd=CMD_NONE;
#else
                              }
                              if (word[4] == '\0') {
#endif
                                   break;
#ifndef GCWINNT
                              }
                              if (toupper(word[4]) != 'R') {
                                   *cmd=CMD_NONE;        /* not "EXPER"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'I') {
                                   *cmd=CMD_NONE;       /* not "EXPERI"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'E') {
                                   *cmd=CMD_NONE;      /* not "EXPERIE"... */
                                   break;
                              }
                              if (word[7] == '\0') {
                                   break;
                              }
                              if (toupper(word[7]) != 'N') {
                                   *cmd=CMD_NONE;     /* not "EXPERIEN"... */
                                   break;
                              }
                              if (word[8] == '\0') {
                                   break;
                              }
                              if (toupper(word[8]) != 'C') {
                                   *cmd=CMD_NONE;    /* not "EXPERIENC"... */
                                   break;
                              }
                              if (word[9] == '\0') {
                                   break;
                              }
                              if (toupper(word[9]) != 'E') {
                                   *cmd=CMD_NONE;   /* not "EXPERIENCE"... */
                                   break;
                              }
                              /*
                              "EXPERIENCE" must end here: anything longer is no
                              command
                              */
                              if (word[10] != '\0') {
                                   *cmd=CMD_NONE;
#endif
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'O':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'S':
                              *cmd=CMD_GOSSIP;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'S':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'I':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'P':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'R':
                         *cmd=CMD_GREET;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'E':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
#ifndef GCWINNT
                    break;
#endif
               }
               else {
#ifdef GCWINNT
                    *cmd=CMD_GET;
#else
                    *cmd=CMD_EAST;                       /* "E" on its own */
#endif
               }
               break;
#ifdef GCWINNT
          case 'H':
               *cmd=CMD_NONE;
#else
          case 'F':
               /*
               "F"...: FEEDBACK, FIRE, FOLLOW, BASH, FORGIVE, FORGET, FRONTRANK
               */
               *cmd=CMD_NONE;              /* "F" on its own is no command */
#endif
               if (word[1] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "F"? */
#endif
               switch (toupper(word[1])) {
#ifdef GCWINNT
               case 'E':
                    if (word[2] != '\0') {
                         switch (toupper(word[2])) {
                         case 'A':
                              *cmd=CMD_HEALTH;
                              if (word[3] == '\0') {
#else
               case 'I':
                    /* "FI" to "FIRE": FIRE */
                    *cmd=CMD_FIRE;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'R') {
                         *cmd=CMD_NONE;                    /* not "FIR"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'E') {
                         *cmd=CMD_NONE;                   /* not "FIRE"... */
                         break;
                    }
                    /* "FIRE" must end here: anything longer is no command */
                    if (word[4] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'O':
                    /* "FO"...: FOLLOW, BASH, FORGIVE, FORGET */
                    *cmd=CMD_FOLLOW;       /* "FO" on its own means FOLLOW */
                    if (word[2] == '\0') {
                         break;
                    }
                    /* which letter follows "FO"? */
                    switch (toupper(word[2])) {
                    case 'L':
                         /* "FOL" to "FOLLOW": FOLLOW */
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'L') {
                              *cmd=CMD_NONE;              /* not "FOLL"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'O') {
                              *cmd=CMD_NONE;             /* not "FOLLO"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'W') {
                              *cmd=CMD_NONE;            /* not "FOLLOW"... */
                              break;
                         }
                         /*
                         "FOLLOW" must end here: anything longer is no command
                         */
                         if (word[6] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'R':
                         /* "FOR"...: BASH, FORGIVE, FORGET */
                         *cmd=CMD_NONE;  /* "FOR" on its own is no command */
                         if (word[3] == '\0') {
                              break;
                         }
                         /* which letter follows "FOR"? */
                         switch (toupper(word[3])) {
                         case 'C':
                              /* "FORC" to "FORCE": BASH */
                              *cmd=CMD_BASH;
                              if (word[4] == '\0') {
#endif
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'L':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'H':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
#else
                              if (toupper(word[4]) != 'E') {
                                   *cmd=CMD_NONE;        /* not "FORCE"... */
#endif
                                   break;
                              }
#ifndef GCWINNT
                              /*
                              "FORCE" must end here: anything longer is no
                              command
                              */
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
#endif
                              break;
#ifdef GCWINNT
                         case 'L':
                              *cmd=CMD_HELP;
                              if (word[3] == '\0') {
#else
                         case 'G':
                              /* "FORG"...: FORGIVE, FORGET */
                              /* "FORG" on its own means FORGIVE */
                              *cmd=CMD_FORGIVE;
                              if (word[4] == '\0') {
#endif
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[3])) {
                              case 'P':
                                   if (word[4] != '\0') {
#else
                              /* which letter follows "FORG"? */
                              switch (toupper(word[4])) {
                              case 'E':
                                   /* "FORGE" to "FORGET": FORGET */
                                   *cmd=CMD_FORGET;
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[5]) != 'T') {
                                        *cmd=CMD_NONE;  /* not "FORGET"... */
                                        break;
                                   }
                                   /*
                                   "FORGET" must end here: anything longer is
                                   no command
                                   */
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              case 'I':
                                   /* "FORGI" to "FORGIVE": FORGIVE */
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[5]) != 'V') {
                                        *cmd=CMD_NONE;  /* not "FORGIV"... */
                                        break;
                                   }
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[6]) != 'E') {
                                        *cmd=CMD_NONE; /* not "FORGIVE"... */
                                        break;
                                   }
                                   /*
                                   "FORGIVE" must end here: anything longer is
                                   no command
                                   */
                                   if (word[7] != '\0') {
#endif
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
#ifdef GCWINNT
                                   *cmd=CMD_NONE;
#else
                                   *cmd=CMD_NONE;  /* no other letter fits */
#endif
                                   break;
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
#ifdef GCWINNT
                    }
                    else {
                         *cmd=CMD_HEALTH;
#else
                         break;
                    default:
                         *cmd=CMD_NONE;            /* no other letter fits */
                         break;
#endif
                    }
                    break;
#ifdef GCWINNT
               case 'I':
#else
               case 'E':
                    /* "FE" to "FEEDBACK": FEEDBACK */
                    *cmd=CMD_FEEDBACK;
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'D':
                         *cmd=CMD_HIDE;
#else
                    if (toupper(word[2]) != 'E') {
                         *cmd=CMD_NONE;                    /* not "FEE"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'D') {
                         *cmd=CMD_NONE;                   /* not "FEED"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'B') {
                         *cmd=CMD_NONE;                  /* not "FEEDB"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'A') {
                         *cmd=CMD_NONE;                 /* not "FEEDBA"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'C') {
                         *cmd=CMD_NONE;                /* not "FEEDBAC"... */
                         break;
                    }
                    if (word[7] == '\0') {
                         break;
                    }
                    if (toupper(word[7]) != 'K') {
                         *cmd=CMD_NONE;               /* not "FEEDBACK"... */
                         break;
                    }
                    /*
                    "FEEDBACK" must end here: anything longer is no command
                    */
                    if (word[8] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'R':
                    /* "FR" to "FRONTRANK": FRONTRANK */
                    *cmd=CMD_FRONTRANK;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'O') {
                         *cmd=CMD_NONE;                    /* not "FRO"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'N') {
                         *cmd=CMD_NONE;                   /* not "FRON"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'T') {
                         *cmd=CMD_NONE;                  /* not "FRONT"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'R') {
                         *cmd=CMD_NONE;                 /* not "FRONTR"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'A') {
                         *cmd=CMD_NONE;                /* not "FRONTRA"... */
                         break;
                    }
                    if (word[7] == '\0') {
                         break;
                    }
                    if (toupper(word[7]) != 'N') {
                         *cmd=CMD_NONE;               /* not "FRONTRAN"... */
                         break;
                    }
                    if (word[8] == '\0') {
                         break;
                    }
                    if (toupper(word[8]) != 'K') {
                         *cmd=CMD_NONE;              /* not "FRONTRANK"... */
                         break;
                    }
                    /*
                    "FRONTRANK" must end here: anything longer is no command
                    */
                    if (word[9] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;                 /* no other letter fits */
                    break;
               }
               break;
          case 'G':
               /* "G"...: GET, BROADGANG, GIVE, GLOBAL, GOSSIP, GREET, GUARD */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "G" on its own means GET (the else below) */
               if (word[1] != '\0') {
                    /* which letter follows "G"? */
                    switch (toupper(word[1])) {
                    case 'B':
                         /* "GB": BROADGANG */
                         *cmd=CMD_BROADGANG;
                         if (word[2] == '\0') {
                              break;
                         }
                         /* which letter follows "GB"? */
                         switch (toupper(word[2])) {
                         default:
                              *cmd=CMD_NONE;       /* no other letter fits */
                              break;
                         }
                         break;
                    case 'E':
                         /* "GE" to "GET": GET */
                         *cmd=CMD_GET;
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'T') {
                              *cmd=CMD_NONE;               /* not "GET"... */
                              break;
                         }
                         /*
                         "GET" must end here: anything longer is no command
                         */
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'I':
                         /* "GI" to "GIVE": GIVE */
                         *cmd=CMD_GIVE;
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'V') {
                              *cmd=CMD_NONE;               /* not "GIV"... */
                              break;
                         }
#endif
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'E':
#else
                         if (toupper(word[3]) != 'E') {
                              *cmd=CMD_NONE;              /* not "GIVE"... */
                              break;
                         }
                         /*
                         "GIVE" must end here: anything longer is no command
                         */
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'U':
                         /* "GU" to "GUARD": GUARD */
                         *cmd=CMD_GUARD;
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'A') {
                              *cmd=CMD_NONE;               /* not "GUA"... */
                              break;
                         }
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'R') {
                              *cmd=CMD_NONE;              /* not "GUAR"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'D') {
                              *cmd=CMD_NONE;             /* not "GUARD"... */
                              break;
                         }
                         /*
                         "GUARD" must end here: anything longer is no command
                         */
                         if (word[5] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'L':
                         /* "GLO" to "GLOBAL": GLOBAL */
                         /* "GL" on its own: no command */
                         if (word[2] == '\0') {
                              break;
                         }
                         *cmd=CMD_GLOBAL;
                         if (toupper(word[2]) != 'O') {
                              *cmd=CMD_NONE;               /* not "GLO"... */
                              break;
                         }
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'B') {
                              *cmd=CMD_NONE;              /* not "GLOB"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'A') {
                              *cmd=CMD_NONE;             /* not "GLOBA"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'L') {
                              *cmd=CMD_NONE;            /* not "GLOBAL"... */
                              break;
                         }
                         /*
                         "GLOBAL" must end here: anything longer is no command
                         */
                         if (word[6] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'O':
                         /* "GOS" to "GOSSIP": GOSSIP */
                         /* "GO" on its own: no command */
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'S') {
                              *cmd=CMD_NONE;               /* not "GOS"... */
                              break;
                         }
                         *cmd=CMD_GOSSIP;
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'S') {
                              *cmd=CMD_NONE;              /* not "GOSS"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'I') {
                              *cmd=CMD_NONE;             /* not "GOSSI"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'P') {
                              *cmd=CMD_NONE;            /* not "GOSSIP"... */
                              break;
                         }
                         /*
                         "GOSSIP" must end here: anything longer is no command
                         */
                         if (word[6] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'R':
                         /* "GR" to "GREET": GREET */
                         *cmd=CMD_GREET;
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'E') {
                              *cmd=CMD_NONE;               /* not "GRE"... */
                              break;
                         }
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'E') {
                              *cmd=CMD_NONE;              /* not "GREE"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'T') {
                              *cmd=CMD_NONE;             /* not "GREET"... */
                              break;
                         }
                         /*
                         "GREET" must end here: anything longer is no command
                         */
                         if (word[5] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;            /* no other letter fits */
                         break;
                    }
                    break;
               }
               else {
                    *cmd=CMD_GET;                        /* "G" on its own */
               }
               break;
          case 'H':
               /* "H"...: HEALTH, HELP, HIDE, HUNT */
               *cmd=CMD_NONE;              /* "H" on its own is no command */
               if (word[1] == '\0') {
                    break;
               }
               /* which letter follows "H"? */
               switch (toupper(word[1])) {
               case 'E':
                    /* "HE"...: HEALTH, HELP */
                    /* "HE" on its own means HEALTH (the else below) */
                    if (word[2] != '\0') {
                         /* which letter follows "HE"? */
                         switch (toupper(word[2])) {
                         case 'A':
                              /* "HEA" to "HEALTH": HEALTH */
                              *cmd=CMD_HEALTH;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'L') {
                                   *cmd=CMD_NONE;         /* not "HEAL"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'T') {
                                   *cmd=CMD_NONE;        /* not "HEALT"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'H') {
                                   *cmd=CMD_NONE;       /* not "HEALTH"... */
                                   break;
                              }
                              /*
                              "HEALTH" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'L':
                              /* "HEL" to "HELP": HELP */
                              *cmd=CMD_HELP;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'P') {
                                   *cmd=CMD_NONE;         /* not "HELP"... */
                                   break;
                              }
                              /*
                              "HELP" must end here: anything longer is no
                              command
                              */
#endif
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    else {
                         *cmd=CMD_HEALTH;               /* "HE" on its own */
                    }
                    break;
               case 'I':
                    /* "HID" to "HIDE": HIDE */
                    /* "HI" on its own: no command */
                    if (word[2] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[2]) != 'D') {
                         *cmd=CMD_NONE;                    /* not "HID"... */
                         break;
                    }
                    *cmd=CMD_HIDE;
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'E') {
                         *cmd=CMD_NONE;                   /* not "HIDE"... */
                         break;
                    }
                    /* "HIDE" must end here: anything longer is no command */
                    if (word[4] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               case 'U':
#ifndef GCWINNT
                    /* "HU" to "HUNT": HUNT */
#endif
                    *cmd=CMD_HUNT;
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'N':
#else
                    if (toupper(word[2]) != 'N') {
                         *cmd=CMD_NONE;                    /* not "HUN"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'T') {
                         *cmd=CMD_NONE;                   /* not "HUNT"... */
                         break;
                    }
                    /* "HUNT" must end here: anything longer is no command */
                    if (word[4] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;                 /* no other letter fits */
                    break;
               }
               break;
          case 'I':
               /* "I"...: INVENTORY, IDENTITY, INVITE, INVOKE */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "I" on its own means INVENTORY (the else below) */
               if (word[1] != '\0') {
                    /* which letter follows "I"? */
                    switch (toupper(word[1])) {
                    case 'D':
                         /* "ID" to "IDENTITY": IDENTITY */
                         *cmd=CMD_IDENTITY;
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'E') {
                              *cmd=CMD_NONE;               /* not "IDE"... */
                              break;
                         }
#endif
                         if (word[3] == '\0') {
                              break;
                         }
#ifndef GCWINNT
                         if (toupper(word[3]) != 'N') {
                              *cmd=CMD_NONE;              /* not "IDEN"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'T') {
                              *cmd=CMD_NONE;             /* not "IDENT"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'I') {
                              *cmd=CMD_NONE;            /* not "IDENTI"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'T') {
                              *cmd=CMD_NONE;           /* not "IDENTIT"... */
                              break;
                         }
                         if (word[7] == '\0') {
                              break;
                         }
                         if (toupper(word[7]) != 'Y') {
                              *cmd=CMD_NONE;          /* not "IDENTITY"... */
                              break;
                         }
                         /*
                         "IDENTITY" must end here: anything longer is no
                         command
                         */
                         if (word[8] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'N':
                         /* "IN"...: INVENTORY, INVITE, INVOKE */
                         /* "IN" on its own: no command */
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'V') {
                              *cmd=CMD_NONE;               /* not "INV"... */
                              break;
                         }
                         /* "INV" on its own: no command */
                         if (word[3] == '\0') {
                              break;
                         }
                         /* which letter follows "INV"? */
#endif
                         switch (toupper(word[3])) {
#ifdef GCWINNT
                         case 'T':
#else
                         case 'E':
                              /* "INVE" to "INVENTORY": INVENTORY */
                              *cmd=CMD_INVENTORY;
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'N') {
                                   *cmd=CMD_NONE;        /* not "INVEN"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'T') {
                                   *cmd=CMD_NONE;       /* not "INVENT"... */
                                   break;
                              }
                              if (word[6] == '\0') {
                                   break;
                              }
                              if (toupper(word[6]) != 'O') {
                                   *cmd=CMD_NONE;      /* not "INVENTO"... */
                                   break;
                              }
                              if (word[7] == '\0') {
                                   break;
                              }
                              if (toupper(word[7]) != 'R') {
                                   *cmd=CMD_NONE;     /* not "INVENTOR"... */
                                   break;
                              }
                              if (word[8] == '\0') {
                                   break;
                              }
                              if (toupper(word[8]) != 'Y') {
                                   *cmd=CMD_NONE;    /* not "INVENTORY"... */
                                   break;
                              }
                              /*
                              "INVENTORY" must end here: anything longer is no
                              command
                              */
                              if (word[9] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'I':
                              /* "INVI" to "INVITE": INVITE */
                              *cmd=CMD_INVITE;
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'T') {
                                   *cmd=CMD_NONE;        /* not "INVIT"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'E') {
                                   *cmd=CMD_NONE;       /* not "INVITE"... */
                                   break;
                              }
                              /*
                              "INVITE" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'O':
                              /* "INVO" to "INVOKE": INVOKE */
                              *cmd=CMD_INVOKE;
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'K') {
                                   *cmd=CMD_NONE;        /* not "INVOK"... */
                                   break;
                              }
                              if (word[5] == '\0') {
                                   break;
                              }
                              if (toupper(word[5]) != 'E') {
                                   *cmd=CMD_NONE;       /* not "INVOKE"... */
                                   break;
                              }
                              /*
                              "INVOKE" must end here: anything longer is no
                              command
                              */
                              if (word[6] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;       /* no other letter fits */
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;            /* no other letter fits */
                         break;
                    }
                    break;
               }
               else {
                    *cmd=CMD_INVENTORY;                  /* "I" on its own */
               }
               break;
          case 'J':
               /* "J"...: JOIN, JUMPKICK */
               /* "J" on its own: no command */
               if (word[1] == '\0') {
                    break;
               }
               /* which letter follows "J"? */
               switch (toupper(word[1])) {
               case 'O':
                    /* "JO" to "JOIN": JOIN */
                    *cmd=CMD_JOIN;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'I') {
                         *cmd=CMD_NONE;                    /* not "JOI"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'N') {
                         *cmd=CMD_NONE;                   /* not "JOIN"... */
                         break;
                    }
                    /* "JOIN" must end here: anything longer is no command */
                    if (word[4] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'U':
                    /* "JU" to "JUMPKICK": JUMPKICK */
                    *cmd=CMD_JUMPKICK;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'M') {
                         *cmd=CMD_NONE;                    /* not "JUM"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'P') {
                         *cmd=CMD_NONE;                   /* not "JUMP"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'K') {
                         *cmd=CMD_NONE;                  /* not "JUMPK"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'I') {
                         *cmd=CMD_NONE;                 /* not "JUMPKI"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'C') {
                         *cmd=CMD_NONE;                /* not "JUMPKIC"... */
                         break;
                    }
                    if (word[7] == '\0') {
                         break;
                    }
                    if (toupper(word[7]) != 'K') {
                         *cmd=CMD_NONE;               /* not "JUMPKICK"... */
                         break;
                    }
                    /*
                    "JUMPKICK" must end here: anything longer is no command
                    */
                    if (word[8] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;                 /* no other letter fits */
                    break;
               }
               break;
          case 'K':
               /* "K"...: KEYS, KICK, KILLBLOW */
               *cmd=CMD_NONE;              /* "K" on its own is no command */
               if (word[1] == '\0') {
                    break;
               }
               /* which letter follows "K"? */
               switch (toupper(word[1])) {
               case 'E':
                    /* "KE" to "KEYS": KEYS */
                    *cmd=CMD_KEYS;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'Y') {
                         *cmd=CMD_NONE;                    /* not "KEY"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'S') {
                         *cmd=CMD_NONE;                   /* not "KEYS"... */
                         break;
                    }
                    /* "KEYS" must end here: anything longer is no command */
                    if (word[4] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'I':
                    /* "KI"...: KICK, KILLBLOW */
                    /* "KI" on its own: no command */
                    if (word[2] == '\0') {
                         break;
                    }
                    /* which letter follows "KI"? */
                    switch (toupper(word[2])) {
                    case 'C':
                         /* "KIC" to "KICK": KICK */
                         *cmd=CMD_KICK;
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'K') {
                              *cmd=CMD_NONE;              /* not "KICK"... */
                              break;
                         }
                         /*
                         "KICK" must end here: anything longer is no command
                         */
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'L':
                         /* "KIL" to "KILLLBLO": KILLBLOW */
                         *cmd=CMD_KILLBLOW;
                         if (word[3] == '\0') {
                              break;
                         }
                         /*
                         (sic) after "KIL" the code expects L, L, B, L, O: one
                         L test too many, which shifts the rest of KILLBLOW by
                         one place.  So KIL, KILL, KILLL, KILLLB, KILLLBL and
                         KILLLBLO are accepted, but KILLBLOW typed in full is
                         no command
                         */
                         if (toupper(word[3]) != 'L') {
                              *cmd=CMD_NONE;              /* not "KILL"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'L') {
                              *cmd=CMD_NONE;             /* not "KILLL"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'B') {
                              *cmd=CMD_NONE;            /* not "KILLLB"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'L') {
                              *cmd=CMD_NONE;           /* not "KILLLBL"... */
                              break;
                         }
                         if (word[7] == '\0') {
                              break;
                         }
                         if (toupper(word[7]) != 'O') {
                              *cmd=CMD_NONE;          /* not "KILLLBLO"... */
                              break;
                         }
                         if (word[8] == '\0') {
                              break;
                         }
                         /*
                         (sic) word[7] is tested again here, for W: it is the O
                         matched just above, so this test always fails and any
                         longer word gives no command.  (In a correctly spelt
                         KILLBLOW, word[7] is the W.)
                         */
                         if (toupper(word[7]) != 'W') {
                              *cmd=CMD_NONE;     /* always: word[7] is "O" */
                              break;
                         }
                         /*
                         never reached (the test above always ends the parse);
                         meant to require the word to end after the W
                         */
                         if (word[8] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;            /* no other letter fits */
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;                 /* no other letter fits */
                    break;
               }
               break;
          case 'L':
               /* "L"...: LOOK, LEAVE, LIGHT, LIST, LOCK */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "L" on its own means LOOK (the else below) */
               if (word[1] != '\0') {
                    /* which letter follows "L"? */
                    switch (toupper(word[1])) {
                    case 'E':
                         /* "LE" to "LEAVE": LEAVE */
                         *cmd=CMD_LEAVE;
                         if (word[2] == '\0') {
                              break;
                         }
                         if (toupper(word[2]) != 'A') {
                              *cmd=CMD_NONE;               /* not "LEA"... */
                              break;
                         }
                         if (word[3] == '\0') {
                              break;
                         }
                         if (toupper(word[3]) != 'V') {
                              *cmd=CMD_NONE;              /* not "LEAV"... */
                              break;
                         }
                         if (word[4] == '\0') {
                              break;
                         }
                         if (toupper(word[4]) != 'E') {
                              *cmd=CMD_NONE;             /* not "LEAVE"... */
                              break;
                         }
                         /*
                         "LEAVE" must end here: anything longer is no command
                         */
                         if (word[5] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'I':
                         /* "LI"...: LIGHT, LIST */
                         /* "LI" on its own: no command */
                         if (word[2] == '\0') {
                              break;
                         }
                         /* which letter follows "LI"? */
                         switch (toupper(word[2])) {
                         case 'S':
                              /* "LIS" to "LIST": LIST */
                              *cmd=CMD_LIST;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'T') {
                                   *cmd=CMD_NONE;         /* not "LIST"... */
                                   break;
                              }
                              /*
                              "LIST" must end here: anything longer is no
                              command
                              */
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'G':
                              /* "LIG" to "LIGHT": LIGHT */
                              *cmd=CMD_LIGHT;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'H') {
                                   *cmd=CMD_NONE;         /* not "LIGH"... */
                                   break;
                              }
                              if (word[4] == '\0') {
                                   break;
                              }
                              if (toupper(word[4]) != 'T') {
                                   *cmd=CMD_NONE;        /* not "LIGHT"... */
                                   break;
                              }
                              /*
                              "LIGHT" must end here: anything longer is no
                              command
                              */
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;       /* no other letter fits */
                              break;
                         }
                         break;
                    case 'O':
                         /* "LO"...: LOOK, LOCK */
                         *cmd=CMD_LOOK;      /* "LO" on its own means LOOK */
                         if (word[2] == '\0') {
                              break;
                         }
                         /* which letter follows "LO"? */
                         switch (toupper(word[2])) {
                         case 'O':
                              /* "LOO" to "LOOK": LOOK */
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'K') {
                                   *cmd=CMD_NONE;         /* not "LOOK"... */
                                   break;
                              }
                              /*
                              "LOOK" must end here: anything longer is no
                              command
                              */
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         case 'C':
                              /* "LOC" to "LOCK": LOCK */
                              *cmd=CMD_LOCK;
                              if (word[3] == '\0') {
                                   break;
                              }
                              if (toupper(word[3]) != 'K') {
                                   *cmd=CMD_NONE;         /* not "LOCK"... */
                                   break;
                              }
                              /*
                              "LOCK" must end here: anything longer is no
                              command
                              */
#endif
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;       /* no other letter fits */
#endif
                              break;
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
                    break;
#ifdef GCWINNT
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'I':
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'D':
                         *cmd=CMD_IDENTITY;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'E':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'N':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'I':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'T':
                                                  if (word[7] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[7])) {
                                                  case 'Y':
                                                       if (word[8] != '\0') {
                                                            *cmd=CMD_NONE;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'N':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'V':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   *cmd=CMD_INVENTORY;
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'N':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'T':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[6])) {
                                             case 'O':
                                                  if (word[7] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[7])) {
                                                  case 'R':
                                                       if (word[8] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[8])) {
                                                       case 'Y':
                                                            if (word[9] != '\0') {
                                                                 *cmd=CMD_NONE;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'I':
                                   *cmd=CMD_INVITE;
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'E':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'O':
                                   *cmd=CMD_INVOKE;
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'K':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'E':
                                             if (word[6] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
#endif
               }
               else {
#ifdef GCWINNT
                    *cmd=CMD_INVENTORY;
               }
               break;
          case 'J':
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'O':
                    *cmd=CMD_JOIN;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'I':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'N':
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'U':
                    *cmd=CMD_JUMPKICK;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'M':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'P':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'K':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'I':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'C':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'K':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'K':
               *cmd=CMD_NONE;
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'E':
                    *cmd=CMD_KEYS;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'Y':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'S':
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'I':
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'C':
                         *cmd=CMD_KICK;
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'K':
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'L':
                         *cmd=CMD_KILLBLOW;
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'L':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'L':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'B':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'L':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'O':
                                                  if (word[8] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[7])) {
                                                  case 'W':
                                                       if (word[8] != '\0') {
                                                            *cmd=CMD_NONE;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'L':
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'E':
                         *cmd=CMD_LEAVE;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'A':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'V':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'E':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'I':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'S':
                              *cmd=CMD_LIST;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'T':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'G':
                              *cmd=CMD_LIGHT;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'H':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'O':
                         *cmd=CMD_LOOK;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'O':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'K':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'C':
                              *cmd=CMD_LOCK;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'K':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
               }
               else {
                    *cmd=CMD_LOOK;
#else
                    *cmd=CMD_LOOK;                       /* "L" on its own */
#endif
               }
               break;
          case 'M':
#ifdef GCWINNT
               *cmd=CMD_NONE;
#else
               /* "M"...: MAP, MARKUP, MESMERIZE, MEDITATE, MIDRANK */
               *cmd=CMD_NONE;              /* "M" on its own is no command */
#endif
               if (word[1] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "M"? */
#endif
               switch (toupper(word[1])) {
               case 'A':
#ifdef GCWINNT
                    *cmd=CMD_MAP;
#else
                    /* "MA"...: MAP, MARKUP */
                    *cmd=CMD_MAP;             /* "MA" on its own means MAP */
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifndef GCWINNT
                    /* which letter follows "MA"? */
#endif
                    switch (toupper(word[2])) {
                    case 'P':
#ifndef GCWINNT
                         /* "MAP": MAP */
                         /*
                         "MAP" must end here: anything longer is no command
                         */
#endif
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'R':
#ifndef GCWINNT
                         /* "MAR" to "MARKUP": MARKUP */
#endif
                         *cmd=CMD_MARKUP;
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'K':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'U':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'P':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[3]) != 'K') {
                              *cmd=CMD_NONE;              /* not "MARK"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[4] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[4]) != 'U') {
                              *cmd=CMD_NONE;             /* not "MARKU"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'P') {
                              *cmd=CMD_NONE;            /* not "MARKUP"... */
                              break;
                         }
                         /*
                         "MARKUP" must end here: anything longer is no command
                         */
                         if (word[6] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
                    break;
               case 'E':
#ifdef GCWINNT
                    *cmd=CMD_MESMERIZE;
#else
                    /* "ME"...: MESMERIZE, MEDITATE */
                    *cmd=CMD_MESMERIZE; /* "ME" on its own means MESMERIZE */
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifndef GCWINNT
                    /* which letter follows "ME"? */
#endif
                    switch (toupper(word[2])) {
                    case 'S':
#ifndef GCWINNT
                         /* "MES" to "MESMERIZE": MESMERIZE */
#endif
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'M':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'E':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'R':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'I':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'Z':
                                                  if (word[8] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[8])) {
                                                  case 'E':
                                                       if (word[9] != '\0') {
                                                            *cmd=CMD_NONE;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[3]) != 'M') {
                              *cmd=CMD_NONE;              /* not "MESM"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[4] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[4]) != 'E') {
                              *cmd=CMD_NONE;             /* not "MESME"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'R') {
                              *cmd=CMD_NONE;            /* not "MESMER"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'I') {
                              *cmd=CMD_NONE;           /* not "MESMERI"... */
                              break;
                         }
                         if (word[7] == '\0') {
                              break;
                         }
                         if (toupper(word[7]) != 'Z') {
                              *cmd=CMD_NONE;          /* not "MESMERIZ"... */
                              break;
                         }
                         if (word[8] == '\0') {
                              break;
                         }
                         if (toupper(word[8]) != 'E') {
                              *cmd=CMD_NONE;         /* not "MESMERIZE"... */
                              break;
                         }
                         /*
                         "MESMERIZE" must end here: anything longer is no
                         command
                         */
                         if (word[9] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    case 'D':
#ifndef GCWINNT
                         /* "MED" to "MEDITATE": MEDITATE */
#endif
                         *cmd=CMD_MEDITATE;
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'I':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'T':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'A':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'T':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'E':
                                                  if (word[8] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[3]) != 'I') {
                              *cmd=CMD_NONE;              /* not "MEDI"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[4] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[4]) != 'T') {
                              *cmd=CMD_NONE;             /* not "MEDIT"... */
                              break;
                         }
                         if (word[5] == '\0') {
                              break;
                         }
                         if (toupper(word[5]) != 'A') {
                              *cmd=CMD_NONE;            /* not "MEDITA"... */
                              break;
                         }
                         if (word[6] == '\0') {
                              break;
                         }
                         if (toupper(word[6]) != 'T') {
                              *cmd=CMD_NONE;           /* not "MEDITAT"... */
                              break;
                         }
                         if (word[7] == '\0') {
                              break;
                         }
                         if (toupper(word[7]) != 'E') {
                              *cmd=CMD_NONE;          /* not "MEDITATE"... */
                              break;
                         }
                         /*
                         "MEDITATE" must end here: anything longer is no
                         command
                         */
                         if (word[8] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
                    break;
               case 'I':
#ifndef GCWINNT
                    /* "MI" to "MIDRANK": MIDRANK */
#endif
                    *cmd=CMD_MIDRANK;
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'D':
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'R':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'A':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'N':
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'K':
                                             if (word[7] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[2]) != 'D') {
                         *cmd=CMD_NONE;                    /* not "MID"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[3] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[3]) != 'R') {
                         *cmd=CMD_NONE;                   /* not "MIDR"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'A') {
                         *cmd=CMD_NONE;                  /* not "MIDRA"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'N') {
                         *cmd=CMD_NONE;                 /* not "MIDRAN"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'K') {
                         *cmd=CMD_NONE;                /* not "MIDRANK"... */
                         break;
                    }
                    /*
                    "MIDRANK" must end here: anything longer is no command
                    */
                    if (word[7] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               default:
#ifdef GCWINNT
                    *cmd=CMD_NONE;
#else
                    *cmd=CMD_NONE;                 /* no other letter fits */
#endif
                    break;
               }
               break;
          case 'N':
#ifdef GCWINNT
               *cmd=CMD_NONE;
#else
               /* "N"...: NORTH, NORTHEAST, NORTHWEST */
               *cmd=CMD_NONE;                    /* nothing recognised yet */
               /* "N" on its own means NORTH (the else below) */
#endif
               if (word[1] != '\0') {
#ifndef GCWINNT
                    /* which letter follows "N"? */
#endif
                    switch (toupper(word[1])) {
                    case 'E':
#ifndef GCWINNT
                         /* "NE": NORTHEAST */
#endif
                         *cmd=CMD_NE;
#ifndef GCWINNT
                         /*
                         "NE" must end here: anything longer is no command
                         */
#endif
                         if (word[2] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'W':
#ifndef GCWINNT
                         /* "NW": NORTHWEST */
#endif
                         *cmd=CMD_NW;
#ifndef GCWINNT
                         /*
                         "NW" must end here: anything longer is no command
                         */
#endif
                         if (word[2] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'O':
#ifndef GCWINNT
                         /* "NO"...: NORTH, NORTHEAST, NORTHWEST */
                         /* "NO" on its own: no command */
#endif
                         if (word[2] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[2])) {
                         case 'R':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'T':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'H':
                                        if (word[5] != '\0') {
                                             switch (toupper(word[5])) {
                                             case 'E':
                                                  *cmd=CMD_NE;
                                                  if (word[6] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[6])) {
                                                  case 'A':
                                                       if (word[7] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[7])) {
                                                       case 'S':
                                                            if (word[8] == '\0') {
                                                                 break;
                                                            }
                                                            switch (toupper(word[8])) {
                                                            case 'T':
                                                                 if (word[9] != '\0') {
                                                                      *cmd=CMD_NONE;
                                                                 }
                                                                 break;
                                                            default:
                                                                 *cmd=CMD_NONE;
                                                                 break;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             case 'W':
                                                  *cmd=CMD_NW;
                                                  if (word[6] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[6])) {
                                                  case 'E':
                                                       if (word[7] == '\0') {
                                                            break;
                                                       }
                                                       switch (toupper(word[7])) {
                                                       case 'S':
                                                            if (word[8] == '\0') {
                                                                 break;
                                                            }
                                                            switch (toupper(word[8])) {
                                                            case 'T':
                                                                 if (word[9] != '\0') {
                                                                      *cmd=CMD_NONE;
                                                                 }
                                                                 break;
                                                            default:
                                                                 *cmd=CMD_NONE;
                                                                 break;
                                                            }
                                                            break;
                                                       default:
                                                            *cmd=CMD_NONE;
                                                            break;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                        }
                                        else {
                                             *cmd=CMD_NORTH;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[2]) != 'R') {
                              *cmd=CMD_NONE;               /* not "NOR"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
               }
               else {
                    *cmd=CMD_NORTH;
               }
               break;
          case 'O':
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'P':
                    *cmd=CMD_OPEN;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'E':
#else
                         /* "NOR" on its own: no command */
#endif
                         if (word[3] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'N':
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (toupper(word[3]) != 'T') {
                              *cmd=CMD_NONE;              /* not "NORT"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'R':
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'D':
                         *cmd=CMD_BUY;
                         if (word[3] == '\0') {
#else
                         /* "NORT" on its own: no command */
                         if (word[4] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'E':
                              if (word[4] == '\0') {
#else
                         if (toupper(word[4]) != 'H') {
                              *cmd=CMD_NONE;             /* not "NORTH"... */
                              break;
                         }
                         /* "NORTH" on its own means NORTH (the else below) */
                         if (word[5] != '\0') {
                              /* which letter follows "NORTH"? */
                              switch (toupper(word[5])) {
                              case 'E':
                                   /* "NORTHE" to "NORTHEAST": NORTHEAST */
                                   *cmd=CMD_NE;
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[6]) != 'A') {
                                        *cmd=CMD_NONE; /* not "NORTHEA"... */
                                        break;
                                   }
                                   if (word[7] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[7]) != 'S') {
                                        /* not "NORTHEAS"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   if (word[8] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[8]) != 'T') {
                                        /* not "NORTHEAST"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   /*
                                   "NORTHEAST" must end here: anything longer
                                   is no command
                                   */
                                   if (word[9] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
#endif
                                   break;
#ifdef GCWINNT
                              }
                              switch (toupper(word[4])) {
                              case 'R':
                                   if (word[5] != '\0') {
#else
                              case 'W':
                                   /* "NORTHW" to "NORTHWEST": NORTHWEST */
                                   *cmd=CMD_NW;
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[6]) != 'E') {
                                        *cmd=CMD_NONE; /* not "NORTHWE"... */
                                        break;
                                   }
                                   if (word[7] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[7]) != 'S') {
                                        /* not "NORTHWES"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   if (word[8] == '\0') {
                                        break;
                                   }
                                   if (toupper(word[8]) != 'T') {
                                        /* not "NORTHWEST"... */
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   /*
                                   "NORTHWEST" must end here: anything longer
                                   is no command
                                   */
                                   if (word[9] != '\0') {
#endif
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
#ifdef GCWINNT
                                   *cmd=CMD_NONE;
#else
                                   *cmd=CMD_NONE;  /* no other letter fits */
#endif
                                   break;
                              }
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
                              break;
#else
                         }
                         else {
                              *cmd=CMD_NORTH;        /* "NORTH" on its own */
#endif
                         }
                         break;
                    default:
#ifdef GCWINNT
                         *cmd=CMD_NONE;
#else
                         *cmd=CMD_NONE;            /* no other letter fits */
#endif
                         break;
                    }
                    break;
#ifndef GCWINNT
               }
               else {
                    *cmd=CMD_NORTH;                      /* "N" on its own */
               }
               break;
          case 'O':
               /* "O"...: OPEN, BUY */
               /* "O" on its own: no command */
               if (word[1] == '\0') {
                    break;
               }
               /* which letter follows "O"? */
               switch (toupper(word[1])) {
               case 'P':
                    /* "OP" to "OPEN": OPEN */
                    *cmd=CMD_OPEN;
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'E') {
                         *cmd=CMD_NONE;                    /* not "OPE"... */
                         break;
                    }
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'N') {
                         *cmd=CMD_NONE;                   /* not "OPEN"... */
                         break;
                    }
                    /* "OPEN" must end here: anything longer is no command */
                    if (word[4] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'R':
                    /* "ORD" to "ORDER": BUY */
                    /* "OR" on its own: no command */
                    if (word[2] == '\0') {
                         break;
                    }
                    if (toupper(word[2]) != 'D') {
                         *cmd=CMD_NONE;                    /* not "ORD"... */
                         break;
                    }
                    *cmd=CMD_BUY;
                    if (word[3] == '\0') {
                         break;
                    }
                    if (toupper(word[3]) != 'E') {
                         *cmd=CMD_NONE;                   /* not "ORDE"... */
                         break;
                    }
                    if (word[4] == '\0') {
                         break;
                    }
                    if (toupper(word[4]) != 'R') {
                         *cmd=CMD_NONE;                  /* not "ORDER"... */
                         break;
                    }
                    /* "ORDER" must end here: anything longer is no command */
                    if (word[5] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
#endif
               default:
#ifdef GCWINNT
                    *cmd=CMD_NONE;
#else
                    *cmd=CMD_NONE;                 /* no other letter fits */
#endif
                    break;
               }
               break;
          case 'P':
#ifndef GCWINNT
               /* words starting with P are parsed by parse_p_command() */
#endif
               parse_p_command(cmd,word);
               break;
          case 'Q':
#ifdef GCWINNT
               *cmd=CMD_QUIET;
#else
               /* "Q"...: QUIT, QUIET */
               *cmd=CMD_QUIET;             /* "Q" plus more letters: QUIET */
               /* "Q" on its own means QUIT (the else below) */
#endif
               if (word[1] != '\0') {
#ifdef GCWINNT
                    switch (toupper(word[1])) {
                    case 'U':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'I':
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'E':
                                   if (word[4] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[4])) {
                                   case 'T':
                                        if (word[5] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              case 'T':
                                   *cmd=CMD_QUIT;
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (toupper(word[1]) != 'U') {
                         *cmd=CMD_NONE;                     /* not "QU"... */
#endif
                         break;
                    }
#ifdef GCWINNT
               }
               else {
                    *cmd=CMD_QUIT;
               }
               break;
          case 'R':
               parse_r_command(cmd,word);
               break;
          case 'S':
               parse_s_command(cmd,word);
               break;
          case 'T':
               parse_t_command(cmd,word);
               break;
          case 'U':
               parse_u_command(cmd,word);
               break;
          case 'V':
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'E':
#else
                    /* "QU" on its own: QUIET */
#endif
                    if (word[2] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[2])) {
                    case 'R':
                         if (word[3] == '\0') {
#else
                    if (toupper(word[2]) != 'I') {
                         *cmd=CMD_NONE;                    /* not "QUI"... */
                         break;
                    }
                    /* "QUI" on its own: QUIET */
                    if (word[3] == '\0') {
                         break;
                    }
                    /* which letter follows "QUI"? */
                    switch (toupper(word[3])) {
                    case 'E':
                         /* "QUIE" to "QUIET": QUIET */
                         if (word[4] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[3])) {
                         case 'B':
                              if (word[4] != '\0') {
                                   switch (toupper(word[4])) {
                                   case 'O':
                                        if (word[5] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[5])) {
                                        case 'S':
                                             if (word[6] == '\0') {
                                                  break;
                                             }
#else
                         if (toupper(word[4]) != 'T') {
                              *cmd=CMD_NONE;             /* not "QUIET"... */
                              break;
                         }
                         /*
                         "QUIET" must end here: anything longer is no command
                         */
                         if (word[5] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'T':
                         /* "QUIT": QUIT */
                         *cmd=CMD_QUIT;
                         /*
                         "QUIT" must end here: anything longer is no command
                         */
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;            /* no other letter fits */
                         break;
                    }
                    break;
               }
               else {
                    *cmd=CMD_QUIT;                       /* "Q" on its own */
               }
               break;
          case 'R':
               /* words starting with R are parsed by parse_r_command() */
               parse_r_command(cmd,word);
               break;
          case 'S':
               /* words starting with S are parsed by parse_s_command() */
               parse_s_command(cmd,word);
               break;
          case 'T':
               /* words starting with T are parsed by parse_t_command() */
               parse_t_command(cmd,word);
               break;
          case 'U':
               /* words starting with U are parsed by parse_u_command() */
               parse_u_command(cmd,word);
               break;
          case 'V':
               /* "V...": VERBOSE, VERSION */
               /* "V" on its own: no command */
               if (word[1] == '\0') {
                    break;
               }
               if (toupper(word[1]) != 'E') {
                    *cmd=CMD_NONE;                          /* not "VE"... */
                    break;
               }
               /* "VE" on its own: no command */
               if (word[2] == '\0') {
                    break;
               }
               if (toupper(word[2]) != 'R') {
                    *cmd=CMD_NONE;                         /* not "VER"... */
                    break;
               }
               /* "VER" on its own: no command */
               if (word[3] == '\0') {
                    break;
               }
               /* which letter follows "VER"? */
               switch (toupper(word[3])) {
               case 'B':
                    /*
                    (sic) VERBOSE.  The letters after "VERB" are checked, and
                    a wrong one sets CMD_NONE, but the code then always goes on
                    to set CMD_VERBOSE: the assignment was written after the
                    checks instead of before them.  So "VERB" followed by
                    anything at all means VERBOSE.
                    */
                    /* "VERB" on its own needs no further check */
                    if (word[4] != '\0') {
                         /* which letter follows "VERB"? */
                         switch (toupper(word[4])) {
                         case 'O':
                              /* "VERBO" on its own needs no further check */
                              if (word[5] != '\0') {
                                   /* which letter follows "VERBO"? */
                                   switch (toupper(word[5])) {
                                   case 'S':
                                        /* "VERBOS": same again */
                                        if (word[6] != '\0') {
                                             /* which letter follows? */
#endif
                                             switch (toupper(word[6])) {
                                             case 'E':
#ifndef GCWINNT
                                                  /* should end here (sic) */
#endif
                                                  if (word[7] != '\0') {
                                                       *cmd=CMD_NONE;
                                                  }
                                                  break;
                                             default:
#ifndef GCWINNT
                                                  /* not "VERBOSE"... */
#endif
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
#ifdef GCWINNT
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
#endif
                                        }
                                        break;
                                   default:
#ifndef GCWINNT
                                        /* not "VERBOS"... */
#endif
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                              }
#ifdef GCWINNT
                              *cmd=CMD_VERBOSE;
                              break;
                         case 'S':
                              *cmd=CMD_VERSION;
#endif
                              break;
                         default:
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              *cmd=CMD_NONE;               /* not "VERBO"... */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
#endif
                    }
#ifndef GCWINNT
                    /* (sic) this overwrites any CMD_NONE set above */
                    *cmd=CMD_VERBOSE;
                    break;
               case 'S':
                    /* "VERS"...: VERSION */
                    /*
                    The rest of the word is not checked: "VERS" followed by
                    anything means VERSION.
                    */
                    *cmd=CMD_VERSION;             /* VERSION from "VERS" on */
#endif
                    break;
               default:
#ifdef GCWINNT
                    *cmd=CMD_NONE;
#else
                    *cmd=CMD_NONE;                 /* no other letter fits */
#endif
                    break;
               }
               break;
          case 'W':
#ifndef GCWINNT
               /* words starting with W are parsed by parse_w_command() */
#endif
               parse_w_command(cmd,word);
               break;
          case 'Z':
#ifndef GCWINNT
               /*
               No command starts with Z (or X or Y).  The jump table
               the compiler built for this switch runs up to Z, so the
               original had a case 'Z' that does nothing (inferred).
               */
#endif
          default:
#ifdef GCWINNT
               break;
#else
               break;                              /* not a command letter */
#endif
          }
     }
#ifndef GCWINNT
     /* report whether any command was recognised */
#endif
     if (*cmd == CMD_NONE) {
          return(0);
     }
     return(1);
}

/*
Recognises a command word that starts with P.  parse_command() calls it
when the first letter of the word is P (5:3260); word[0] is that P and
the other letters are checked here.  The command's code is stored through
cmd, or CMD_NONE when the word is not a P command.  Nothing is returned
and nothing else is changed (the word is only read); parse_command() then
looks at *cmd to say whether anything matched.

How the matching works (parse_r_, parse_s_ and parse_t_command() work in
the same way; parse_u_ and parse_w_command() are built like the cases of
parse_command() and set CMD_NONE on the spot instead of at the bottom):
the letters are looked at one at a time, in upper case (toupper()), with
a switch where several commands share the letters so far.  As soon as the
word is long enough to tell which command is meant, its code is stored in
*cmd.  Every time the word may end ("word[n] == '\0'"), the function
returns and keeps that code, so any abbreviation from that length on is
accepted.  A letter that does not fit the command breaks out of the switch
to the bottom, where *cmd is set back to CMD_NONE; so does a full command
word with more letters after it.  The comment on each letter test shows
the word as far as it has been matched.

Words accepted (letters in brackets may be left off):
     PL[AY]                  CMD_PLAY
     PI[CKLOCK]              CMD_PICKLOCK
     PR[OFILE]               CMD_PROFILE
     PROM[OTE]               CMD_PROMOTE
     PO[WERS]                CMD_POWERS
     PU[NCH], PUR[G]         CMD_PUNCH
     PURGE                   CMD_PURGE
     PAR[TY]                 CMD_PARTY
     PAG[E]                  CMD_PAGE
"P" and "PA" alone are no command.

(sic) "PUR" and "PURG" give CMD_PUNCH: the PU abbreviation of PUNCH stays
in force until the E of PURGE, so PURGE only works typed in full.  That
may be deliberate, since purging cannot be undone *(inferred)*.

Most cases are written in the flat form "if (word[n] == '\0') return;".
The last ones (here PAR[TY] and PAG[E]) are written in the equivalent
nested form "if (word[n] != '\0') { ... } return;": near the end of the
function the original compiler's output has short jumps straight to the
return (5:3ABF, 5:3AF4), and only the nested form compiles to those.  Both
forms do exactly the same thing.  (The original was probably nested
throughout; the flat form is used where it gives the same bytes, because
the nesting gets very deep for long words.)
*/
void EXPORT
parse_p_command(                   /* words starting with P                */
int *cmd,                          /*   receives the CMD_ code             */
char *word)                        /*   word typed; word[0] is P           */
{
#ifdef GCWINNT
     *cmd=CMD_NONE;
#else
     *cmd=CMD_NONE;                              /* nothing recognised yet */
#endif
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'L':
#ifdef GCWINNT
               *cmd=CMD_PLAY;
#else
               /* PL[AY] */
               *cmd=CMD_PLAY;                         /* PLAY from "PL" on */
#endif
               if (word[2] == '\0') {
#ifndef GCWINNT
                    return;
               }
               if (toupper(word[2]) != 'A') {                     /* "PLA" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'A':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'Y':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'Y') {                    /* "PLAY" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'I':
               *cmd=CMD_PICKLOCK;
               if (word[2] == '\0') {
#else
               if (word[4] != '\0') {         /* nothing may follow "PLAY" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'C':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'K':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'L':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'O':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'C':
                                        if (word[7] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[7])) {
                                        case 'K':
                                             if (word[8] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               return;
          case 'I':
               /* PI[CKLOCK] */
               *cmd=CMD_PICKLOCK;                 /* PICKLOCK from "PI" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'C') {                     /* "PIC" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'R':
               *cmd=CMD_PROFILE;
               if (word[2] == '\0') {
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'K') {                    /* "PICK" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'O':
                    if (word[3] == '\0') {
#else
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'L') {                   /* "PICKL" */
                    break;
               }
               if (word[5] == '\0') {
                    return;
               }
               if (toupper(word[5]) != 'O') {                  /* "PICKLO" */
                    break;
               }
               if (word[6] == '\0') {
                    return;
               }
               if (toupper(word[6]) != 'C') {                 /* "PICKLOC" */
                    break;
               }
               if (word[7] == '\0') {
                    return;
               }
               if (toupper(word[7]) != 'K') {                /* "PICKLOCK" */
                    break;
               }
               if (word[8] != '\0') {     /* nothing may follow "PICKLOCK" */
                    break;
               }
               return;
          case 'R':
               /* PR[OFILE], PROM[OTE] */
               *cmd=CMD_PROFILE;                   /* PROFILE from "PR" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'O') {                     /* "PRO" */
                    break;
               }
               if (word[3] == '\0') {
                    return;
               }
               switch (toupper(word[3])) {
               case 'F':
                    /* PROF[ILE] */
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'I') {              /* "PROFI" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'F':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'I':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'L':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'E':
                                        if (word[7] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'M':
                         *cmd=CMD_PROMOTE;
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'O':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'T':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'E':
                                        if (word[7] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[5] == '\0') {
                         return;
                    }
                    if (toupper(word[5]) != 'L') {             /* "PROFIL" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    if (word[6] == '\0') {
                         return;
                    }
                    if (toupper(word[6]) != 'E') {            /* "PROFILE" */
                         break;
                    }
                    if (word[7] != '\0') { /* nothing may follow "PROFILE" */
                         break;
                    }
                    return;
               case 'M':
                    /* PROM[OTE] */
                    *cmd=CMD_PROMOTE;            /* PROMOTE from "PROM" on */
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'O') {              /* "PROMO" */
                         break;
                    }
                    if (word[5] == '\0') {
                         return;
                    }
                    if (toupper(word[5]) != 'T') {             /* "PROMOT" */
                         break;
                    }
                    if (word[6] == '\0') {
                         return;
                    }
                    if (toupper(word[6]) != 'E') {            /* "PROMOTE" */
                         break;
                    }
                    if (word[7] != '\0') { /* nothing may follow "PROMOTE" */
                         break;
                    }
                    return;
#endif
               }
               break;
          case 'O':
#ifdef GCWINNT
               *cmd=CMD_POWERS;
#else
               /* PO[WERS] */
               *cmd=CMD_POWERS;                     /* POWERS from "PO" on */
#endif
               if (word[2] == '\0') {
#ifndef GCWINNT
                    return;
               }
               if (toupper(word[2]) != 'W') {                     /* "POW" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'W':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'E':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'R':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'S':
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'E') {                    /* "POWE" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'U':
               *cmd=CMD_PUNCH;
               if (word[2] == '\0') {
#else
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'R') {                   /* "POWER" */
#endif
                    break;
#ifndef GCWINNT
               }
               if (word[5] == '\0') {
                    return;
               }
               if (toupper(word[5]) != 'S') {                  /* "POWERS" */
                    break;
               }
               if (word[6] != '\0') {       /* nothing may follow "POWERS" */
                    break;
               }
               return;
          case 'U':
               /* PU[NCH], PUR[G], PURGE */
               *cmd=CMD_PUNCH;                       /* PUNCH from "PU" on */
               if (word[2] == '\0') {
                    return;
#endif
               }
               switch (toupper(word[2])) {
               case 'N':
#ifndef GCWINNT
                    /* PUN[CH] */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'C') {               /* "PUNC" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'C':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'H':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'H') {              /* "PUNCH" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               case 'R':
                    if (word[3] == '\0') {
#else
                    if (word[5] != '\0') {   /* nothing may follow "PUNCH" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'G':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'E':
                              *cmd=CMD_PURGE;
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    return;
               case 'R':
                    /* PUR[G], PURGE */
                    if (word[3] == '\0') {
                         return;
                    }
                    if (toupper(word[3]) != 'G') {               /* "PURG" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'E') {              /* "PURGE" */
                         break;
                    }
                    /*
                    (sic) PURGE only counts typed in full: "PUR" and "PURG"
                    passed the "PU" of PUNCH above and come back as
                    CMD_PUNCH.
                    */
                    *cmd=CMD_PURGE;                     /* exactly "PURGE" */
                    if (word[5] != '\0') {   /* nothing may follow "PURGE" */
                         break;
                    }
                    return;
#endif
               }
               break;
          case 'A':
#ifndef GCWINNT
               /* PAR[TY], PAG[E] */
#endif
               if (word[2] == '\0') {
#ifdef GCWINNT
                    break;
#else
                    return;
#endif
               }
               switch (toupper(word[2])) {
               case 'R':
#ifdef GCWINNT
                    *cmd=CMD_PARTY;
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'T':
                         if (word[4] == '\0') {
#else
                    /* PAR[TY] */
                    /* nested form: see above parse_p_command() */
                    *cmd=CMD_PARTY;                 /* PARTY from "PAR" on */
                    if (word[3] != '\0') {
                         if (toupper(word[3]) != 'T') {          /* "PART" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'Y':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
#else
                         if (word[4] != '\0') {
                              if (toupper(word[4]) != 'Y') {    /* "PARTY" */
                                   break;
#endif
                              }
#ifdef GCWINNT
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                              if (word[5] != '\0') { /* nothing may follow */
                                   break;
                              }
                         }
                    }
                    return;
               case 'G':
                    /* PAG[E] */
                    /* nested form: see above parse_p_command() */
                    *cmd=CMD_PAGE;                   /* PAGE from "PAG" on */
                    if (word[3] != '\0') {
                         if (toupper(word[3]) != 'E') {          /* "PAGE" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'G':
                    *cmd=CMD_PAGE;
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'E':
#endif
                         if (word[4] != '\0') {
#ifdef GCWINNT
                              *cmd=CMD_NONE;
#else
                              break;
#endif
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
#endif
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    return;
#endif
               }
               break;
#ifdef GCWINNT
          default:
               *cmd=CMD_NONE;
               break;
#endif
          }
#ifndef GCWINNT
          *cmd=CMD_NONE;               /* a letter did not fit: no command */
#endif
     }
}

/*
Recognises a command word that starts with R.  parse_command() calls it
when the first letter of the word is R (5:3348).  It stores the command's
code through cmd, or CMD_NONE when the word is not an R command.  It
returns nothing.  The matching works as described above parse_p_command().

Words accepted (letters in brackets may be left off):
     REA, READY              CMD_READY
     READ                    CMD_READ
     REP[AY]                 CMD_REPAY
     REM[OVE]                CMD_REMOVE
     REST                    CMD_REST
     RESE[ARCH]              CMD_RESEARCH
     REROLL                  CMD_REROLL
     RO[B]                   CMD_ROB
"R", "RE" and "RES" alone are no command.

READ and READY share their first letters: "REA" is taken as READY,
"READ" as READ and "READY" as READY again.  REROLL must be typed in full;
handle_commands() passes it to cmd_suicide() like SUICIDE, so the full
word is probably required on purpose *(inferred)*.

REROLL and RO[B], near the end, are written in the nested form, because
of the short jumps at 5:3E51 and 5:3E8E; see the note above
parse_p_command().
*/
void EXPORT
parse_r_command(                   /* words starting with R                */
int *cmd,                          /*   receives the CMD_ code             */
char *word)                        /*   word typed; word[0] is R           */
{
#ifdef GCWINNT
     *cmd=CMD_NONE;
#else
     *cmd=CMD_NONE;                              /* nothing recognised yet */
#endif
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'E':
#ifndef GCWINNT
               /*
               REA, READY, READ, REP[AY], REM[OVE], REST, RESE[ARCH], REROLL
               */
#endif
               if (word[2] == '\0') {
#ifdef GCWINNT
                    break;
#else
                    return;
#endif
               }
               switch (toupper(word[2])) {
               case 'A':
#ifdef GCWINNT
                    *cmd=CMD_READY;
#else
                    /* REA, READY, READ */
                    /* "REA" is taken as READY. */
                    *cmd=CMD_READY;                       /* exactly "REA" */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'D') {               /* "READ" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'D':
                         *cmd=CMD_READ;
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'Y':
                              *cmd=CMD_READY;
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    /* "READ" exactly is READ, not READY. */
                    *cmd=CMD_READ;                       /* exactly "READ" */
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'Y') {              /* "READY" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               case 'P':
                    *cmd=CMD_REPAY;
                    if (word[3] == '\0') {
#else
                    /* "READY" in full is READY again. */
                    *cmd=CMD_READY;                     /* exactly "READY" */
                    if (word[5] != '\0') {   /* nothing may follow "READY" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'A':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'Y':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    return;
               case 'P':
                    /* REP[AY] */
                    *cmd=CMD_REPAY;                 /* REPAY from "REP" on */
                    if (word[3] == '\0') {
                         return;
                    }
                    if (toupper(word[3]) != 'A') {               /* "REPA" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               case 'M':
                    *cmd=CMD_REMOVE;
                    if (word[3] == '\0') {
#else
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'Y') {              /* "REPAY" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'O':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'V':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'E':
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[5] != '\0') {   /* nothing may follow "REPAY" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               case 'S':
#else
                    return;
               case 'M':
                    /* REM[OVE] */
                    *cmd=CMD_REMOVE;               /* REMOVE from "REM" on */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'O') {               /* "REMO" */
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'V') {              /* "REMOV" */
                         break;
                    }
                    if (word[5] == '\0') {
                         return;
                    }
                    if (toupper(word[5]) != 'E') {             /* "REMOVE" */
                         break;
                    }
                    if (word[6] != '\0') {  /* nothing may follow "REMOVE" */
                         break;
                    }
                    return;
               case 'S':
                    /* REST, RESE[ARCH] */
                    if (word[3] == '\0') {
                         return;
#endif
                    }
                    switch (toupper(word[3])) {
                    case 'T':
#ifdef GCWINNT
                         *cmd=CMD_REST;
#else
                         /* REST */
                         *cmd=CMD_REST;                  /* exactly "REST" */
#endif
                         if (word[4] != '\0') {
#ifdef GCWINNT
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'E':
                         *cmd=CMD_RESEARCH;
                         if (word[4] == '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'A':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'R':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'C':
                                        if (word[7] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[7])) {
                                        case 'H':
                                             if (word[8] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         return;
                    case 'E':
                         /* RESE[ARCH] */
                         *cmd=CMD_RESEARCH;     /* RESEARCH from "RESE" on */
                         if (word[4] == '\0') {
                              return;
                         }
                         if (toupper(word[4]) != 'A') {         /* "RESEA" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
#else
                         if (word[5] == '\0') {
                              return;
                         }
                         if (toupper(word[5]) != 'R') {        /* "RESEAR" */
                              break;
                         }
                         if (word[6] == '\0') {
                              return;
                         }
                         if (toupper(word[6]) != 'C') {       /* "RESEARC" */
                              break;
                         }
                         if (word[7] == '\0') {
                              return;
                         }
                         if (toupper(word[7]) != 'H') {      /* "RESEARCH" */
                              break;
                         }
                         if (word[8] != '\0') {      /* nothing may follow */
                              break;
                         }
                         return;
#endif
                    }
                    break;
               case 'R':
#ifdef GCWINNT
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'O':
                         if (word[4] == '\0') {
#else
                    /* REROLL */
                    /* nested form: see above parse_p_command() */
                    if (word[3] != '\0') {
                         if (toupper(word[3]) != 'O') {          /* "RERO" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'L':
                              if (word[5] == '\0') {
#else
                         if (word[4] != '\0') {
                              if (toupper(word[4]) != 'L') {    /* "REROL" */
#endif
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[5])) {
                              case 'L':
                                   *cmd=CMD_REROLL;
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
#else
                              if (word[5] != '\0') {
                                   if (toupper(word[5]) != 'L') {
                                        break;
#endif
                                   }
#ifdef GCWINNT
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
#else
                                   *cmd=CMD_REROLL;    /* exactly "REROLL" */
                                   if (word[6] != '\0') {
                                        break;
                                   }
#endif
                              }
#ifdef GCWINNT
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
#endif
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
#endif
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    return;
#endif
               }
               break;
          case 'O':
#ifdef GCWINNT
               *cmd=CMD_ROB;
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'B':
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
#else
               /* RO[B] */
               /* nested form: see above parse_p_command() */
               *cmd=CMD_ROB;                           /* ROB from "RO" on */
               if (word[2] != '\0') {
                    if (toupper(word[2]) != 'B') {                /* "ROB" */
                         break;
#endif
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    if (word[3] != '\0') {     /* nothing may follow "ROB" */
                         break;
                    }
#endif
               }
#ifdef GCWINNT
               break;
          default:
               *cmd=CMD_NONE;
               break;
#else
               return;
#endif
          }
#ifndef GCWINNT
          *cmd=CMD_NONE;               /* a letter did not fit: no command */
#endif
     }
}

/*
Recognises a command word that starts with S, including the directions
SOUTH, SOUTHEAST and SOUTHWEST.  parse_command() calls it when the first
letter of the word is S (5:335C).  It stores the command's code through
cmd, or CMD_NONE when the word is not an S command.  It returns nothing.
The matching works as described above parse_p_command().

Words accepted (letters in brackets may be left off):
     S, SOUTH                CMD_SOUTH
     SA[VE]                  CMD_SAVE
     SC[AN]                  CMD_SCAN
     SE, SOUTHE[AST]         CMD_SE
     SEL[L]                  CMD_SELL
     SET                     CMD_SET
     SEA[RCH]                CMD_SEARCH
     SW, SOUTHW[EST]         CMD_SW
     SOUN[D]                 CMD_SOUND
     SP[ELLS]                CMD_SPELLS
     SN[EAK]                 CMD_SNEAK
     SY[SOP]                 CMD_SYSOP
     SHA[RE]                 CMD_SHARE
     SHO[OT]                 CMD_SHOOT
     ST[ATUS]                CMD_STATUS
     STATL[INE]              CMD_STATLINE
     STAS[H]                 CMD_STASH
     STO[CK]                 CMD_STOCK
     SUICIDE                 CMD_SUICIDE
     SMA[SH]                 CMD_SMASH

Unlike the commands, the directions are not abbreviated letter by letter.
"S" alone is SOUTH, but "SO", "SOU" and "SOUT" are no command ("SOUN" is
SOUND); "SE" and "SW" alone are the diagonals, and "SOUTHE" and "SOUTHW"
start their long forms.  SUICIDE must be typed in full, probably because
it deletes the character *(inferred)*.  "SH", "SM" and "SU" to "SUICID"
are no command.

The switch on the second letter ends with an empty "default: break;".  It
changes nothing in what the function does, but the original has it: it
leaves a jump to the very next instruction at 5:48CF, which only that
default produces.  The last case (SMA[SH]) is written in the nested form,
because of the short jumps at 5:488B and 5:48AC; see the note above
parse_p_command().
*/
void EXPORT
parse_s_command(                   /* words starting with S                */
int *cmd,                          /*   receives the CMD_ code             */
char *word)                        /*   word typed; word[0] is S           */
{
#ifdef GCWINNT
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
#else
     *cmd=CMD_NONE;                              /* nothing recognised yet */
     /*
     More than the S itself: look at the second letter.  "S" alone is SOUTH
     (the else at the bottom).
     */
     if (word[1] != '\0') {                              /* more after "S" */
#endif
          switch (toupper(word[1])) {
          case 'A':
#ifdef GCWINNT
               *cmd=CMD_SAVE;
#else
               /* SA[VE] */
               *cmd=CMD_SAVE;                         /* SAVE from "SA" on */
#endif
               if (word[2] == '\0') {
#ifndef GCWINNT
                    return;
               }
               if (toupper(word[2]) != 'V') {                     /* "SAV" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'V':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'E':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'E') {                    /* "SAVE" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'C':
               *cmd=CMD_SCAN;
               if (word[2] == '\0') {
#else
               if (word[4] != '\0') {         /* nothing may follow "SAVE" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'A':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'N':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               return;
          case 'C':
               /* SC[AN] */
               *cmd=CMD_SCAN;                         /* SCAN from "SC" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'A') {                     /* "SCA" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'E':
               if (word[2] != '\0') {
                    switch (toupper(word[2])) {
                    case 'L':
                         *cmd=CMD_SELL;
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'L':
                              if (word[4] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'T':
                         *cmd=CMD_SET;
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'A':
                         *cmd=CMD_SEARCH;
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'R':
                              if (word[4] == '\0') {
                                   break;
                              }
                              switch (toupper(word[4])) {
                              case 'C':
                                   if (word[5] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[5])) {
                                   case 'H':
                                        if (word[6] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
#else
               if (word[3] == '\0') {
                    return;
#endif
               }
#ifdef GCWINNT
               else {
                    *cmd=CMD_SE;
               }
               break;
          case 'W':
               *cmd=CMD_SW;
               if (word[2] != '\0') {
                    *cmd=CMD_NONE;
               }
               break;
          case 'O':
               if (word[2] == '\0') {
#else
               if (toupper(word[3]) != 'N') {                    /* "SCAN" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'U':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'N':
                         *cmd=CMD_SOUND;
                         if (word[4] == '\0') {
#else
               if (word[4] != '\0') {         /* nothing may follow "SCAN" */
                    break;
               }
               return;
          case 'E':
               /* SE, SEL[L], SET, SEA[RCH] */
               /*
               "SE" alone is SOUTHEAST; with more letters it is SEA[RCH],
               SEL[L] or SET.
               */
               if (word[2] != '\0') {                   /* more after "SE" */
                    switch (toupper(word[2])) {
                    case 'L':
                         /* SEL[L] */
                         *cmd=CMD_SELL;              /* SELL from "SEL" on */
                         if (word[3] == '\0') {
                              return;
                         }
                         if (toupper(word[3]) != 'L') {          /* "SELL" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'D':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (word[4] != '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
#else
                         return;
#endif
                    case 'T':
#ifdef GCWINNT
                         if (word[4] == '\0') {
#else
                         /* SET */
                         *cmd=CMD_SET;                    /* exactly "SET" */
                         if (word[3] != '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'H':
                              if (word[5] != '\0') {
                                   switch (toupper(word[5])) {
                                   case 'E':
                                        *cmd=CMD_SE;
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'A':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'S':
                                                  if (word[8] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[8])) {
                                                  case 'T':
                                                       if (word[9] != '\0') {
                                                            *cmd=CMD_NONE;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   case 'W':
                                        *cmd=CMD_SW;
                                        if (word[6] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[6])) {
                                        case 'E':
                                             if (word[7] == '\0') {
                                                  break;
                                             }
                                             switch (toupper(word[7])) {
                                             case 'S':
                                                  if (word[8] == '\0') {
                                                       break;
                                                  }
                                                  switch (toupper(word[8])) {
                                                  case 'T':
                                                       if (word[9] != '\0') {
                                                            *cmd=CMD_NONE;
                                                       }
                                                       break;
                                                  default:
                                                       *cmd=CMD_NONE;
                                                       break;
                                                  }
                                                  break;
                                             default:
                                                  *cmd=CMD_NONE;
                                                  break;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                              }
                              else {
                                   *cmd=CMD_SOUTH;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         return;
                    case 'A':
                         /* SEA[RCH] */
                         *cmd=CMD_SEARCH;          /* SEARCH from "SEA" on */
                         if (word[3] == '\0') {
                              return;
                         }
                         if (toupper(word[3]) != 'R') {          /* "SEAR" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
#else
                         if (word[4] == '\0') {
                              return;
                         }
                         if (toupper(word[4]) != 'C') {         /* "SEARC" */
                              break;
                         }
                         if (word[5] == '\0') {
                              return;
                         }
                         if (toupper(word[5]) != 'H') {        /* "SEARCH" */
                              break;
                         }
                         if (word[6] != '\0') {      /* nothing may follow */
                              break;
                         }
                         return;
#endif
                    }
                    break;
#ifdef GCWINNT
               default:
                    *cmd=CMD_NONE;
#else
               }
               *cmd=CMD_SE;                                /* exactly "SE" */
               return;
          case 'W':
               /* SW */
               *cmd=CMD_SW;                                /* exactly "SW" */
               if (word[2] != '\0') {           /* nothing may follow "SW" */
#endif
                    break;
#ifndef GCWINNT
               }
               return;
          case 'O':
               /* SOUN[D], SOUTH, SOUTHE[AST], SOUTHW[EST] */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'U') {                     /* "SOU" */
                    break;
               }
               if (word[3] == '\0') {
                    return;
               }
               switch (toupper(word[3])) {
               case 'N':
                    /* SOUN[D] */
                    *cmd=CMD_SOUND;                /* SOUND from "SOUN" on */
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'D') {              /* "SOUND" */
                         break;
                    }
                    if (word[5] != '\0') {   /* nothing may follow "SOUND" */
                         break;
                    }
                    return;
               case 'T':
                    /* SOUTH, SOUTHE[AST], SOUTHW[EST] */
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'H') {              /* "SOUTH" */
                         break;
                    }
                    /*
                    "SOUTH" in full is SOUTH; "SOUTHE" and "SOUTHW" go on to
                    the diagonals.  "SO" to "SOUT" are no command.
                    */
                    if (word[5] != '\0') {           /* more after "SOUTH" */
                         switch (toupper(word[5])) {
                         case 'E':
                              /* SOUTHE[AST] */
                              *cmd=CMD_SE;          /* SE from "SOUTHE" on */
                              if (word[6] == '\0') {
                                   return;
                              }
                              if (toupper(word[6]) != 'A') {  /* "SOUTHEA" */
                                   break;
                              }
                              if (word[7] == '\0') {
                                   return;
                              }
                              if (toupper(word[7]) != 'S') { /* "SOUTHEAS" */
                                   break;
                              }
                              if (word[8] == '\0') {
                                   return;
                              }
                              if (toupper(word[8]) != 'T') { /* "SOUTHEAST" */
                                   break;
                              }
                              if (word[9] != '\0') { /* nothing may follow */
                                   break;
                              }
                              return;
                         case 'W':
                              /* SOUTHW[EST] */
                              *cmd=CMD_SW;          /* SW from "SOUTHW" on */
                              if (word[6] == '\0') {
                                   return;
                              }
                              if (toupper(word[6]) != 'E') {  /* "SOUTHWE" */
                                   break;
                              }
                              if (word[7] == '\0') {
                                   return;
                              }
                              if (toupper(word[7]) != 'S') { /* "SOUTHWES" */
                                   break;
                              }
                              if (word[8] == '\0') {
                                   return;
                              }
                              if (toupper(word[8]) != 'T') { /* "SOUTHWEST" */
                                   break;
                              }
                              if (word[9] != '\0') { /* nothing may follow */
                                   break;
                              }
                              return;
                         }
                         break;
                    }
                    *cmd=CMD_SOUTH;                     /* exactly "SOUTH" */
                    return;
#endif
               }
               break;
          case 'P':
#ifdef GCWINNT
               *cmd=CMD_SPELLS;
#else
               /* SP[ELLS] */
               *cmd=CMD_SPELLS;                     /* SPELLS from "SP" on */
#endif
               if (word[2] == '\0') {
#ifndef GCWINNT
                    return;
               }
               if (toupper(word[2]) != 'E') {                     /* "SPE" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'E':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'L':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'L':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'S':
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'L') {                    /* "SPEL" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'N':
               *cmd=CMD_SNEAK;
               if (word[2] == '\0') {
#else
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'L') {                   /* "SPELL" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'E':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'A':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'K':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[5] == '\0') {
                    return;
               }
               if (toupper(word[5]) != 'S') {                  /* "SPELLS" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'Y':
               *cmd=CMD_SYSOP;
               if (word[2] == '\0') {
#else
               if (word[6] != '\0') {       /* nothing may follow "SPELLS" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'S':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'O':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'P':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               return;
          case 'N':
               /* SN[EAK] */
               *cmd=CMD_SNEAK;                       /* SNEAK from "SN" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'E') {                     /* "SNE" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'H':
               if (word[2] == '\0') {
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'A') {                    /* "SNEA" */
#endif
                    break;
#ifndef GCWINNT
               }
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'K') {                   /* "SNEAK" */
                    break;
               }
               if (word[5] != '\0') {        /* nothing may follow "SNEAK" */
                    break;
               }
               return;
          case 'Y':
               /* SY[SOP] */
               *cmd=CMD_SYSOP;                       /* SYSOP from "SY" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'S') {                     /* "SYS" */
                    break;
               }
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'O') {                    /* "SYSO" */
                    break;
               }
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'P') {                   /* "SYSOP" */
                    break;
               }
               if (word[5] != '\0') {        /* nothing may follow "SYSOP" */
                    break;
               }
               return;
          case 'H':
               /* SHA[RE], SHO[OT] */
               if (word[2] == '\0') {
                    return;
#endif
               }
               switch (toupper(word[2])) {
               case 'A':
#ifdef GCWINNT
                    *cmd=CMD_SHARE;
#else
                    /* SHA[RE] */
                    *cmd=CMD_SHARE;                 /* SHARE from "SHA" on */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'R') {               /* "SHAR" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'R':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'E':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'E') {              /* "SHARE" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               case 'O':
                    *cmd=CMD_SHOOT;
                    if (word[3] == '\0') {
#else
                    if (word[5] != '\0') {   /* nothing may follow "SHARE" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'O':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'T':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    return;
               case 'O':
                    /* SHO[OT] */
                    *cmd=CMD_SHOOT;                 /* SHOOT from "SHO" on */
                    if (word[3] == '\0') {
                         return;
                    }
                    if (toupper(word[3]) != 'O') {               /* "SHOO" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'T') {              /* "SHOOT" */
                         break;
                    }
                    if (word[5] != '\0') {   /* nothing may follow "SHOOT" */
                         break;
                    }
                    return;
#endif
               }
               break;
          case 'T':
#ifdef GCWINNT
               *cmd=CMD_STATUS;
#else
               /* ST[ATUS], STATL[INE], STAS[H], STO[CK] */
               *cmd=CMD_STATUS;                     /* STATUS from "ST" on */
#endif
               if (word[2] == '\0') {
#ifdef GCWINNT
                    break;
#else
                    return;
#endif
               }
               switch (toupper(word[2])) {
               case 'A':
#ifndef GCWINNT
                    /* STA[TUS], STATL[INE], STAS[H] */
#endif
                    if (word[3] == '\0') {
#ifdef GCWINNT
                         break;
#else
                         return;
#endif
                    }
                    switch (toupper(word[3])) {
                    case 'T':
#ifndef GCWINNT
                         /* STAT[US], STATL[INE] */
#endif
                         if (word[4] == '\0') {
#ifdef GCWINNT
                              break;
#else
                              return;
#endif
                         }
                         switch (toupper(word[4])) {
                         case 'L':
#ifndef GCWINNT
                              /* STATL[INE] */
#endif
                              *cmd=CMD_STATLINE;
                              if (word[5] == '\0') {
#ifndef GCWINNT
                                   return;
                              }
                              if (toupper(word[5]) != 'I') {   /* "STATLI" */
#endif
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[5])) {
                              case 'I':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'N':
                                        if (word[7] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[7])) {
                                        case 'E':
                                             if (word[8] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
#else
                              if (word[6] == '\0') {
                                   return;
                              }
                              if (toupper(word[6]) != 'N') {  /* "STATLIN" */
#endif
                                   break;
                              }
#ifdef GCWINNT
                              break;
                         case 'U':
                              if (word[5] == '\0') {
#else
                              if (word[7] == '\0') {
                                   return;
                              }
                              if (toupper(word[7]) != 'E') { /* "STATLINE" */
#endif
                                   break;
                              }
#ifdef GCWINNT
                              switch (toupper(word[5])) {
                              case 'S':
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
#else
                              if (word[8] != '\0') { /* nothing may follow */
#endif
                                   break;
                              }
#ifdef GCWINNT
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
#else
                              return;
                         case 'U':
                              /* STATU[S] */
                              if (word[5] == '\0') {
                                   return;
                              }
                              if (toupper(word[5]) != 'S') {   /* "STATUS" */
                                   break;
                              }
                              if (word[6] != '\0') {
                                   break;
                              }
                              return;
#endif
                         }
                         break;
                    case 'S':
#ifdef GCWINNT
                         *cmd=CMD_STASH;
#else
                         /* STAS[H] */
                         *cmd=CMD_STASH;           /* STASH from "STAS" on */
#endif
                         if (word[4] == '\0') {
#ifndef GCWINNT
                              return;
                         }
                         if (toupper(word[4]) != 'H') {         /* "STASH" */
#endif
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'H':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
#else
                         if (word[5] != '\0') {
#endif
                              break;
                         }
#ifdef GCWINNT
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
#else
                         return;
#endif
                    }
                    break;
               case 'O':
#ifdef GCWINNT
                    *cmd=CMD_STOCK;
#else
                    /* STO[CK] */
                    *cmd=CMD_STOCK;                 /* STOCK from "STO" on */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'C') {               /* "STOC" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'C':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'K':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[4] == '\0') {
                         return;
                    }
                    if (toupper(word[4]) != 'K') {              /* "STOCK" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    if (word[5] != '\0') {   /* nothing may follow "STOCK" */
                         break;
                    }
                    return;
#endif
               }
               break;
          case 'U':
#ifndef GCWINNT
               /* SUICIDE */
#endif
               if (word[2] == '\0') {
#ifndef GCWINNT
                    return;
               }
               if (toupper(word[2]) != 'I') {                     /* "SUI" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'I':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'C':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'I':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'D':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'E':
                                        if (word[7] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        else {
                                             *cmd=CMD_SUICIDE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'C') {                    /* "SUIC" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'M':
               if (word[2] == '\0') {
#else
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'I') {                   /* "SUICI" */
#endif
                    break;
               }
#ifdef GCWINNT
               *cmd=CMD_SMASH;
               switch (toupper(word[2])) {
               case 'A':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'S':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'H':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[5] == '\0') {
                    return;
               }
               if (toupper(word[5]) != 'D') {                  /* "SUICID" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
#else
               if (word[6] == '\0') {
                    return;
               }
               if (toupper(word[6]) != 'E') {                 /* "SUICIDE" */
                    break;
               }
               /* SUICIDE is only accepted typed in full. */
               if (word[7] != '\0') {      /* nothing may follow "SUICIDE" */
                    break;
               }
               *cmd=CMD_SUICIDE;                      /* exactly "SUICIDE" */
               return;
          case 'M':
               /* SMA[SH] */
               /* nested form: see above parse_p_command() */
               if (word[2] != '\0') {
                    /*
                    "SM" alone is no command: SMASH is only stored once a
                    third letter is there.
                    */
                    *cmd=CMD_SMASH;                 /* SMASH from "SMA" on */
                    if (toupper(word[2]) != 'A') {                /* "SMA" */
                         break;
                    }
                    if (word[3] != '\0') {
                         if (toupper(word[3]) != 'S') {          /* "SMAS" */
                              break;
                         }
                         if (word[4] != '\0') {
                              if (toupper(word[4]) != 'H') {    /* "SMASH" */
                                   break;
                              }
                              if (word[5] != '\0') { /* nothing may follow */
                                   break;
                              }
                         }
                    }
               }
               return;
#endif
          default:
#ifdef GCWINNT
               *cmd=CMD_NONE;
               break;
#else
               break;               /* any other second letter: no command */
#endif
          }
#ifndef GCWINNT
          *cmd=CMD_NONE;               /* a letter did not fit: no command */
#endif
     }
     else {
#ifdef GCWINNT
          *cmd=CMD_SOUTH;
#else
          *cmd=CMD_SOUTH;                                   /* exactly "S" */
#endif
     }
}

/*
Recognises a command word that starts with T.  parse_command() calls it
when the first letter of the word is T (5:3370).  It stores the command's
code through cmd, or CMD_NONE when the word is not a T command.  It
returns nothing.  The matching works as described above parse_p_command().

Words accepted (letters in brackets may be left off):
     TAK[E]                  CMD_TAKE
     TAL[K]                  CMD_TALK
     TAM[E]                  CMD_TAME
     TE[XT]                  CMD_TEXT
     TH[ROW]                 CMD_THROW
     TO[PTEN]                CMD_TOPTEN
     TRAC[K]                 CMD_TRACK
     TRAI[N]                 CMD_TRAIN
"T", "TA", "TR" and "TRA" alone are no command.

TRAC[K] and TRAI[N], at the end, are written in the nested form, because
of the short jumps to the return there (5:4C41, 5:4C76); see the
note above parse_p_command().
*/
void EXPORT
parse_t_command(                   /* words starting with T                */
int *cmd,                          /*   receives the CMD_ code             */
char *word)                        /*   word typed; word[0] is T           */
{
#ifdef GCWINNT
     *cmd=CMD_NONE;
#else
     *cmd=CMD_NONE;                              /* nothing recognised yet */
#endif
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'A':
#ifndef GCWINNT
               /* TAK[E], TAL[K], TAM[E] */
#endif
               if (word[2] == '\0') {
#ifdef GCWINNT
                    break;
#else
                    return;
#endif
               }
               switch (toupper(word[2])) {
               case 'K':
#ifdef GCWINNT
                    *cmd=CMD_TAKE;
#else
                    /* TAK[E] */
                    *cmd=CMD_TAKE;                   /* TAKE from "TAK" on */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'E') {               /* "TAKE" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'E':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[4] != '\0') {    /* nothing may follow "TAKE" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
#else
                    return;
#endif
               case 'L':
#ifdef GCWINNT
                    *cmd=CMD_TALK;
#else
                    /* TAL[K] */
                    *cmd=CMD_TALK;                   /* TALK from "TAL" on */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'K') {               /* "TALK" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'K':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[4] != '\0') {    /* nothing may follow "TALK" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
#else
                    return;
#endif
               case 'M':
#ifdef GCWINNT
                    *cmd=CMD_TAME;
#else
                    /* TAM[E] */
                    *cmd=CMD_TAME;                   /* TAME from "TAM" on */
#endif
                    if (word[3] == '\0') {
#ifndef GCWINNT
                         return;
                    }
                    if (toupper(word[3]) != 'E') {               /* "TAME" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'E':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
#else
                    if (word[4] != '\0') {    /* nothing may follow "TAME" */
#endif
                         break;
                    }
#ifdef GCWINNT
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
#else
                    return;
#endif
               }
               break;
          case 'E':
#ifdef GCWINNT
               *cmd=CMD_TEXT;
#else
               /* TE[XT] */
               *cmd=CMD_TEXT;                         /* TEXT from "TE" on */
#endif
               if (word[2] == '\0') {
#ifndef GCWINNT
                    return;
               }
               if (toupper(word[2]) != 'X') {                     /* "TEX" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'X':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'T':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'T') {                    /* "TEXT" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'H':
               *cmd=CMD_THROW;
               if (word[2] == '\0') {
#else
               if (word[4] != '\0') {         /* nothing may follow "TEXT" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'R':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'O':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'W':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               return;
          case 'H':
               /* TH[ROW] */
               *cmd=CMD_THROW;                       /* THROW from "TH" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'R') {                     /* "THR" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'O':
               *cmd=CMD_TOPTEN;
               if (word[2] == '\0') {
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'O') {                    /* "THRO" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'P':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'T':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'E':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'N':
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'W') {                   /* "THROW" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          case 'R':
               if (word[2] == '\0') {
#else
               if (word[5] != '\0') {        /* nothing may follow "THROW" */
#endif
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'A':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'C':
                         *cmd=CMD_TRACK;
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'K':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'I':
                         *cmd=CMD_TRAIN;
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'N':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
#else
               return;
          case 'O':
               /* TO[PTEN] */
               *cmd=CMD_TOPTEN;                     /* TOPTEN from "TO" on */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'P') {                     /* "TOP" */
#endif
                    break;
               }
#ifdef GCWINNT
               break;
          default:
               *cmd=CMD_NONE;
#else
               if (word[3] == '\0') {
                    return;
               }
               if (toupper(word[3]) != 'T') {                    /* "TOPT" */
                    break;
               }
               if (word[4] == '\0') {
                    return;
               }
               if (toupper(word[4]) != 'E') {                   /* "TOPTE" */
                    break;
               }
               if (word[5] == '\0') {
                    return;
               }
               if (toupper(word[5]) != 'N') {                  /* "TOPTEN" */
                    break;
               }
               if (word[6] != '\0') {       /* nothing may follow "TOPTEN" */
                    break;
               }
               return;
          case 'R':
               /* TRAC[K], TRAI[N] */
               if (word[2] == '\0') {
                    return;
               }
               if (toupper(word[2]) != 'A') {                     /* "TRA" */
                    break;
               }
               if (word[3] == '\0') {
                    return;
               }
               switch (toupper(word[3])) {
               case 'C':
                    /* TRAC[K] */
                    /* nested form: see above parse_p_command() */
                    *cmd=CMD_TRACK;                /* TRACK from "TRAC" on */
                    if (word[4] != '\0') {
                         if (toupper(word[4]) != 'K') {         /* "TRACK" */
                              break;
                         }
                         if (word[5] != '\0') {
                              break;
                         }
                    }
                    return;
               case 'I':
                    /* TRAI[N] */
                    /* nested form: see above parse_p_command() */
                    *cmd=CMD_TRAIN;                /* TRAIN from "TRAI" on */
                    if (word[4] != '\0') {
                         if (toupper(word[4]) != 'N') {         /* "TRAIN" */
                              break;
                         }
                         if (word[5] != '\0') {
                              break;
                         }
                    }
                    return;
               }
#endif
               break;
          }
#ifndef GCWINNT
          *cmd=CMD_NONE;               /* a letter did not fit: no command */
#endif
     }
}

/*
Recognises a command word that starts with U.  parse_command() calls it
when the first letter of the word is U (5:3384).  It stores the command's
code through cmd, or CMD_NONE when the word is not a U command.  The
matching works as described above parse_p_command(), except that this
function sets CMD_NONE at the place where a letter fails to fit instead of
leaving through a common exit at the bottom (the same shape as the cases
in parse_command()).

Words accepted (letters in brackets may be left off):
     U, UP                   CMD_UP
     US[E]                   CMD_USE
     UNR[EADY]               CMD_UNREADY
     UNI[NVITE]              CMD_UNINVITE
     UNS[TOCK]               CMD_UNSTOCK
"UN" alone is no command.  The function returns nothing; the caller reads
the result from *cmd.
*/
void EXPORT
parse_u_command(                   /* words starting with U                */
int *cmd,                          /*   receives the CMD_ code             */
char *word)                        /*   word typed; word[0] is U           */
{
#ifndef GCWINNT
     /* nothing recognised yet */
#endif
     *cmd=CMD_NONE;
#ifndef GCWINNT
     /* more than the U itself: look at the second letter */
#endif
     if (word[1] != '\0') {
#ifndef GCWINNT
          /* which letter follows "U"? */
#endif
          switch (toupper(word[1])) {
          case 'P':
#ifndef GCWINNT
               /* "UP": UP */
#endif
               *cmd=CMD_UP;
#ifndef GCWINNT
               /* "UP" must end here: anything longer is no command */
#endif
               if (word[2] != '\0') {
                    *cmd=CMD_NONE;
               }
               break;
          case 'S':
#ifndef GCWINNT
               /* "US" to "USE": USE */
#endif
               *cmd=CMD_USE;
               if (word[2] == '\0') {
                    break;
               }
#ifdef GCWINNT
               switch (toupper(word[2])) {
               case 'E':
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
                    }
#else
               if (toupper(word[2]) != 'E') {
                    *cmd=CMD_NONE;                         /* not "USE"... */
#endif
                    break;
#ifdef GCWINNT
               default:
#else
               }
               if (word[3] != '\0') {
#endif
                    *cmd=CMD_NONE;
#ifdef GCWINNT
                    break;
#endif
               }
               break;
          case 'N':
#ifndef GCWINNT
               /* "UN"...: UNREADY, UNINVITE, UNSTOCK */
               /* "UN" on its own: no command */
#endif
               if (word[2] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "UN"? */
#endif
               switch (toupper(word[2])) {
               case 'R':
#ifndef GCWINNT
                    /* "UNR" to "UNREADY": UNREADY */
#endif
                    *cmd=CMD_UNREADY;
                    if (word[3] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'E':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'A':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'D':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'Y':
                                        if (word[7] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[3]) != 'E') {
                         *cmd=CMD_NONE;                   /* not "UNRE"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[4] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[4]) != 'A') {
                         *cmd=CMD_NONE;                  /* not "UNREA"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'D') {
                         *cmd=CMD_NONE;                 /* not "UNREAD"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'Y') {
                         *cmd=CMD_NONE;                /* not "UNREADY"... */
                         break;
                    }
                    /*
                    "UNREADY" must end here: anything longer is no
                    command
                    */
                    if (word[7] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               case 'I':
#ifndef GCWINNT
                    /* "UNI" to "UNINVITE": UNINVITE */
#endif
                    *cmd=CMD_UNINVITE;
                    if (word[3] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'N':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'V':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'I':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'T':
                                        if (word[7] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[7])) {
                                        case 'E':
                                             if (word[8] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[3]) != 'N') {
                         *cmd=CMD_NONE;                   /* not "UNIN"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[4] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[4]) != 'V') {
                         *cmd=CMD_NONE;                  /* not "UNINV"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'I') {
                         *cmd=CMD_NONE;                 /* not "UNINVI"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'T') {
                         *cmd=CMD_NONE;                /* not "UNINVIT"... */
                         break;
                    }
                    if (word[7] == '\0') {
                         break;
                    }
                    if (toupper(word[7]) != 'E') {
                         *cmd=CMD_NONE;               /* not "UNINVITE"... */
                         break;
                    }
                    /*
                    "UNINVITE" must end here: anything longer is no
                    command
                    */
                    if (word[8] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               case 'S':
#ifndef GCWINNT
                    /* "UNS" to "UNSTOCK": UNSTOCK */
#endif
                    *cmd=CMD_UNSTOCK;
                    if (word[3] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'T':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'O':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'C':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'K':
                                        if (word[7] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[3]) != 'T') {
                         *cmd=CMD_NONE;                   /* not "UNST"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[4] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[4]) != 'O') {
                         *cmd=CMD_NONE;                  /* not "UNSTO"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'C') {
                         *cmd=CMD_NONE;                 /* not "UNSTOC"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'K') {
                         *cmd=CMD_NONE;                /* not "UNSTOCK"... */
                         break;
                    }
                    /*
                    "UNSTOCK" must end here: anything longer is no
                    command
                    */
                    if (word[7] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               default:
#ifndef GCWINNT
                    /* no other letter fits */
#endif
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          default:
#ifndef GCWINNT
               /* no other letter fits */
#endif
               *cmd=CMD_NONE;
               break;
          }
     }
     else {
#ifndef GCWINNT
          /* "U" on its own means UP */
#endif
          *cmd=CMD_UP;
     }
}

/*
Recognises a command word that starts with W, including the direction
WEST.  parse_command() calls it when the first letter of the word is W
(5:34A2).  It stores the command's code through cmd, or CMD_NONE when
the word is not a W command.  The matching works as described above
parse_p_command(), except that, like parse_u_command(), this function
sets CMD_NONE at the place where a letter fails to fit.

Words accepted (letters in brackets may be left off):
     W, WEST                 CMD_WEST
     WEA[R]                  CMD_WEAR
     WEAL[TH]                CMD_WEALTH
     WHO                     CMD_SCAN (the same list of players as SCAN)
     WHI[SPER]               CMD_WHISPER
     WIE[LD]                 CMD_WIELD
     WIT[HDRAW]              CMD_WITHDRAW
"WE", "WES", "WH" and "WI" alone are no command: like the other
directions, WEST is accepted only as "W" or typed in full.  The function
returns nothing; the caller reads the result from *cmd.
*/
void EXPORT
parse_w_command(                   /* words starting with W                */
int *cmd,                          /*   receives the CMD_ code             */
char *word)                        /*   word typed; word[0] is W           */
{
#ifndef GCWINNT
     /* nothing recognised yet */
#endif
     *cmd=CMD_NONE;
#ifndef GCWINNT
     /* more than the W itself: look at the second letter */
#endif
     if (word[1] != '\0') {
#ifndef GCWINNT
          /* which letter follows "W"? */
#endif
          switch (toupper(word[1])) {
          case 'E':
#ifndef GCWINNT
               /* "WE"...: WEAR, WEALTH, WEST */
               /* "WE" on its own: no command */
#endif
               if (word[2] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "WE"? */
#endif
               switch (toupper(word[2])) {
               case 'A':
#ifndef GCWINNT
                    /* "WEA"...: WEAR, WEALTH */
                    /* "WEA" on its own means WEAR */
#endif
                    *cmd=CMD_WEAR;
                    if (word[3] == '\0') {
                         break;
                    }
#ifndef GCWINNT
                    /* which letter follows "WEA"? */
#endif
                    switch (toupper(word[3])) {
                    case 'R':
#ifndef GCWINNT
                         /* "WEAR": WEAR */
                         /*
                         "WEAR" must end here: anything longer is no command
                         */
#endif
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'L':
#ifndef GCWINNT
                         /* "WEAL" to "WEALTH": WEALTH */
#endif
                         *cmd=CMD_WEALTH;
                         if (word[4] == '\0') {
                              break;
                         }
#ifdef GCWINNT
                         switch (toupper(word[4])) {
                         case 'T':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'H':
                                   if (word[6] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
#else
                         if (toupper(word[4]) != 'T') {
                              *cmd=CMD_NONE;             /* not "WEALT"... */
#endif
                              break;
#ifdef GCWINNT
                         default:
                              *cmd=CMD_NONE;
#else
                         }
                         if (word[5] == '\0') {
#endif
                              break;
#ifndef GCWINNT
                         }
                         if (toupper(word[5]) != 'H') {
                              *cmd=CMD_NONE;            /* not "WEALTH"... */
                              break;
                         }
                         /*
                         "WEALTH" must end here: anything longer is no
                         command
                         */
                         if (word[6] != '\0') {
                              *cmd=CMD_NONE;
#endif
                         }
                         break;
                    default:
#ifndef GCWINNT
                         /* no other letter fits */
#endif
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'S':
#ifndef GCWINNT
                    /* "WES"...: WEST, but only when typed in full */
                    /*
                    The code is stored only when a fourth letter follows;
                    "WES" itself then fails the T test below (toupper('\0')
                    is not 'T') and gives CMD_NONE.
                    */
#endif
                    if (word[3] != '\0') {
                         *cmd=CMD_WEST;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'T':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
#else
                    if (toupper(word[3]) != 'T') {
                         *cmd=CMD_NONE;                   /* not "WEST"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
#else
                    }
                    /* "WEST" must end here: anything longer is no command */
                    if (word[4] != '\0') {
#endif
                         *cmd=CMD_NONE;
#ifdef GCWINNT
                         break;
#endif
                    }
                    break;
               default:
#ifndef GCWINNT
                    /* no other letter fits */
#endif
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'H':
#ifndef GCWINNT
               /* "WH"...: WHO, WHISPER */
               /* "WH" on its own: no command */
#endif
               if (word[2] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "WH"? */
#endif
               switch (toupper(word[2])) {
               case 'O':
#ifndef GCWINNT
                    /* "WHO": SCAN, the list of players in the realm */
#endif
                    *cmd=CMD_SCAN;
#ifndef GCWINNT
                    /* "WHO" must end here: anything longer is no command */
#endif
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'I':
#ifndef GCWINNT
                    /* "WHI" to "WHISPER": WHISPER */
#endif
                    *cmd=CMD_WHISPER;
                    if (word[3] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'S':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'P':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'E':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'R':
                                        if (word[7] != '\0') {
                                             *cmd=CMD_NONE;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[3]) != 'S') {
                         *cmd=CMD_NONE;                   /* not "WHIS"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[4] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[4]) != 'P') {
                         *cmd=CMD_NONE;                  /* not "WHISP"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'E') {
                         *cmd=CMD_NONE;                 /* not "WHISPE"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'R') {
                         *cmd=CMD_NONE;                /* not "WHISPER"... */
                         break;
                    }
                    /*
                    "WHISPER" must end here: anything longer is no
                    command
                    */
                    if (word[7] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               default:
#ifndef GCWINNT
                    /* no other letter fits */
#endif
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'I':
#ifndef GCWINNT
               /* "WI"...: WIELD, WITHDRAW */
               /* "WI" on its own: no command */
#endif
               if (word[2] == '\0') {
                    break;
               }
#ifndef GCWINNT
               /* which letter follows "WI"? */
#endif
               switch (toupper(word[2])) {
               case 'E':
#ifndef GCWINNT
                    /* "WIE" to "WIELD": WIELD */
#endif
                    *cmd=CMD_WIELD;
                    if (word[3] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'L':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'D':
                              if (word[5] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[3]) != 'L') {
                         *cmd=CMD_NONE;                   /* not "WIEL"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[4] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[4]) != 'D') {
                         *cmd=CMD_NONE;                  /* not "WIELD"... */
                         break;
                    }
                    /*
                    "WIELD" must end here: anything longer is no
                    command
                    */
                    if (word[5] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               case 'T':
#ifndef GCWINNT
                    /* "WIT" to "WITHDRAW": WITHDRAW */
#endif
                    *cmd=CMD_WITHDRAW;
                    if (word[3] == '\0') {
                         break;
                    }
#ifdef GCWINNT
                    switch (toupper(word[3])) {
                    case 'H':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'D':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'R':
                                   if (word[6] == '\0') {
                                        break;
                                   }
                                   switch (toupper(word[6])) {
                                   case 'A':
                                        if (word[7] == '\0') {
                                             break;
                                        }
                                        switch (toupper(word[7])) {
                                        case 'W':
                                             if (word[8] != '\0') {
                                                  *cmd=CMD_NONE;
                                             }
                                             break;
                                        default:
                                             *cmd=CMD_NONE;
                                             break;
                                        }
                                        break;
                                   default:
                                        *cmd=CMD_NONE;
                                        break;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
#else
                    if (toupper(word[3]) != 'H') {
                         *cmd=CMD_NONE;                   /* not "WITH"... */
#endif
                         break;
#ifdef GCWINNT
                    default:
                         *cmd=CMD_NONE;
#else
                    }
                    if (word[4] == '\0') {
#endif
                         break;
#ifndef GCWINNT
                    }
                    if (toupper(word[4]) != 'D') {
                         *cmd=CMD_NONE;                  /* not "WITHD"... */
                         break;
                    }
                    if (word[5] == '\0') {
                         break;
                    }
                    if (toupper(word[5]) != 'R') {
                         *cmd=CMD_NONE;                 /* not "WITHDR"... */
                         break;
                    }
                    if (word[6] == '\0') {
                         break;
                    }
                    if (toupper(word[6]) != 'A') {
                         *cmd=CMD_NONE;                /* not "WITHDRA"... */
                         break;
                    }
                    if (word[7] == '\0') {
                         break;
                    }
                    if (toupper(word[7]) != 'W') {
                         *cmd=CMD_NONE;               /* not "WITHDRAW"... */
                         break;
                    }
                    /*
                    "WITHDRAW" must end here: anything longer is no
                    command
                    */
                    if (word[8] != '\0') {
                         *cmd=CMD_NONE;
#endif
                    }
                    break;
               default:
#ifndef GCWINNT
                    /* no other letter fits */
#endif
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          default:
#ifndef GCWINNT
               /* no other letter fits */
#endif
               *cmd=CMD_NONE;
               break;
          }
     }
     else {
#ifndef GCWINNT
          /* "W" on its own means WEST */
#endif
          *cmd=CMD_WEST;
     }
}
