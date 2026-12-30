"""Paths, flags and pinned hashes shared by build.py and compare.py."""
import os
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC, OBJ, OUT, REF = HERE.parent / 'src', HERE / 'obj', HERE / 'out', HERE / 'ref'
PREFIX = HERE / '.wine'
INC, LIB = HERE / 'vendor/inc', HERE / 'vendor/lib'
DEDOS = Path(os.environ.get('DEDOS', Path.home().joinpath('agent/dedos')))

# Read-only inputs (override with the environment variables of the same name).
BC5 = Path(os.environ.get('BC50', DEDOS / 'research/nt-gsbl/toolchain/BC50'))
# The start-up object and run-time library are those of August 1996 (their start-up code differs from February's).
BC5_AUG = Path(os.environ.get('BC50_AUG', DEDOS / 'research/nt-gsbl/toolchain/BC5'))
C0D32, CW32MTI = BC5_AUG / 'LIB/C0D32.OBJ', BC5_AUG / 'LIB/CW32MTI.LIB'
BC5_INC = Path(os.environ.get('BC50_INC', DEDOS / 'research/dos-ico/toolchain/BC50/INCLUDE'))
FAKETIME_LIB = Path(os.environ.get(
    'FAKETIME_LIB', DEDOS / 'research/elwynor-rebuilds/ezedmpst/classic/EZEDMPST/libfaketime.so.1'))
ARCHIVE = Path(os.environ.get(
    'MAJORMUD_RAR', '/home/retroreverse/Claude/ibw/bbs/software/MAJORBBS-WORLDGROUP/2 Modules/Games/MajorMUD/'
    'MajorMUD - WCCMMUD 1.11p-WG3NT NT.rar'))
CABINET, MEMBER = 'WCCNT8PJ/WCCMMUD.Z', 'wccmmud.dll'       # InstallShield 3 archive inside the RAR
REFERENCE = REF / MEMBER
TARGET_SHA256 = '5a99e7c34cf9cf58dc6e97fc3ef28f1bd83f9bcec15ca59ad08826d2f21d2077'

# Link order, as the function and data addresses of the reference show it.
UNITS = ('LJNGAME LJNPARSE LJNCMDS LJNUTIL LJNBKGND LJNTABLE LJNMONST LJNCOMBT LJNBUFF LJNGLOBL LJNDISP LJNABIL '
         'LJNSPELL LJNUSE LJNHELP LJNABTXT LJNACMB LJNMAP LJNEVIL LJNMISC1 LJNEXITS LJNGANG LJNPEND LJNCMDA LJNRSTK LJNUPDT '
         'LJNACTS LJNCMDB LJNMULT LJNFIND LJNTELL LJNMISC3 LJNGLOB2 LJNSUPP LJNMISC4 LJNMISC5 LJNSPEC LJNPERM LJNBULL '
         'LJNPRMPT LJNADDON LJNMISC2 LJNROOMC LJNFORGT LJNLOG LJNLOG2 LJNSPDAT LJNTOP').split()
CFLAGS = '-c -w-par -w-sig -w-pro -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Ob -Oe -Ot -Ol -Oc -Z -Om'.split()
LFLAGS = '-V3.10 -Tpd -ap -m -c'.split()
IMPORT_LIBS = ('wgserver', 'galgsbl', 'galme')             # made by IMPLIB from vendor/lib/*.def

LINKED = OUT / 'wccmmud.DLL'                                # the internal name follows the output name
COMPILE_CLOCK = '2005-12-30 14:20:26'                       # __DATE__ and __TIME__ in LJNGAME.C
LINK_CLOCK = '2006-01-09 12:05:32'                          # TLINK32 stores it packed as DOS time and date
