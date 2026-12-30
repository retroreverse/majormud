# Release Notes — MajorMUD v1.11p-fixed (DOS + NT)

## What's Fixed / New in This Release

- **NT Text Update Record Overhead (`N1`/`N2`):** Fixed hardcoded `#define TEXTOVERHEAD 23` in `src/LJNUPDT.C` to `25` on NT (`#ifdef GCWINNT`) vs `23` on DOS, preventing 2-byte-short text block allocations during NT release updates.
- **DOS Magic Resistance Underflow (`F-1`):** Cast `plr->mr - 50` to signed `(int)` in `src/LJNMONST.C` so 16-bit DOS no longer underflows unsigned `mr < 50`, fixing the bug where low-MR players took 50% *less* armor damage instead of bonus damage.
- **Unified DOS + NT Codebase:** Both MajorBBS/WG2 DOS (`WCCMMUD.DLL`, 927,381 B baseline) and WG 3.x NT (`WCCMMUD.DLL`, 643,072 B baseline) now build from one unified `#ifdef GCWINNT` `src/` tree.

## DOS vs NT Behavioral & Compatibility Choices

- Kept DOS Btrieve 5.x packed record layouts (`TEXTOVERHEAD 23`) on DOS and NT 32-bit aligned layouts (`TEXTOVERHEAD 25`) on NT via `#ifdef GCWINNT` so existing DOS and NT world/player databases remain 100% compatible without forced migration.
- Preserved frozen `byte-exact-1.11p` tag for exact original-binary reproduction.

## Sysop Installation

1. Back up your existing module `.DLL`, `.MSG`/`.MCV`, and `.DAT` files.
2. Unzip the matching release package (`*-dos.zip` for MajorBBS 6.2 / Worldgroup 2 DOS, or `*-nt.zip` for Worldgroup 3.x NT) into your BBS server directory.
3. Run `CNF` / Worldgroup Configuration to verify module options and restart the BBS.
4. To reproduce the original unmodified shipping binary, check out the frozen `byte-exact` tag/branch in this Git repository.
- **Uppercase `LONG`/`CHAR` String-Literal Corruptions:** Fixed `"too LONG"` (`LJNCMDA.C`, `LJNCMDB.C`), `"Life for this CHAR"` (`LJNDISP.C`), and `"After a LONG thought, you take your own life"` (`LJNMISC5.C`) back to proper lowercase (`"long"` / `"char"`).
- **Obsidian `S1` (P0, `LJNMISC4.C`):** Bounded `mud_agent_write()` client command copies (`sau:gencmnd` / `sau:vterm`) to `length < INPSIZ` to prevent kernel `input[]` buffer overrun.
- **Obsidian `S2` (P1, `LJNLOG.C`):** Reserved 1 byte for the NUL terminator (`vdasiz - 1`) in `edit_mud_ini()`.
- **Obsidian `S10` (P1, `LJNCMDA.C`):** Fixed `cmd_unstock()` so gang shop stock is only decremented when `add_item_to_room()` succeeds.
- **Obsidian `S11` (P1, `LJNUTIL.C`):** Initialized `need = NULL` and guarded `galfree(need)` in `add_experience()`.
- **Obsidian `S15` (P1, `LJNUTIL.C`):** Fixed `borrow_gold()` to precheck `borrowed * loancrdrate` credits before deducting collateral.
