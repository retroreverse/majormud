# MajorMUD 1.11p for Worldgroup 3 NT: WCCMMUD.DLL

Status: **byte-identical**. `python3 -B build.py` deletes `obj/`, `out/`, `ref/` and `.wine/`, rebuilds from C and
compares; the last clean run ended with `cmp -s` exit 0.

| | |
|---|---|
| Built file | `out/wccmmud.DLL`, 643072 bytes |
| SHA-256 (built and reference) | `5a99e7c34cf9cf58dc6e97fc3ef28f1bd83f9bcec15ca59ad08826d2f21d2077` |
| Reference | `MajorMUD - WCCMMUD 1.11p-WG3NT NT.rar` → `WCCNT8PJ/WCCMMUD.Z` (InstallShield 3) → `wccmmud.dll` |
| PE sections | header, CODE, DATA, .idata, .edata, .reloc: 0 bytes differ |
| Relocations / imports / exports | 13920 / 210 / 592, all equal |

The linked file is never modified. There is no inline assembly and no raw hex byte run. `build.py` checks the sources
for both, and for offset-style placeholder names, before it compiles.

## Commands

    python3 -B build.py          clean rebuild and comparison (under 2 minutes)
    python3 -B build.py --keep   keep obj/ and .wine/
    python3 -B build.py --link   link the existing objects again
    python3 -B compare.py        compare only
    tools/go.sh [UNIT ...]       compile for development (obj/dev), count the functions that match
    tools/m.sh FN                differences of one function (needs the Python module capstone;
                                 PY=/path/to/python3 selects the interpreter)

## Inputs outside this directory (paths in `config.py`, each has an environment variable)

- `BC50`: BCC32 5.0, TLINK32 1.6.71 and IMPLIB, with `import32.lib` (February 1996).
- `BC50_AUG`: `C0D32.OBJ` and `CW32MTI.LIB` of August 1996. February's are 60 and 24 bytes shorter in the start-up code.
- `BC50_INC`: the compiler's headers. The Worldgroup headers are in `vendor/inc`; the `.def` files for the import
  libraries are in `vendor/lib`.
- `FAKETIME_LIB`: libfaketime. `MAJORMUD_RAR`: the archive, which is only read. `7z` and `wine` must be installed.

## What the exact build depends on

- **Link clock** `2006-01-09 12:05:32`: TLINK32 stores it as a packed DOS time in the PE header.
- **Compile clock** `2005-12-30 14:20:26`: only `LJNGAME.C` uses `__DATE__` and `__TIME__`. It compiles alone under the
  fixed clock, because parallel compiles under a frozen clock hang.
- **Unit order** in `config.py`; `cw32mti.lib` before `import32.lib` (import order).
- **Export numbers** follow the order of the `EXPORT` prototypes in `MAJORMUD.H`; 1-8 come from `WCCMMUD.DEF`.
- **Data order**: variables with an initialiser, even `=0`, go to `_DATA`; the others go to `_BSS`.
- `LJNABTXT.C` holds only the ability name table. The reference has that table between the data of LJNHELP and LJNACMB.

## Source forms chosen only to match

These produce the right bytes. The original's wording is not known.

- `FRESH_RECORD` (`MAJORMUD.H`; used in `move_user` and `monster_cast_area`): its dead store changes the register choice.
- `char ans[2]` in `ljnvfy`: never used. Without it, `handle_CHAR_input` gets a larger stack frame.
- `rc=rc;` in `cmd_look`: no code, but it changes the register choice.
- `spare...` names: variables and fields that the DLL never uses, or whose meaning is unknown.

## Comments in the sources

The files are based on the 16-bit 1.11p source (`WCCMMUD-1.11p-source.zip`). Addresses such as `2:5B9A` or `ds43:00BE`
in comments, and remarks on BC 4.52, are about that 16-bit DLL, as `MAJORMUD.H` says at the top. Those comments were
not all reviewed for the NT build.

## Not done

- The DLL was not run under Worldgroup. The check is byte identity.
- Nothing is committed to git.

Do not print or copy the registration and activation constants in the sources. `tools/match.py` hides the functions
that contain them (`HIDDEN`).
