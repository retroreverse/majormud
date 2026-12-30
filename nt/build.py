#!/usr/bin/env python3
"""Clean rebuild of MajorMUD 1.11p for Worldgroup 3 NT (WCCMMUD.DLL) from C, then compare.

    build.py          delete obj/, out/, ref/ and .wine/, extract the reference, compile, link, compare
    build.py --keep   keep obj/ and .wine/ (development): compile, link, compare
    build.py --link   link the objects of the last build again

BCC32 5.0 compiles SRC/, TLINK32 links with Borland's own start-up object and import libraries.  libfaketime
holds the clock of the Wine session at the original compile and link times.  The linked file is never modified.
"""
import os
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

import compare
from config import (BC5, BC5_INC, C0D32, CW32MTI, CFLAGS, COMPILE_CLOCK, FAKETIME_LIB, HERE, IMPORT_LIBS, INC, LFLAGS, LIB,
                    LINK_CLOCK, LINKED, OBJ, OUT, PREFIX, REF, SRC, UNITS)

ENV = dict(os.environ, WINEPREFIX=str(PREFIX), WINEDEBUG='-all', DISPLAY='', WAYLAND_DISPLAY='', TZ='UTC',
           WINEDLLOVERRIDES='winemenubuilder.exe=d')


def win(path):
    return 'Z:' + str(path).replace('/', '\\')


def run(args, env, timeout=900):
    return subprocess.run([str(a) for a in args], cwd=OBJ, env=env, encoding='latin-1', stdin=subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)


def stop_wine():
    """End the Wine session of this directory's prefix only."""
    assert ENV['WINEPREFIX'] == str(HERE / '.wine')
    run(['wineserver', '-k'], ENV, 60)


def at_time(clock):
    """Start a Wine session whose clock stands at the given time; returns its environment."""
    stop_wine()
    env = dict(ENV, LD_PRELOAD=str(FAKETIME_LIB), FAKETIME=clock, FAKETIME_DONT_FAKE_MONOTONIC='1')
    subprocess.Popen(['wineserver', '-p'], cwd=OBJ, env=env, start_new_session=True,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1)
    return env


def check_sources():
    for path in sorted(SRC.iterdir()):
        text = re.sub(r'/\*.*?\*/', ' ', path.read_text('latin-1'), flags=re.S)  # code only
        assert not re.search(r'\b_{0,2}(?:asm|emit)_{0,2}\b', text), (path, 'assembly')
        assert not re.search(r'(?:\\x[0-9A-Fa-f]{2}){3,}', text), (path, 'hex string')
        assert not re.search(r'(?:\b0[xX][0-9A-Fa-f]{1,2}\s*,\s*){3,}0[xX]', text), (path, 'hex bytes')
        found = re.search(r'\b(?:unk|bss|loc|sub|pad|unused)_[0-9A-Fa-fx]+\b', text)
        assert not found, (path, 'placeholder', found)
    print('sources: no assembly, raw byte runs or placeholder names')


def compile_unit(unit, env):
    result = run(['wine', BC5 / 'BIN/bcc32.exe', *CFLAGS, '-I' + ';'.join(map(win, (SRC, INC, BC5_INC))),
                  '-o' + win(OBJ / f'{unit}.OBJ'), win(SRC / f'{unit}.C')], env)
    (OBJ / f'{unit}.LOG').write_text(result.stdout)
    return unit, result


def compile_units():
    """LJNGAME.C holds __DATE__ and __TIME__, so it compiles alone at the original time; the rest run in parallel."""
    env = at_time(COMPILE_CLOCK)
    try:
        done = [compile_unit('LJNGAME', env)]
    finally:
        stop_wine()
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        done += pool.map(lambda u: compile_unit(u, ENV), [u for u in UNITS if u != 'LJNGAME'])
    for unit, result in done:
        if result.returncode or not (OBJ / f'{unit}.OBJ').exists():
            raise SystemExit(f'BCC32 {unit} failed:\n{result.stdout[-3000:]}')
    print('BCC32', len(done), 'units ok')


def link():
    for name in IMPORT_LIBS:
        result = run(['wine', BC5 / 'BIN/IMPLIB.EXE', win(OBJ / f'{name}.lib'), win(LIB / f'{name}.def')], ENV)
        if not (OBJ / f'{name}.lib').exists():
            raise SystemExit(f'IMPLIB {name} failed:\n{result.stdout}')
    objects = [C0D32] + [OBJ / f'{u}.OBJ' for u in UNITS]
    libraries = [CW32MTI, BC5 / 'LIB/import32.lib'] + [OBJ / f'{n}.lib' for n in IMPORT_LIBS]
    response = OBJ / 'LINK.RSP'
    response.write_text(' '.join(LFLAGS) + ' -L' + win(BC5 / 'LIB') + ' +\n' + ' +\n'.join(map(win, objects)) + '\n'
                        + win(LINKED) + '\n' + win(OBJ / 'WCCMMUD.MAP') + '\n' + ' +\n'.join(map(win, libraries))
                        + '\n' + win(SRC / 'WCCMMUD.DEF') + '\n')
    env = at_time(LINK_CLOCK)
    try:
        result = run(['wine', BC5 / 'BIN/tlink32.exe', '@' + win(response)], env)
    finally:
        stop_wine()
    (OBJ / 'LINK.LOG').write_text(result.stdout)
    if result.returncode or 'Error:' in result.stdout or not LINKED.exists():
        raise SystemExit(f'TLINK32 failed ({result.returncode}):\n{result.stdout[-3000:]}')
    print('TLINK32 ok, warnings:', result.stdout.count('Warning:'))


def main():
    keep, link_only = '--keep' in sys.argv, '--link' in sys.argv
    for path in (BC5, BC5_INC, C0D32, CW32MTI, FAKETIME_LIB):
        if not path.exists():
            raise SystemExit(f'missing input: {path} (see config.py)')
    if not (keep or link_only):
        OBJ.mkdir(exist_ok=True)
        if PREFIX.exists():
            stop_wine()
        for path in (OBJ, OUT, REF, PREFIX):
            shutil.rmtree(path, ignore_errors=True)
            assert not path.exists(), path
        check_sources()
    for path in (OBJ, OUT):
        path.mkdir(exist_ok=True)
    LINKED.unlink(missing_ok=True)
    compare.extract_reference()
    if not (PREFIX / 'system.reg').exists():
        run(['wineboot', '-u'], ENV)
    if not link_only:
        compile_units()
    link()
    return compare.main()


if __name__ == '__main__':
    raise SystemExit(main())
