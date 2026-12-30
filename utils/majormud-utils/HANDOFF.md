# MajorMUD 1.11p offline utilities and companion DLL (DOS and Windows NT)

Status: **six of seven files byte-identical; `ICOMP.EXE` is not reconstructed.** `ICOMP.EXE` is not a MajorMUD program
(see below). Because of it, a plain `build.py` ends with exit status 2, not 0.

| Built file | Size | SHA-256 (built = reference) | `cmp -s` |
|---|---|---|---|
| `out/nt/wccmmutl.exe` | 106496 | `e509a3f73bd032e5bed8218f100ce0e664d5d22a6b0be30e0853a031788dc4b7` | 0 |
| `out/nt/dbcon.exe` | 81920 | `39b3506fce660aca657f45001ba39c6b6907de996fcb7eaaacf4c3db61e7a024` | 0 |
| `out/nt/wccmmpls.dll` | 28672 | `bc15929af9f0b0693b123683b55f1752ae7f703d620cdcb79d9b2a185e408aa5` | 0 |
| `out/dos/WCCMMUTL.EXE` | 110920 | `f40960d0581c5f4d29994b71bd694736ae03c2bfa7fcaa74382535eba19fea7e` | 0 |
| `out/dos/DBCON.EXE` | 99578 | `32446589a85d230dba704a940393665177e60e504f0fe20da9ab2f848d6d1fb5` | 0 |
| `out/dos/WCCMMPLS.DLL` | 29333 | `c41035807b8b23b197006e85b5f602881a95528f5898a33267d2d793bf4f0a2e` | 0 |
| `ICOMP.EXE` | 119808 | reference `1bccbd7cbfee153f598604d3365c53fb8bac8b05cbf466b2fe56e031b8631c48` | not built |

References, extracted again by every build and checked against these hashes:

- NT: `MajorMUD - WCCMMUD 1.11p-WG3NT NT.rar` → `WCCNT8PJ/WCCMMUD.Z` (InstallShield 3); `ICOMP.EXE` is `WCCNT8PJ/ICOMP.EXE`.
- DOS: `MajorMUD 1.11p DOS [WCCWG8PJ].zip` → `WCCMMUD.ZIP`.

No built file is modified after linking. `build.py` rejects sources with inline assembly, `__emit__` or long hex runs.

## Commands

    python3 -B build.py                 delete obj/ out/ ref/ .wine/, extract, build, compare (about a minute)
    python3 -B build.py --skip-icomp    the same, but ICOMP.EXE does not count: 0 if the six files are identical
    python3 -B build.py --keep          keep obj/ and .wine/ afterwards
    python3 -B compare.py               compare out/ with ref/ only

Exit status: 0 all identical, 1 a failure or a difference, 2 only `ICOMP.EXE` is missing.

## ICOMP.EXE

It calls itself "InstallShield File Compressor, Copyright(c) 1990-1995 Stirling Technologies". It packs the `.Z` files
of an InstallShield 3 installation. It is not an item or script compiler, and has nothing of MajorMUD in it.

- PE header: linker 2.55, linked 1996-01-15 21:15:39 UTC. That points to Microsoft Visual C++ 2.x.
- No Visual C++ 2.x was found on this machine (searched /home/retroreverse, /mnt, /media, /srv); the nearest is 4.2.
- To finish it: obtain that compiler and its run-time library, then write the source from the disassembly.

## Compilers and flags (`config.py` has the exact lists)

| | Compiler and linker | Main flags | Libraries |
|---|---|---|---|
| NT, all three | BCC32 5.0, TLINK32 1.6.71 under Wine | `-tWM -3 -DGCWINNT -D_RTLDLL -d -K -c -k- -N- -a8 -Ob -Oe -Ot -Ol -Oc -Z -Om` | `CW32MTI`, `import32`; programs also `ntgcomm` (WG 3.00) |
| DOS programs | BCC 4.52, TLINK 7.00 under dosbox-staging | `-ml -2 -P-c -d -Tt -K -c -g0` | `LGCOMM` (WG 1.01), `CL` |
| DOS DLL | the same | `-mh! -h -2 -P-c -d -Tt -K -c -Ob -Oe -Os -k- -Ol -Op -g0 -DPHARLAP` | `PHAPI` (Phar Lap 286), WG 2.00 `GSBLIMP`, `GALIMP` |

NT link flags: `-V3.10 -Tpe -ap -m -c` (`-Tpd` for the DLL).

## What the exact build depends on

- **August 1996 `C0X32.OBJ`, `C0D32.OBJ`, `CW32MTI.LIB`** with the February 1996 compiler, as for `../majormud-nt`.
- **Worldgroup 1.01 developer's kit** for the DOS programs (`GALDSRC.ZIP`: `DLIB/LGCOMM.LIB`, `SRC/*.H`).
- **Clocks** (libfaketime, UTC): TLINK32 stores the link time in the PE header; `LJNMMPLS.C` uses `__DATE__` and
  `__TIME__`. They are `CLOCK` in `config.py`. The DOS programs store no time.
- **Unit order**: DOS `WCCMMUTL LJNMISC2 LJNUTIL LJNAEDIT`; NT `WCCMMUTL LJNUTIL LJNMISC2 LJNAEDIT`.
- **DOS stub of the NT `WCCMMUTL.EXE`**. The vendor linked it with `STUB`, using a copy of Phar Lap's `GORUN286.EXE`
  that carries their own licence data. The toolchain's copy differs from it in 24 bytes. The build therefore takes the
  stub, as a linker input, from another program of the same vendor: the first 11113 bytes of `wccinst.exe` in
  `MajorMUD - WCCMMUD 1.11o-WG3NT NT.zip` → `_SETUP.LIB`. So **the first 0x2c00 bytes of that one file are not made from
  source here**. They are Phar Lap's program, not MajorMUD's, and never come from the reference file itself.

## Sources

- `SRC/UTL`, `SRC/DBCON`, `SRC/PLS`: written from the disassembly; one source for DOS and NT, with `#ifdef GCWINNT` and
  `SRC/INC/MUDPORT.H` for the differences. The original names and comments are not known.
- `SRC/COMMON/LJNMISC2.C`: the same file as `../majormud-nt/SRC/LJNMISC2.C`.
- `SRC/LIB/*.def`: ordinals for the import libraries of the NT DLL.

Source forms chosen only to match; the original's wording is not known:

- `spare` and `spare...`: variables and record fields that are never used, or whose meaning is unknown.
- `if`/`else` instead of `?:`, nested instead of joined `if`s, and similar choices in `SRC/UTL`.
- `strcpy(...,"\0")` in `clear_action`; the place of `userid`, which differs between DOS and NT.

## Inputs outside this directory

All are only read; the paths are in `config.py`. Toolchains, headers, import libraries and `libfaketime.so.1` are under
`research/` and `reconstructions/wg-cs-gcspcli/`; the archives are under `MAJORMUD_ARCHIVES` and `WORLDGROUP_ARCHIVES`.
Python 3, `7z`, `wine` and `dosbox-staging` must be installed (used here: 7-Zip 26.06, Wine 11.23, dosbox-staging 0.83.1).

## Not done

- None of the programs was run. The check is byte identity.
- Nothing is committed to git.

Do not print or copy the registration and activation constants in the sources (`LJNMISC2.C` and its callers).
