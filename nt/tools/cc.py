"""Development aid: compile units into obj/ with the project's flags.   python3 tools/cc.py [-j N] [UNIT ...] [-- extra flags]"""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
HERE = Path(__file__).resolve().parent.parent
DEDOS = Path(os.environ.get('RETRO_WORKSPACE', '.'))
BC = DEDOS / 'research/nt-gsbl/toolchain/BC50'
BCINC = DEDOS / 'research/dos-ico/toolchain/BC50/INCLUDE'
FLAGS = '-c -w-par -w-sig -w-pro -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Ob -Oe -Ot -Ol -Oc -Z -Om'.split()
UNITS = ('LJNUTIL LJNGAME LJNCMDS LJNPARSE LJNBKGND LJNTABLE LJNMONST LJNCOMBT LJNBUFF LJNGLOBL LJNDISP LJNABIL LJNSPELL '
         'LJNUSE LJNHELP LJNABTXT LJNACMB LJNMAP LJNMISC1 LJNEVIL LJNEXITS LJNPEND LJNCMDA LJNRSTK LJNMISC2 LJNUPDT LJNGANG LJNACTS '
         'LJNCMDB LJNMULT LJNTELL LJNMISC3 LJNGLOB2 LJNSUPP LJNMISC4 LJNSPEC LJNPERM LJNBULL LJNPRMPT LJNMISC5 LJNADDON '
         'LJNFIND LJNFORGT LJNLOG LJNLOG2 LJNSPDAT LJNROOMC LJNTOP').split()
ENV = dict(os.environ, DISPLAY='', WAYLAND_DISPLAY='', WINEDEBUG='-all', WINEPREFIX=str(HERE / '.wine'), TZ='UTC',
           WINEDLLOVERRIDES='winemenubuilder.exe=d')
def win(p): return 'Z:' + str(p).replace('/', '\\')
def cc(unit, extra=(), out=None, src=None):
    out = out or HERE / 'obj' / f'{unit}.OBJ'; out.unlink(missing_ok=True)
    r = subprocess.run(['wine', str(BC / 'BIN/bcc32.exe'), *FLAGS, *extra, '-I' + ';'.join(win(p) for p in (HERE.parent / 'src', HERE / 'vendor/inc', BCINC)),
                        '-o' + win(out), win(src or HERE.parent / 'src' / f'{unit}.C')], env=ENV, stdin=subprocess.DEVNULL, capture_output=True, timeout=900, cwd=HERE / 'obj')
    text = r.stdout.decode('latin-1').replace(win(HERE), '')
    return unit, out.exists(), [l.strip() for l in text.splitlines() if re.match(r'\s*(Error|Fatal|Warning)', l)] or ([] if out.exists() else [text[-500:]])
def main():
    a = sys.argv[1:]; extra = []; dev = '--dev' in a                    # --dev: every function public, into obj/dev
    if dev: a.remove('--dev'); (HERE / 'obj/dev').mkdir(exist_ok=True)
    if '--' in a: i = a.index('--'); a, extra = a[:i], a[i + 1:]
    units = a or UNITS
    with ThreadPoolExecutor(12) as ex:
        for u, ok, msg in ex.map(lambda u: cc(u, [*extra, *(['-DSTATIC='] if dev else [])], HERE / 'obj/dev' / f'{u}.OBJ' if dev else None), units):
            err = [m for m in msg if not m.startswith('Warning')]
            print(u, 'ok' if ok else 'FAIL', len(msg) - len(err), 'warnings')
            for m in (msg if len(units) < 4 else err)[:int(os.environ.get("N","12"))]: print('    ', m[:200])
if __name__ == '__main__': main()
