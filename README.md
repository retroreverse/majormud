# MajorMUD (`WCCMMUD.DLL, WCCMMPLS.DLL`)

Unified MajorBBS / Worldgroup source repository (DOS + NT + support utilities).

## Status Summary

| Field | Value |
|---|---|
| **Module / Game** | MajorMUD |
| **DLL / Binary ID(s)** | `WCCMMUD.DLL, WCCMMPLS.DLL` |
| **Version(s)** | 1.11p (WG2 DOS & WG3 NT) |
| **DOS Platform** | Yes (BC++ 4.5 NE16) |
| **NT Platform** | Yes (BC++ 5.0 PE32) |
| **DOS Byte-Exact** | Whole-DLL Exact (`cmp -s` exit 0, 927,381 B, SHA-256 `e3085336...`, live-verified from unified `src/`) (+ `WCCMMUTL.EXE`) |
| **NT Byte-Exact** | Whole-DLL Exact (`WCCMMUD.DLL` + `WCCMMPLS.DLL` + 5/6 utils) |
| **Humanization** | Full |
| **Source Unification** | Unified `src/` with `#ifdef GCWINNT` (51 merged files from `WCCMMUD-1.11p-source.zip` + `majormud-nt`, 0 DOS-only, 1 NT-only) + `utils/majormud-utils/` |
| **Support Utilities** | 6/7 offline utilities & NT `WCCMMPLS.DLL` in `utils/majormud-utils/` |

## Build & Verification

```bash
python3 build.py                 # build & verify all targets (DOS, NT, utils)
python3 build.py --target dos    # DOS only (or BUILD_TARGET=dos)
python3 build.py --target nt     # NT only  (or BUILD_TARGET=nt)
python3 build.py --target utils  # support utilities only
```

Original per-target handoff and recovery notes are preserved in `dos/`, `nt/`, `utils/`, or `docs/`.

## Known Original Bugs & DOS/NT Divergences (For Future Light-Patch Pass)

> Kept verbatim in this repository to preserve byte-exactness (`cmp -s` exit 0). Planned for cleanup in a future light-patch branch.

- **Obsidian DOS vs. NT Audit Findings (P0/P1/P2):**
  - **P0 (Shared `S1`):** `mud_agent_write` known client input-length defect in both editions.
  - **P1 (NT `N1`/`N2`):** `LJNUPDT.C` hardcodes `#define TEXTOVERHEAD 23` (2 bytes too few on NT/x64 where `offsetof(textblk, text) == 24`); NT update omits 819 text bytes across 110 blocks.
  - **P1 (DOS `F-1`, fixed in NT):** `unsigned mr - 50 > 0` underflows for MR < 50 on 16-bit DOS, giving low-MR players 50% *less* armor-spell damage instead of bonus damage.
  - **P2 (`printmap`):** NT clips sysop map grid from DOS `18×8` down to `8×15`.
- **Preserved original bugs / `(sic)` quirks:**
  - `LJNMISC2.C`: /* (sic) added when a subtraction in */
  - `LJNMISC2.C`: /* subtract it; (sic) below zero 250 is added, not 256 */
  - `LJNMISC2.C`: /* Add the digits of the add-on number to the code, again and again: the first digit goes to the first character, the next to the next one, 
  - `LJNABIL.C`: /* (sic) The "slot is in use" test reads slot i (the index of the spell on the character) instead of slot j, so the spell's abilities are fo
  - `LJNABIL.C`: /* Tells whether anything gives an active monster an ability: the spells cast on it, its known-monster record (looked up here when known is 
  - `LJNABIL.C`: /* (sic) reads mon before monnum is looked at (see above) */


## Release Notes (Patched / Dual-Platform)

See [`RELEASE_NOTES.md`](./RELEASE_NOTES.md) for the full sysop changelog, bug fixes, and DOS/NT design choices.
- **NT Text Update Record Overhead (`N1`/`N2`):** Fixed hardcoded `#define TEXTOVERHEAD 23` in `src/LJNUPDT.C` to `25` on NT (`#ifdef GCWINNT`) vs `23` on DOS, preventing 2-byte-short text block allocations during NT release updates.
- **DOS Magic Resistance Underflow (`F-1`):** Cast `plr->mr - 50` to signed `(int)` in `src/LJNMONST.C` so 16-bit DOS no longer underflows unsigned `mr < 50`, fixing the bug where low-MR players took 50% *less* armor damage instead of bonus damage.
- **Unified DOS + NT Codebase:** Both MajorBBS/WG2 DOS (`WCCMMUD.DLL`, 927,381 B baseline) and WG 3.x NT (`WCCMMUD.DLL`, 643,072 B baseline) now build from one unified `#ifdef GCWINNT` `src/` tree.
- **Uppercase `LONG`/`CHAR` String-Literal Corruptions:** Fixed `"too LONG"` (`LJNCMDA.C`, `LJNCMDB.C`), `"Life for this CHAR"` (`LJNDISP.C`), and `"After a LONG thought, you take your own life"` (`LJNMISC5.C`) back to proper lowercase (`"long"` / `"char"`).
- **Obsidian `S1` (P0, `LJNMISC4.C`):** Bounded `mud_agent_write()` client command copies (`sau:gencmnd` / `sau:vterm`) to `length < INPSIZ` to prevent kernel `input[]` buffer overrun.
- **Obsidian `S2` (P1, `LJNLOG.C`):** Reserved 1 byte for the NUL terminator (`vdasiz - 1`) in `edit_mud_ini()`.
- **Obsidian `S10` (P1, `LJNCMDA.C`):** Fixed `cmd_unstock()` so gang shop stock is only decremented when `add_item_to_room()` succeeds.
- **Obsidian `S11` (P1, `LJNUTIL.C`):** Initialized `need = NULL` and guarded `galfree(need)` in `add_experience()`.
- **Obsidian `S15` (P1, `LJNUTIL.C`):** Fixed `borrow_gold()` to precheck `borrowed * loancrdrate` credits before deducting collateral.

## Preservation & Rights Disclaimer

I claim **no ownership, copyright, or rights of any kind** over this software or this reconstructed source code. All rights remain with the original author(s) and rights holder(s).

This full decompilation is shared solely for historical preservation, education, bug fixing, and keeping decades-old software running on modern systems where the original source code is no longer publicly available. With modern LLMs, anyone can already decompile legacy binaries like this on their own—by sharing the finished reconstruction, I hope to save others from repeating the exact same compute-heavy experiments, wasting time, money, and electricity, and driving up power and GPU prices for everyone else.

- **If you are the original rights holder and lost your source code:** You are completely free to take this reconstruction and make it your own.
- **If you are the original rights holder and do not want this code hosted here:** Please contact me and I will gladly remove the reconstructed source code right away. If removed, I will replace it with a deterministic decompiler and script pipeline so that anyone who already owns an original binary can regenerate the code locally without needing an LLM—avoiding the wasted power, money, time, and hardware/energy cost of repeating the work.
