# MajorMUD 1.11p (WCCMMUD.DLL): recovered source code

This package holds the C source code of WCCMMUD.DLL, the MajorMUD 1.11p game module for
Worldgroup 2, recovered from the released DLL. It builds with the original toolchain into a
WCCMMUD.DLL that is identical to the original, byte for byte:

* **All 819 functions** compile to exactly the original's code, including the two largest,
  `ljngame_sttrou` (LJNGAME.C) and `cmd_sysop` (LJNCMDB.C).
* **All of the module's data** compiles to the original's bytes: variables, their initial values,
  and the string literals in their original order.
* **The linked DLL** has the original's size and SHA-256 hash (see "Checking the build").

`RECOVERY.md` explains how the source was recovered and checked, with the results per file;
`FILES.md` describes every source file.

## Contents

| Path | What it is |
|---|---|
| `SRC/*.C` | The 47 source files, one per object of the original DLL |
| `SRC/MAJORMUD.H` | The shared header: record layouts with field offsets, named constants, prototypes |
| `SRC/WCCMMUD.H`, `WCCMMHLP.H`, `WCCTEXT.H` | Message and option numbers, generated from the module's `.MSG` files |
| `SRC/WCCMMUD.DEF` | Module definition: the DLL name and its exports |
| `SRC/BUILD.BAT`, `SRC/BUILD.LNK` | The build: compile every file, then link in the original's order |
| `FILES.md` | What each source file does |
| `RECOVERY.md` | How the source was recovered and checked, with the results |
| `BUILT/WCCMMUD.DLL`, `BUILT/WCCMMUD.MAP` | The DLL that `BUILD.BAT` produced from this source, and its link map, for reference |
| `SHA256.TXT` | SHA-256 hashes of every file in the package and of the original DLL |

The source files use DOS line ends (CR LF), as the Worldgroup SDK's own files do.

## What you need

The module was built with the Worldgroup 2 SDK's standard procedure. You need the same three
products, installed as their own setup programs install them:

* **Borland C++ 4.52**: the compiler (BCC 4.52) and linker (TLINK 7.00). Use exactly this
  version. Other Borland versions also compile the source, but give different code: 4.0 and 4.5
  were tested, and neither reproduces the module.
* **Phar Lap 286|DOS-Extender SDK** (the `RUN286` directory). The build uses
  `BC4\LIB\C0PHDLL.OBJ`, the PHAPI library and `INC\PHAPI.H`.
* **Worldgroup 2 SDK** (the `WGSERV` directory). The build uses:
  * `SRC\MAKDLL.CFG`, the compiler options for module DLLs;
  * `SRC\XLTENV.EXE`;
  * the SDK headers;
  * the import libraries `DLIB\GALIMP.LIB`, `GSBLIMP.LIB` and `GMEIMP.LIB`.

  `WGSMSX.EXE` is needed only to regenerate the message headers.

You also need a DOS environment: MS-DOS, a Windows 9x DOS window, or DOSBox or DOSBox-X. It must
be set up as the installations leave it:

* `BC45\BIN` and `RUN286\BIN` are on the `PATH`;
* `PHARLAP` names the Phar Lap directory and `MBBS` the Worldgroup directory;
* Borland's `TURBOC.CFG` and `TLINK.CFG` list the include directories (`C:\BC45\INCLUDE`,
  `C:\RUN286\INC`, `C:\WGSERV\SRC`) and the library directories (`C:\BC45\LIB`,
  `C:\RUN286\BC3\LIB`, `C:\WGSERV\DLIB`).

The build was tested in DOSBox-X with this setup. A ready-made build kit is also available,
`WCCMMUD-1.11p-buildkit.zip`. It holds exactly the parts of the three products that the build
uses, with a DOSBox configuration, and its `BUILDKIT.md` explains its use.

## Building

1. Copy the `SRC` directory to the DOS machine, to any directory.
2. If the SDKs are not in `C:\WGSERV` and `C:\RUN286`, set `MBBS` and `PHARLAP` to where they
   are.
3. In that directory, run `BUILD.BAT`.

`BUILD.BAT` compiles each of the 47 files with the SDK's `MAKDLL.CFG`, the options the SDK uses
for every module DLL. The objects go to `OBJ\`. It then links them with TLINK, in the order of
the original DLL's code segments (`BUILD.LNK`, whose `%PHARLAP%` the SDK's `XLTENV` expands), using
`WCCMMUD.DEF`. The result is `WCCMMUD.DLL` and its map file `WCCMMUD.MAP`, next to the source.
The build stops at the first error and prints `BUILD FAILED`.

The compiler prints some warnings, such as "Conversion may lose significant digits" and
"Parameter ... is never used". They come from constructs of the original code that the source
reproduces as they are, and do not stop the build.

## Checking the build

With this package and the toolchain above, the built DLL has:

| | Original WCCMMUD.DLL | Built from this source |
|---|---|---|
| Size | 927,381 bytes | 927,381 bytes |
| SHA-256 | `e308533696e1e64cf52715921d94d4245f4708f56ea048e4f7c6ec9b564b725f` | `e308533696e1e64cf52715921d94d4245f4708f56ea048e4f7c6ec9b564b725f` |

`BUILT/WCCMMUD.DLL` in this package is that build, so it can be compared without installing the
toolchain. `FC /B WCCMMUD.DLL <original>` reports no differences. If your build gives a different
hash, check the compiler version first.

## Installing

Use the built DLL as the original: copy `WCCMMUD.DLL` into the Worldgroup directory together with
the module's other files from the 1.11p distribution. These are `WCCMMUD.MSG`, `WCCMMHLP.MSG`,
`WCCTEXT.MSG`, `WCCMMUD.MDF` and the `.VIR`/`.DAT` data files.

## Working on the code

* **Style.** The source follows the Worldgroup SDK's own coding format. Every function has a
  plain-English description, and every logical step has a comment. A comment marked
  *(inferred)* or `(inf)` states a meaning taken from evidence such as strings, names or
  documentation, not proven by the code itself.
* **The shared header.** `MAJORMUD.H` is included by every file. Its record layouts must stay as
  they are: they match the module's data files and the field offsets in its comments.
* **Exports.** The 591 exported functions carry the SDK's `EXPORT` keyword, and `WCCMMUD.DEF`
  gives ordinals 1 to 8 by name; the linker numbers the rest in link order. Keep both. They
  reproduce the original export table, which other modules may import by ordinal.
* **Compiler options.** A few `#pragma option` lines switch off some optimisations:
  * In `LJNPEND.C` and for part of `LJNSPELL.C` they reproduce option changes of the original.
  * In `LJNGAME.C`, `LJNCMDB.C` and the rest of `LJNSPELL.C` they state what the compiler
    does by itself after each file's largest function. There they keep the later functions'
    code the original's, even if you change that large function.

  `RECOVERY.md` explains both kinds. Keep the lines if you want the code to stay as close to the
  original as it is now. The DLL works without them.
* **After a change** the DLL no longer matches the original byte for byte. That is expected, and
  any version of the module built this way is a valid DLL. The two largest functions,
  `ljngame_sttrou` and `cmd_sysop`, are the most sensitive: the compiler's choice of which copy of
  an identical ending to keep, and where the unreachable jumps lie, depends on the whole
  function, so a small edit anywhere in either can move code far from the edit. The function
  descriptions in the source say which shapes the original's bytes depend on.
* **Message files.** If you change the layout of a `.MSG` file (add, remove or reorder options or
  messages), regenerate its header with the SDK's message compiler:
  1. Copy the `.MSG` file into `%MBBS%`.
  2. In `%MBBS%`, run `WGSMSX WCCMMUD -OSRC` (the module name without `.MSG`).
  3. Copy the new `%MBBS%\SRC\WCCMMUD.H` into `SRC`.

  The same applies to `WCCMMHLP` and `WCCTEXT`. This is the SDK's procedure for every module.
* **Adding a source file.** Add a compile line to `BUILD.BAT` and the object's name to
  `BUILD.LNK`.

## Where to read next

* `FILES.md`: what each of the 47 files does, in link order.
* `RECOVERY.md`: the method, the results for every file, the two largest functions,
  the compiler options, and the original program defects that the source keeps as they are.
