"""Paths, flags, clocks and pinned hashes shared by build.py and compare.py."""
import os
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC, OBJ, OUT, REF, PREFIX = (HERE / n for n in ('SRC', 'obj', 'out', 'ref', '.wine'))
DEDOS = Path(os.environ.get('DEDOS', Path(os.environ.get('RETRO_WORKSPACE', '.'))))
RESEARCH = DEDOS / 'research'

# Read-only inputs.  NT: Borland C++ 5.0 and the Worldgroup 3.00 developer's kit.
BC5 = RESEARCH / 'nt-gsbl/toolchain/BC50'                    # BCC32, TLINK32, IMPLIB, libraries of February 1996
BC5_AUG = RESEARCH / 'nt-gsbl/toolchain/BC5/LIB'             # start-up object and run-time library of August 1996
BC5_INC = RESEARCH / 'dos-ico/toolchain/BC50/INCLUDE'
WG3 = DEDOS / 'reconstructions/wg-cs-gcspcli/donor/full/wg-3.00/server'
BC5_WIN = RESEARCH / 'wg-astring/toolchain/INC501'           # windows.h and what it includes
WG3_LIB = RESEARCH / 'wg-astring/ref/kits/k300'              # ntgcomm.lib
FAKETIME_LIB = RESEARCH / 'elwynor-rebuilds/ezedmpst/classic/EZEDMPST/libfaketime.so.1'

# DOS: Borland C++ 4.52, Phar Lap 286|DOS-Extender 3.12 and the Worldgroup 2.00 developer's kit.
WG2 = RESEARCH / 'wg200-patches'
MOUNTS = {
    'b': WG2 / 'toolchain/BC45',                             # BCC, TLINK 7.00, run-time libraries
    'p': WG2 / 'toolchain/PHAR312',                          # Phar Lap 286|DOS-Extender SDK
    's': WG2 / 'work/base200/src',                           # Worldgroup headers
    'l': WG2 / 'toolchain/WG20DLIB',                         # Worldgroup libraries
}

SOFTWARE = Path(os.environ.get('WORLDGROUP_ARCHIVES', os.path.join(os.environ.get('RETRO_WORKSPACE', '.'), 'software/MAJORBBS-WORLDGROUP')))
WG101_ZIP = SOFTWARE / '4 Source Code & Development/Worldgroup/Worldgroup 1.01 DOS Dev Kit.zip'
WG101_INNER, WG101_LIB = 'GALDSRC.ZIP', 'DLIB/LGCOMM.LIB'    # the DOS programs' library, and SRC/*.H

ARCHIVES = Path(os.environ.get('MAJORMUD_ARCHIVES', SOFTWARE / '2 Modules/Games/MajorMUD'))
NT_RAR, NT_CABINET = 'MajorMUD - WCCMMUD 1.11p-WG3NT NT.rar', 'WCCNT8PJ/WCCMMUD.Z'
NT_ICOMP = 'WCCNT8PJ/ICOMP.EXE'
DOS_ZIP, DOS_INNER = 'MajorMUD 1.11p DOS [WCCWG8PJ].zip', 'WCCMMUD.ZIP'

# The vendor linked WCCMMUTL.EXE (NT) with their own licensed copy of Phar Lap's GORUN286.EXE as its DOS stub.  Their
# installer WCCINST.EXE has the same stub; it is taken from there, out of the package of version 1.11o.
STUB_ZIP, STUB_CABINET, STUB_MEMBER, STUB_SIZE = 'MajorMUD - WCCMMUD 1.11o-WG3NT NT.zip', '_SETUP.LIB', 'wccinst.exe', 11113

# Reference name -> (size, SHA-256)
PINNED = {
    'nt/wccmmutl.exe': (106496, 'e509a3f73bd032e5bed8218f100ce0e664d5d22a6b0be30e0853a031788dc4b7'),
    'nt/dbcon.exe': (81920, '39b3506fce660aca657f45001ba39c6b6907de996fcb7eaaacf4c3db61e7a024'),
    'nt/wccmmpls.dll': (28672, 'bc15929af9f0b0693b123683b55f1752ae7f703d620cdcb79d9b2a185e408aa5'),
    'dos/WCCMMUTL.EXE': (110920, 'f40960d0581c5f4d29994b71bd694736ae03c2bfa7fcaa74382535eba19fea7e'),
    'dos/DBCON.EXE': (99578, '32446589a85d230dba704a940393665177e60e504f0fe20da9ab2f848d6d1fb5'),
    'dos/WCCMMPLS.DLL': (29333, 'c41035807b8b23b197006e85b5f602881a95528f5898a33267d2d793bf4f0a2e'),
    'nt/ICOMP.EXE': (119808, '1bccbd7cbfee153f598604d3365c53fb8bac8b05cbf466b2fe56e031b8631c48'),
}

# Clocks (UTC).  The link clock is in the PE header; LJNMMPLS.C uses __DATE__ and __TIME__.
CLOCK = {
    'pls-nt-compile': '2005-02-17 11:12:51', 'pls-nt-link': '2005-02-17 11:13:04', 'pls-dos': '2005-02-17 11:10:46',
    'dbcon-nt-link': '2004-06-28 08:45:36', 'utl-nt-link': '2005-12-30 14:20:34',
}

NT_CFLAGS = ('-tWM -3 -DGCWINNT -D_RTLDLL -d -K -c -k- -N- -a8 -Ob -Oe -Ot -Ol -Oc -Z -Om '
             '-w-sig -w-par -w-pro -w-sus').split()
DOS_CFLAGS = ('-2 -P-c -d -mh! -h -Tt -DTSC_C -DPHARLAP -K -c -Ob -Oe -Os -k- -Ol -Op -g0').split()
DOSL_CFLAGS = '-ml -P-c -d -DTSC_C -Tt -K -c -g0 -2'.split()
