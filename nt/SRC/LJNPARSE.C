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
     *cmd=CMD_NONE;
     if (word[0] != '\0') {
          switch (toupper(word[0])) {
          case '?':
               *cmd=CMD_HELP;
               if (word[1] != '\0') {
                    *cmd=CMD_NONE;
               }
               break;
          case '>':
               *cmd=CMD_DIRECTMSG;
               break;
          case '/':
               *cmd=CMD_WHISPER;
               break;
          case '\'':
          case '-':
               *cmd=CMD_BROADCAST;
               break;
          case 'A':
               *cmd=CMD_ATTACK;
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'T':
                    if (word[2] == '\0') {
                         break;
                    }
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
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'C':
                    *cmd=CMD_ACTION;
                    if (word[2] == '\0') {
                         break;
                    }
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
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'U':
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'C':
                         *cmd=CMD_AUCTION;
                         if (word[3] == '\0') {
                              break;
                         }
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
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'T':
                         *cmd=CMD_AUTOCOMBAT;
                         if (word[3] == '\0') {
                              break;
                         }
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
                              break;
                         }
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
                              break;
                         }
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
                              break;
                         }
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
                              break;
                         }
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
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'S':
                    *cmd=CMD_ASK;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'K':
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'R':
                    *cmd=CMD_ARM;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'M':
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'A':
                    *cmd=CMD_BASH;
                    if (word[2] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'B':
               *cmd=CMD_NONE;
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'A':
                    if (word[2] == '\0') {
                         break;
                    }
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
                              break;
                         }
                         break;
                    case 'S':
                         *cmd=CMD_BASH;
                         if (word[3] == '\0') {
                              break;
                         }
                         switch (toupper(word[3])) {
                         case 'H':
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
                         *cmd=CMD_BANKBOOK;
                         if (word[3] == '\0') {
                              break;
                         }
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
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'L':
                         *cmd=CMD_BANKBOOK;
                         if (word[3] == '\0') {
                              break;
                         }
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
                              break;
                         }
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
                              break;
                         }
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
                              break;
                         }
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
                              break;
                         }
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
                              *cmd=CMD_NONE;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'S':
                    *cmd=CMD_BACKSTAB;
                    if (word[2] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'G':
                    *cmd=CMD_BROADGANG;
                    if (word[2] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'C':
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'A':
                         *cmd=CMD_CAST;
                         if (word[2] == '\0') {
                              break;
                         }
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
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'L':
                         *cmd=CMD_CLOSE;
                         if (word[2] == '\0') {
                              break;
                         }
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
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'R':
                         *cmd=CMD_CREATE;
                         if (word[2] == '\0') {
                              break;
                         }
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
                    *cmd=CMD_CAST;
               }
               break;
          case 'D':
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'R':
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'I':
                              *cmd=CMD_DRINK;
                              if (word[3] == '\0') {
                                   break;
                              }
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
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'O':
                              *cmd=CMD_DROP;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'P':
                                   if (word[4] != '\0') {
                                        *cmd=CMD_NONE;
                                   }
                                   break;
                              default:
                                   *cmd=CMD_NONE;
                                   break;
                              }
                              break;
                         case 'A':
                              *cmd=CMD_DRAG;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'G':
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
                    case 'O':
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
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'E':
                         *cmd=CMD_GET;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'T':
                              if (word[3] != '\0') {
                                   *cmd=CMD_NONE;
                              }
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'I':
                         *cmd=CMD_GIVE;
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
                         *cmd=CMD_GUARD;
                         if (word[2] == '\0') {
                              break;
                         }
                         switch (toupper(word[2])) {
                         case 'A':
                              if (word[3] == '\0') {
                                   break;
                              }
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
                                   break;
                              }
                              break;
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
                              if (word[3] == '\0') {
                                   break;
                              }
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
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
               }
               else {
                    *cmd=CMD_GET;
               }
               break;
          case 'H':
               *cmd=CMD_NONE;
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'E':
                    if (word[2] != '\0') {
                         switch (toupper(word[2])) {
                         case 'A':
                              *cmd=CMD_HEALTH;
                              if (word[3] == '\0') {
                                   break;
                              }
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
                                   break;
                              }
                              break;
                         case 'L':
                              *cmd=CMD_HELP;
                              if (word[3] == '\0') {
                                   break;
                              }
                              switch (toupper(word[3])) {
                              case 'P':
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
                    }
                    else {
                         *cmd=CMD_HEALTH;
                    }
                    break;
               case 'I':
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'D':
                         *cmd=CMD_HIDE;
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
                         break;
                    }
                    break;
               case 'U':
                    *cmd=CMD_HUNT;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'N':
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
                         break;
                    }
                    break;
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
               }
               else {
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
               }
               break;
          case 'M':
               *cmd=CMD_NONE;
               if (word[1] == '\0') {
                    break;
               }
               switch (toupper(word[1])) {
               case 'A':
                    *cmd=CMD_MAP;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'P':
                         if (word[3] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'R':
                         *cmd=CMD_MARKUP;
                         if (word[3] == '\0') {
                              break;
                         }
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
                    *cmd=CMD_MESMERIZE;
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'S':
                         if (word[3] == '\0') {
                              break;
                         }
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
                              break;
                         default:
                              *cmd=CMD_NONE;
                              break;
                         }
                         break;
                    case 'D':
                         *cmd=CMD_MEDITATE;
                         if (word[3] == '\0') {
                              break;
                         }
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
                    *cmd=CMD_MIDRANK;
                    if (word[2] == '\0') {
                         break;
                    }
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
               *cmd=CMD_NONE;
               if (word[1] != '\0') {
                    switch (toupper(word[1])) {
                    case 'E':
                         *cmd=CMD_NE;
                         if (word[2] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'W':
                         *cmd=CMD_NW;
                         if (word[2] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'O':
                         if (word[2] == '\0') {
                              break;
                         }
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
               case 'R':
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'D':
                         *cmd=CMD_BUY;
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
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'P':
               parse_p_command(cmd,word);
               break;
          case 'Q':
               *cmd=CMD_QUIET;
               if (word[1] != '\0') {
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
                         break;
                    }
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
                    if (word[2] == '\0') {
                         break;
                    }
                    switch (toupper(word[2])) {
                    case 'R':
                         if (word[3] == '\0') {
                              break;
                         }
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
                              }
                              *cmd=CMD_VERBOSE;
                              break;
                         case 'S':
                              *cmd=CMD_VERSION;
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
               parse_w_command(cmd,word);
               break;
          case 'Z':
          default:
               break;
          }
     }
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
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'L':
               *cmd=CMD_PLAY;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'I':
               *cmd=CMD_PICKLOCK;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'R':
               *cmd=CMD_PROFILE;
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'O':
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'O':
               *cmd=CMD_POWERS;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'U':
               *cmd=CMD_PUNCH;
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'N':
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               case 'R':
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
          case 'A':
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'R':
                    *cmd=CMD_PARTY;
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'T':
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
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'E':
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'A':
                    *cmd=CMD_READY;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               case 'P':
                    *cmd=CMD_REPAY;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               case 'M':
                    *cmd=CMD_REMOVE;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               case 'S':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'T':
                         *cmd=CMD_REST;
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'E':
                         *cmd=CMD_RESEARCH;
                         if (word[4] == '\0') {
                              break;
                         }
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
                              break;
                         }
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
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
                         case 'L':
                              if (word[5] == '\0') {
                                   break;
                              }
                              switch (toupper(word[5])) {
                              case 'L':
                                   *cmd=CMD_REROLL;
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
          case 'O':
               *cmd=CMD_ROB;
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'B':
                    if (word[3] != '\0') {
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
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'A':
               *cmd=CMD_SAVE;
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
          case 'C':
               *cmd=CMD_SCAN;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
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
               }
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
                    break;
               }
               switch (toupper(word[2])) {
               case 'U':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'N':
                         *cmd=CMD_SOUND;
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
                    case 'T':
                         if (word[4] == '\0') {
                              break;
                         }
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
          case 'P':
               *cmd=CMD_SPELLS;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'N':
               *cmd=CMD_SNEAK;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'Y':
               *cmd=CMD_SYSOP;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'H':
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'A':
                    *cmd=CMD_SHARE;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               case 'O':
                    *cmd=CMD_SHOOT;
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
          case 'T':
               *cmd=CMD_STATUS;
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'A':
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'T':
                         if (word[4] == '\0') {
                              break;
                         }
                         switch (toupper(word[4])) {
                         case 'L':
                              *cmd=CMD_STATLINE;
                              if (word[5] == '\0') {
                                   break;
                              }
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
                                   break;
                              }
                              break;
                         case 'U':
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
                    case 'S':
                         *cmd=CMD_STASH;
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
               case 'O':
                    *cmd=CMD_STOCK;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    }
                    break;
               default:
                    *cmd=CMD_NONE;
                    break;
               }
               break;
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
                    break;
               }
               break;
          case 'M':
               if (word[2] == '\0') {
                    break;
               }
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
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'A':
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'K':
                    *cmd=CMD_TAKE;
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
               case 'L':
                    *cmd=CMD_TALK;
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
               case 'M':
                    *cmd=CMD_TAME;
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
                    break;
               }
               break;
          case 'E':
               *cmd=CMD_TEXT;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'H':
               *cmd=CMD_THROW;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'O':
               *cmd=CMD_TOPTEN;
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          case 'R':
               if (word[2] == '\0') {
                    break;
               }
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
                    break;
               }
               break;
          default:
               *cmd=CMD_NONE;
               break;
          }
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
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'P':
               *cmd=CMD_UP;
               if (word[2] != '\0') {
                    *cmd=CMD_NONE;
               }
               break;
          case 'S':
               *cmd=CMD_USE;
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'E':
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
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
               case 'R':
                    *cmd=CMD_UNREADY;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'I':
                    *cmd=CMD_UNINVITE;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'S':
                    *cmd=CMD_UNSTOCK;
                    if (word[3] == '\0') {
                         break;
                    }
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
     *cmd=CMD_NONE;
     if (word[1] != '\0') {
          switch (toupper(word[1])) {
          case 'E':
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'A':
                    *cmd=CMD_WEAR;
                    if (word[3] == '\0') {
                         break;
                    }
                    switch (toupper(word[3])) {
                    case 'R':
                         if (word[4] != '\0') {
                              *cmd=CMD_NONE;
                         }
                         break;
                    case 'L':
                         *cmd=CMD_WEALTH;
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
                         break;
                    }
                    break;
               case 'S':
                    if (word[3] != '\0') {
                         *cmd=CMD_WEST;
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
                    break;
               }
               break;
          case 'H':
               if (word[2] == '\0') {
                    break;
               }
               switch (toupper(word[2])) {
               case 'O':
                    *cmd=CMD_SCAN;
                    if (word[3] != '\0') {
                         *cmd=CMD_NONE;
                    }
                    break;
               case 'I':
                    *cmd=CMD_WHISPER;
                    if (word[3] == '\0') {
                         break;
                    }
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
               case 'E':
                    *cmd=CMD_WIELD;
                    if (word[3] == '\0') {
                         break;
                    }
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
                         break;
                    default:
                         *cmd=CMD_NONE;
                         break;
                    }
                    break;
               case 'T':
                    *cmd=CMD_WITHDRAW;
                    if (word[3] == '\0') {
                         break;
                    }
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
          *cmd=CMD_WEST;
     }
}
