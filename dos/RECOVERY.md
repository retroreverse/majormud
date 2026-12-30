# MajorMUD 1.11p (WCCMMUD.DLL): recovery report

## Result

| | |
|---|---|
| Original | `WCCMMUD.DLL`, MajorMUD 1.11p for Worldgroup 2: 927,381 bytes, 82 segments, 591 exported functions |
| Recovered source | 47 C files (one per object of the original), `MAJORMUD.H` and three generated message headers; about 106,000 lines with comments |
| Functions | 819. **All 819 compile to exactly the original's code**, including the two largest, `ljngame_sttrou` and `cmd_sysop` (below). |
| Data | **Identical for all 47 objects**: every variable, initial value and string literal, in the original's order |
| Linked DLL | **Byte-identical to the original**: 927,381 bytes, same SHA-256 (`e308533696e1e64cf52715921d94d4245f4708f56ea048e4f7c6ec9b564b725f`). No byte differs ("The linked DLL"). |

## How the source was recovered and checked

1. **Compiler.** The original was built with Borland C++ 4.52 and the Worldgroup 2 SDK's standard
   options for module DLLs (`MAKDLL.CFG`). The same toolchain rebuilds the SDK's own sample modules
   byte for byte, which is how it was identified. The DLL's own build stamp reads
   `1.11p-WG (Dec 30 2005 14:20:05)`, years after that compiler's release, so Borland C++ 4.0 and
   4.5 were also tried on the whole module. 4.0 fails on many objects; 4.5 compiles LJNPEND
   differently. 4.52 is the only version that reproduces every object.
2. **Object boundaries.** The DLL's 82 segments and its relocation records show how it was put
   together from 47 object files: their code ranges, their data and their link order. Each
   source file recreates one object.
3. **Per-object comparison.** Each file was written as C, compiled with that toolchain, and its
   object compared with the corresponding part of the original DLL. The comparison covered the
   code bytes, every relocation target, the data image and the order of the string literals. It
   was repeated until they matched.
4. **Whole-DLL comparison.** All 47 objects were linked with TLINK, in the original order and with
   the original export table, and the resulting DLL was compared with the original.
5. **Names.** Function names come from the original's export table and its own debug strings.
   Variables, types and constants are named from how the code uses them: strings, kernel calls,
   the module's documentation and data files. A meaning that could not be proven is marked as
   inferred in the comments.

## Results per file

| File | Code (segment:offsets) | Code bytes | Functions | Data segment | Result |
|---|---|---|---|---|---|
| LJNUTIL.C | 2:0000-FAF2 | 64,242 | 105 | 35 | identical (code and data) |
| LJNGAME.C | 3:0000-DCE2 | 56,546 | 40 | 36 | identical (code and data), including `ljngame_sttrou` |
| LJNCMDS.C | 4:0000-1218 | 4,632 | 2 | 37 | identical (code and data) |
| LJNPARSE.C | 5:0000-5345 | 21,317 | 7 | 38 | identical (code and data) |
| LJNBKGND.C | 6:0000-3EA2 | 16,034 | 41 | 38 | identical (code and data) |
| LJNTABLE.C | 7:0000-00CC | 204 | 2 | 39 | identical (code and data) |
| LJNMONST.C | 8:0000-71E0 | 29,152 | 26 | 40 | identical (code and data) |
| LJNCOMBT.C | 9:0000-6890 | 26,768 | 17 | 41 | identical (code and data) |
| LJNBUFF.C | 10:0000-5A69 | 23,145 | 104 | 42 | identical (code and data) |
| LJNGLOBL.C | - | 0 | 0 | 43 | data identical (no code) |
| LJNDISP.C | 11:0000-A260 | 41,568 | 60 | 44 | identical (code and data) |
| LJNABIL.C | 12:0000-18FC | 6,396 | 11 | 45 | identical (code and data) |
| LJNSPELL.C | 13:0000-C718 | 50,968 | 26 | 46 | identical (code and data) |
| LJNUSE.C | 14:0000-1899 | 6,297 | 14 | 47 | identical (code and data) |
| LJNHELP.C | 14:1899-1DE8 | 1,359 | 1 | 48 | identical (code and data) |
| LJNACMB.C | 15:0000-15B1 | 5,553 | 27 | 49 | identical (code and data) |
| LJNMAP.C | 16:0000-1A0E | 6,670 | 16 | 50 | identical (code and data) |
| LJNMISC1.C | 16:1A0E-1E2D | 1,055 | 5 | 51 | identical (code and data) |
| LJNEVIL.C | 17:0000-10E1 | 4,321 | 19 | 52 | identical (code and data) |
| LJNEXITS.C | 17:10E1-197A | 2,201 | 4 | 53 | identical (code and data) |
| LJNPEND.C | 18:0000-1464 | 5,220 | 7 | 54 | identical (code and data) |
| LJNCMDA.C | 19:0000-ACF3 | 44,275 | 54 | 55 | identical (code and data) |
| LJNRSTK.C | 20:0000-077D | 1,917 | 5 | 56 | identical (code and data) |
| LJNMISC2.C | 20:077D-103C | 2,239 | 9 | 57 | identical (code and data) |
| LJNUPDT.C | 21:0000-6339 | 25,401 | 38 | 58 | identical (code and data) |
| LJNGANG.C | 22:0000-0831 | 2,097 | 5 | 59 | identical (code and data) |
| LJNACTS.C | 22:0831-159F | 3,438 | 4 | 60 | identical (code and data) |
| LJNCMDB.C | 23:0000-9C9D | 40,093 | 26 | 61 | identical (code and data), including `cmd_sysop` |
| LJNMULT.C | 24:0000-009E | 158 | 3 | 62 | identical (code and data) |
| LJNTELL.C | 24:009E-0CD0 | 3,122 | 6 | 63 | identical (code and data) |
| LJNMISC3.C | 24:0CD0-0E7F | 431 | 6 | 64 | identical (code and data) |
| LJNGLOB2.C | - | 0 | 0 | 65 | data identical (no code) |
| LJNSUPP.C | 25:0000-3BF3 | 15,347 | 42 | 66 | identical (code and data) |
| LJNMISC4.C | 26:0000-0329 | 809 | 7 | 67 | identical (code and data) |
| LJNSPEC.C | 27:0000-37EC | 14,316 | 12 | 68 | identical (code and data) |
| LJNPERM.C | 28:0000-0D4C | 3,404 | 6 | 69 | identical (code and data) |
| LJNBULL.C | 28:0D4C-10DC | 912 | 3 | 70 | identical (code and data) |
| LJNPRMPT.C | 29:0000-0FBA | 4,026 | 8 | 71 | identical (code and data) |
| LJNMISC5.C | 30:0000-110D | 4,365 | 6 | 72 | identical (code and data) |
| LJNADDON.C | 30:110D-1903 | 2,038 | 11 | 73 | identical (code and data) |
| LJNFIND.C | 31:0000-1ABF | 6,847 | 5 | 74 | identical (code and data) |
| LJNFORGT.C | 31:1ABF-1ED7 | 1,048 | 7 | 75 | identical (code and data) |
| LJNLOG.C | 32:0000-0AF5 | 2,805 | 5 | 76 | identical (code and data) |
| LJNLOG2.C | 32:0AF5-0CDB | 486 | 6 | 77 | identical (code and data) |
| LJNSPDAT.C | 32:0CDB-0E65 | 394 | 3 | 78 | identical (code and data) |
| LJNROOMC.C | 33:0000-1E81 | 7,809 | 4 | 79 | identical (code and data) |
| LJNTOP.C | 34:0000-1A6F | 6,767 | 4 | 80 | identical (code and data) |

## The two largest functions

`ljngame_sttrou` (LJNGAME.C, the module's input routine: every line a player types; 11,973 bytes)
and `cmd_sysop` (LJNCMDB.C, the SYSOP command and all its subcommands; 16,428 bytes) were the
last to match. Their logic was recovered early, but the layout of their jumps was not. Several
branches end with the same instructions, and Borland's jump optimiser keeps one copy of that
ending and turns the others into jumps to it. Which copy it keeps depends on the whole function,
so a change in one place moves copies elsewhere. Both functions are also so large that the
compiler turns dead-code elimination off for them, so unreachable jumps stay in the code and show
how the original source was written.

Both now compile to exactly the original's bytes, and the source says in each function's
description which shapes of the original C produce that layout. The shapes that mattered were small
and behaviour-neutral:

* a branch that ends without a `return` or an exit of its own, so that its closing jump lands on
  the code that follows (for example the P/E and race-change cases of the main menu in
  `ljngame_sttrou`);
* a statement written once after an `if`/`else`, not in each branch (`DISBAND`);
* a `return(rc)` that the original did not have before the function's final one (twenty were
  removed from `cmd_sysop`; each was checked to change no behaviour);
* a block scope that declares its own locals (`TWEAK CLEAR`), and block ends written as labels
  that no `goto` uses (two in the race case of `ljngame_sttrou`). Which original construct
  produced those two labels is not known; the labels give the original's bytes.

Before the layout matched, a control-flow comparison that replays both versions from every
matching point had already found no difference in what they execute.

## The linked DLL

Built from this source with `BUILD.BAT`, the DLL is 927,381 bytes like the original and is
**identical to it, byte for byte**: the executable header, all 591 export entry points, every code
segment (including the relocation records) and all data. The SHA-256 hashes of both DLLs are in
`README.md`.

## Compiler options inside the source

The original was compiled with `MAKDLL.CFG`. In three files its code shows global register
allocation (`-Oe`) and dead-code elimination (`-Ob`) switched off from the file's largest
function to the end of the file. The compiler does that by itself. Those functions are too large
for its global register allocation, whose working tables would pass 64 KB, so it quietly gives up
and switches both optimisations off for the rest of the file. This was confirmed in two ways:
compiling with and without the option lines gives the same code, and a copy of the compiler with
that size check disabled compiles each large function, and everything after it, differently. The
source states those regions with `#pragma option` lines that change nothing in the files as they
are. They keep the later functions' code the original's even if someone changes the large
function so that it becomes small enough for register allocation.

Two other option changes are real; without them the code differs:

| File | From | Options | Needed? |
|---|---|---|---|
| LJNPEND.C | the whole file | `-Od -Ob -Oe -Os -Op -O`: the SDK options without loop optimisation (`-Ol`) | yes |
| LJNSPELL.C | `cast_user_target` (13:6AD6) | `-O-p`: no copy propagation; back on (`-Op`) from `cast_monster_target` (13:9360) | yes |
| LJNSPELL.C | `cast_user_target` (13:6AD6), after `cast_no_target` | `-O-e -O-b` | states the compiler's own change |
| LJNCMDB.C | `cmd_drop` (23:625F), after `cmd_sysop` | `-O-e -O-b` | states the compiler's own change |
| LJNGAME.C | `ljngame_sttrou` (3:49A2) | `-O-b` | states the compiler's own change |
| LJNGAME.C | `ljngame_stsrou` (3:7BBA) | `-O-e -O-b` | states the compiler's own change |

## Original program defects kept as they are

The source reproduces the original's behaviour, including its mistakes. Each one found is marked
`(sic)` in a comment that says what goes wrong. There are 370 such notes, most of them small:
misspelt texts, unreachable code, values computed and never used. The ones that matter most:

* **Client command length (LJNMISC4.C, `mud_agent_write`, the `sau:gencmnd` request).** The
  length of a command sent by a Worldgroup client program is not checked against the size of
  the kernel's input buffer before the command is copied into it. A connected client that sends
  an over-long command can overwrite memory after the buffer. This is reachable by any user with
  the client program, so it is the most serious defect found. The fix, if the module is
  maintained, is to limit the copy to the input buffer's size.
* **Online configuration editor (LJNLOG.C, `edit_mud_ini`).** When the configuration file fills
  the editing area completely, a terminating zero is written one byte past it. Only the sysop can
  trigger it.
* **Configuration reader (LJNLOG.C, `load_mud_ini`).** Shortening a key value writes a zero at a
  fixed position that can fall outside the line buffer for a malformed long line. Only a sysop's
  configuration file can trigger it.
* **Spell ability numbers (LJNSPELL.C, LJNROOMC.C).** The debug display of a spell's abilities
  accepts ability numbers up to 190, but the ability name table holds 0 to 187 and a closing
  empty entry at 188. A spell record with ability 189 or 190 makes it read past the table. This needs a sysop-installed record and the
  debug display switched on.
* **Item type names (LJNTABLE.C).** The item type name table has a stray "Shield" entry, so item
  lists and sysop dumps show the wrong type name for every type from 2 up. This affects only the
  display: the game itself uses the numbers correctly.

## Limits and open questions

* Which construct of the original C produced the two unreferenced block-end labels in the race
  case of `ljngame_sttrou` (above). The labels reproduce the bytes; the original spelling is not known.
* Names and meanings marked as inferred in the comments come from evidence rather than proof. The
  code they describe is the original's either way.
* 30 of the 188 ability numbers named in `MAJORMUD.H` appear only in the module's name table and
  not in its code. Their names are the table's, but their effects are not established.
