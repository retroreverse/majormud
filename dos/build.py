#!/usr/bin/env python3
"""Headless byte-exact build of MajorMUD 1.11p DOS (WCCMMUD.DLL) from unified ../src/.

Uses Borland C++ 4.52 + Phar Lap 286 + Worldgroup 2.00 SDK under DOSBox Staging.
Verifies exact SHA-256 parity against the shipped 927,381-byte WCCMMUD.DLL.
"""
import hashlib, os, shutil, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parent / 'src'
WORK = HERE / 'obj'
DEDOS = Path(os.environ.get('RETRO_WORKSPACE', '.'))

MOUNTS = {
    'b': DEDOS / 'research/dos-ico/toolchain/BC45',
    'p': DEDOS / 'research/wg200-patches/toolchain/PHAR312/BC4/LIB',
    'q': DEDOS / 'research/wg200-patches/toolchain/PHAR312/INC',
    's': DEDOS / 'research/wg200-patches/work/base200/src',
    'w': DEDOS / 'research/wg200-patches/toolchain/WG20DLIB',
    'm': SRC,
}

UNITS = [
    'LJNUTIL', 'LJNGAME', 'LJNCMDS', 'LJNPARSE', 'LJNBKGND', 'LJNTABLE',
    'LJNMONST', 'LJNCOMBT', 'LJNBUFF', 'LJNGLOBL', 'LJNDISP', 'LJNABIL',
    'LJNSPELL', 'LJNUSE', 'LJNHELP', 'LJNACMB', 'LJNMAP', 'LJNMISC1',
    'LJNEVIL', 'LJNEXITS', 'LJNPEND', 'LJNCMDA', 'LJNRSTK', 'LJNMISC2',
    'LJNUPDT', 'LJNGANG', 'LJNACTS', 'LJNCMDB', 'LJNMULT', 'LJNTELL',
    'LJNMISC3', 'LJNGLOB2', 'LJNSUPP', 'LJNMISC4', 'LJNSPEC', 'LJNPERM',
    'LJNBULL', 'LJNPRMPT', 'LJNMISC5', 'LJNADDON', 'LJNFIND', 'LJNFORGT',
    'LJNLOG', 'LJNLOG2', 'LJNSPDAT', 'LJNROOMC', 'LJNTOP',
]

TARGET_SIZE = 927381
TARGET_SHA256 = 'e308533696e1e64cf52715921d94d4245f4708f56ea048e4f7c6ec9b564b725f'

CONF = (
    "[sdl]\noutput=surface\n[dosbox]\nmemsize=32\n"
    "[cpu]\ncore=normal\ncpu_cycles=max\n[mixer]\nnosound=true\n"
)

def put(path: Path, lines):
    path.write_bytes(('\r\n'.join(lines) + '\r\n').encode('ascii'))

def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    shutil.copy2(HERE / 'WCCMMUD.DEF', WORK / 'WCCMMUD.DEF')

    # Read MAKDLL.CFG from WG2 SDK, stripping DOS Ctrl-Z (0x1A) EOF, -n, -I, and -g1 (stop-on-1-warning)
    makdll = (MOUNTS['s'] / 'makdll.cfg').read_text('cp437', 'replace').replace('\x1a', ' ').split()
    opts = [o for o in makdll if not o.startswith(('-n', '-I', '-g'))]
    opts += ['-g255', '-Im:\\;s:\\;b:\\include;q:\\']
    put(WORK / 'TURBOC.CFG', opts)

    lnk = ['p:\\c0phdll +'] + [f'{u.lower()} +' for u in UNITS[:-1]] + [
        UNITS[-1].lower(),
        'wccmmud.dll',
        'wccmmud.map /m',
        'w:\\gsblimp p:\\phapi w:\\galimp w:\\gmeimp /Twd /s /n',
        'wccmmud.def',
    ]
    put(WORK / 'BUILD.LNK', lnk)

    bat = ['@echo off', 'set PATH=b:\\bin']
    for u in UNITS:
        bat.append(f'bcc m:\\{u}.C > {u}.LOG')
        bat.append('if errorlevel 1 goto fail')
    bat += [
        'tlink @BUILD.LNK > LINK.LOG',
        'if errorlevel 1 goto fail',
        'echo 0 > LINK.RC',
        'exit',
        ':fail',
        'echo 1 > LINK.RC',
        'exit',
    ]
    put(WORK / 'RUN.BAT', bat)

    conf = WORK / 'dosbox.conf'
    conf.write_text(CONF)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    env.pop('DISPLAY', None)
    env.pop('WAYLAND_DISPLAY', None)
    for kind in ('CONFIG', 'STATE', 'CACHE', 'DATA'):
        q = WORK / ('xdg-' + kind.lower())
        q.mkdir(exist_ok=True)
        env['XDG_' + kind + '_HOME'] = str(q)

    args = ['timeout', '900', 'dosbox-staging', '-conf', str(conf), '-noprimaryconf']
    for d, p in MOUNTS.items():
        args += ['-c', f'mount {d} {p}']
    args += ['-c', f'mount c {WORK}', '-c', 'c:', '-c', 'RUN.BAT', '-c', 'exit']
    with (WORK / 'dosbox.log').open('w') as f:
        rc = subprocess.run(args, env=env, stdout=f, stderr=subprocess.STDOUT).returncode

    bad = 0
    for u in UNITS:
        log = (WORK / f'{u}.LOG').read_text('cp437', 'replace') if (WORK / f'{u}.LOG').exists() else ''
        errs = [l for l in log.splitlines() if l.startswith(('Error', 'Fatal'))]
        has_obj = (WORK / f'{u}.OBJ').exists()
        if errs or not has_obj:
            bad += 1
            print(f'FAIL {u}: errs={len(errs)} obj={has_obj}')
            for e in errs[:8]:
                print('  ', e)
    print(f'Compiled {len(UNITS) - bad}/{len(UNITS)} units cleanly (dosbox rc={rc})')
    if bad:
        return 1

    dll = WORK / 'WCCMMUD.DLL'
    if not dll.exists():
        print('FAIL: WCCMMUD.DLL not produced')
        if (WORK / 'LINK.LOG').exists():
            print((WORK / 'LINK.LOG').read_text('cp437', 'replace'))
        return 1

    data = dll.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    print(f'target     {TARGET_SIZE} bytes  sha256 {TARGET_SHA256}')
    print(f'candidate  {len(data)} bytes  sha256 {sha}')
    print(f'identical: {len(data) == TARGET_SIZE and sha == TARGET_SHA256}')
    return 0 if (len(data) == TARGET_SIZE and sha == TARGET_SHA256) else 1

if __name__ == '__main__':
    sys.exit(main())
