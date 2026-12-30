#!/usr/bin/env python3
"""Clean rebuild of MajorMUD 1.11p's offline utilities and companion DLL, DOS and Windows NT.

    python3 -B build.py                  clean, extract the references, build everything, compare
    python3 -B build.py --skip-icomp     the same without ICOMP.EXE, for which there is no source here
    python3 -B build.py --keep           do not delete the Wine prefix and obj/ afterwards

Exit status: 0 every file is identical; 1 a build failed or a file differs; 2 all others are identical, but ICOMP.EXE
(InstallShield's compressor, not a MajorMUD program) is not built.
"""
import contextlib, hashlib, io, os, re, shutil, subprocess, sys, tempfile, time, zipfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tools'))
import unz3
from config import *
ENV = dict(os.environ, WINEPREFIX=str(PREFIX), WINEDEBUG='-all', DISPLAY='', WAYLAND_DISPLAY='', TZ='UTC',
           WINEDLLOVERRIDES='winemenubuilder.exe=d')


def dos(work, lines, clock=None, extra=None):
    """Run a batch file under a headless dosbox-staging with `work` as W: and SRC/ as C:; returns its log."""
    (work / 'RUN.BAT').write_text('\r\n'.join(['@echo off', r'set PATH=B:\BIN', *lines, 'echo ok > RUN.OK', ':end']) + '\r\n',
                                  newline='')
    (work / 'RUN.OK').unlink(missing_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    if clock: env.update(LD_PRELOAD=str(FAKETIME_LIB), FAKETIME=clock, FAKETIME_DONT_FAKE_MONOTONIC='1', TZ='UTC')
    args = ['timeout', '900', 'dosbox-staging', '--noprimaryconf', '--nolocalconf']
    for s in ('output=surface', 'nosound=true', 'cpu_cycles=max', 'memsize=32'): args += ['-set', s]
    for d, p in dict(MOUNTS, c=SRC, **(extra or {})).items(): args += ['-c', f'mount {d} {p} -ro']
    args += ['-c', f'mount w {work}', '-c', 'w:', '-c', 'call RUN.BAT', '-c', 'exit']
    with (work / 'dosbox.log').open('w') as f:
        rc = subprocess.run(args, env=env, stdout=f, stderr=subprocess.STDOUT).returncode
    return rc == 0 and (work / 'RUN.OK').exists()


def put(path, lines): path.write_text('\r\n'.join(lines) + '\r\n', newline='')


def win(path): return 'Z:' + str(path).replace('/', '\\')


def run(args, env=ENV, cwd=OBJ, timeout=300):
    """Run a program; its output goes through a file, because Wine's services would hold a pipe open."""
    with tempfile.TemporaryFile() as f:
        r = subprocess.run([str(a) for a in args], cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=f,
                           stderr=subprocess.STDOUT, timeout=timeout)
        f.seek(0); r.stdout = f.read().decode('latin-1')
    return r


def stop_wine():
    """End the Wine session of this directory's prefix only."""
    assert ENV['WINEPREFIX'] == str(HERE / '.wine')
    run(['wineserver', '-k'], cwd=HERE); run(['wineserver', '-w'], cwd=HERE)


@contextlib.contextmanager
def wine_session(clock=None):
    """A Wine session of its own, with the clock standing at the given time if there is one; yields its environment."""
    stop_wine()
    env = dict(ENV, LD_PRELOAD=str(FAKETIME_LIB), FAKETIME=clock, FAKETIME_DONT_FAKE_MONOTONIC='1') if clock else ENV
    subprocess.Popen(['wineserver', '-p'], cwd=HERE, env=env, start_new_session=True,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1)
    try: yield env
    finally: stop_wine()


def bcc32(work, source, env=ENV):
    out = work / (source.stem + '.OBJ'); out.unlink(missing_ok=True)
    include = [source.parent, SRC / 'INC', WG3 / 'wgsrc/wnt', WG3 / 'inc', BC5_INC, BC5_WIN]
    r = run(['wine', BC5 / 'BIN/bcc32.exe', *NT_CFLAGS, '-I' + ';'.join(map(win, include)), '-o' + win(out), win(source)], env, work)
    if r.returncode or not out.exists(): raise SystemExit(f'BCC32 {source} failed:\n{r.stdout[-3000:]}')
    return out


def implib(work, name):
    out = work / f'{name}.lib'
    r = run(['wine', BC5 / 'BIN/IMPLIB.EXE', win(out), win(SRC / f'LIB/{name}.def')], cwd=work)
    if not out.exists(): raise SystemExit(f'IMPLIB {name} failed:\n{r.stdout}')
    return out


def tlink32(work, target, objects, libraries, deffile, flags, env=ENV):
    target.unlink(missing_ok=True); response = work / (target.stem + '.RSP')
    response.write_text(' '.join(flags) + ' -L' + win(BC5 / 'LIB') + ' +\n' + ' +\n'.join(map(win, objects)) + '\n' + win(target)
                        + '\n' + win(work / (target.stem + '.MAP')) + '\n' + ' +\n'.join(map(win, libraries)) + '\n'
                        + (win(deffile) if deffile else '') + '\n')
    r = run(['wine', BC5 / 'BIN/tlink32.exe', '@' + win(response)], env, work)
    if r.returncode or 'Error:' in r.stdout or not target.exists(): raise SystemExit(f'TLINK32 {target.name} failed:\n{r.stdout[-3000:]}')


def check_logs(work, names):
    for n in names:
        t = (work / f'{n}.LOG').read_text('latin-1')
        if re.search(r'(?m)^(Error|Fatal)|errors? in Compile', t): raise SystemExit(f'{work.name}/{n} failed:\n{t[-3000:]}')


def zip_member(path, *names):
    data = path.read_bytes()
    for n in names:
        with zipfile.ZipFile(io.BytesIO(data)) as z: data = z.read(n)
    return data


def rar_member(path, name):
    r = subprocess.run(['7z', 'e', '-so', str(path), name], capture_output=True)
    if r.returncode or not r.stdout: raise SystemExit(f'cannot read {name} from {path}')
    return r.stdout


def extract_references():
    """Fresh references from the vendor's archives, which are only read; each must have its pinned hash."""
    (REF / 'nt').mkdir(parents=True); (REF / 'dos').mkdir()
    cabinet = rar_member(ARCHIVES / NT_RAR, NT_CABINET); inner = zip_member(ARCHIVES / DOS_ZIP, DOS_INNER)
    for name, (size, digest) in PINNED.items():
        kind, n = name.split('/')
        if n == 'ICOMP.EXE': data = rar_member(ARCHIVES / NT_RAR, NT_ICOMP)
        elif kind == 'nt': data = unz3.read(cabinet, n)
        else:
            with zipfile.ZipFile(io.BytesIO(inner)) as z: data = z.read(n)
        if (len(data), hashlib.sha256(data).hexdigest()) != (size, digest): raise SystemExit(f'reference {name}: not the pinned file')
        (REF / name).write_bytes(data)


def extract_inputs():
    """The Worldgroup 1.01 developer's kit (library and headers of the DOS programs) and the NT utility's DOS stub."""
    kit = zipfile.ZipFile(io.BytesIO(zip_member(WG101_ZIP, WG101_INNER))); (OBJ / 'wg101/SRC').mkdir(parents=True)
    (OBJ / 'wg101/LGCOMM.LIB').write_bytes(kit.read(WG101_LIB))
    for n in kit.namelist():
        if n.startswith('SRC/') and n.endswith('.H'): (OBJ / 'wg101' / n).write_bytes(kit.read(n))
    installer = unz3.read(zip_member(ARCHIVES / STUB_ZIP, STUB_CABINET), STUB_MEMBER)
    return installer[:STUB_SIZE]


def check_sources():
    """The sources must be plain C: no inline assembly, no emitted bytes."""
    for p in sorted(SRC.rglob('*')):
        if p.suffix not in ('.C', '.H'): continue
        t = re.sub(r'/\*.*?\*/', '', p.read_text('latin-1'), flags=re.S)
        if re.search(r'\b(asm|_asm|__asm|__emit__|__emit)\b|(?:0x[0-9A-Fa-f]{2}\s*,\s*){16}', t): raise SystemExit(f'{p}: assembly or raw bytes')


def dos_dll():
    """WCCMMPLS.DLL, 16-bit: Borland C++ 4.52, huge model, Phar Lap 286|DOS-Extender DLL."""
    w = OBJ / 'dos-pls'; w.mkdir()
    put(w / 'C.CFG', DOS_CFLAGS + [r'-IC:\PLS;C:\INC;S:\;B:\INCLUDE;P:\INC'])
    put(w / 'PLS.LNK', [r'P:\BC3\LIB\C0PHDLL LJNMMPLS LJNMISC2', 'WCCMMPLS', 'WCCMMPLS /m',
                        r'L:\GSBLIMP P:\BC3\LIB\PHAPI L:\GALIMP /Twd /s /n', 'PLS.DEF'])
    put(w / 'PLS.DEF', (SRC / 'PLS/WCCMMPLD.DEF').read_text().splitlines())
    if not dos(w, [r'BCC @C.CFG C:\PLS\LJNMMPLS.C > LJNMMPLS.LOG', r'BCC @C.CFG C:\COMMON\LJNMISC2.C > LJNMISC2.LOG',
                   'TLINK @PLS.LNK > LINK.LOG'], CLOCK['pls-dos']): raise SystemExit('dosbox failed (WCCMMPLS.DLL)')
    check_logs(w, ('LJNMMPLS', 'LJNMISC2', 'LINK'))
    shutil.copy(w / 'WCCMMPLS.DLL', OUT / 'dos/WCCMMPLS.DLL')


def dos_program(name, directory, units):
    """A real-mode program: Borland C++ 4.52, large model, library of the Worldgroup 1.01 developer's kit."""
    w = OBJ / f'dos-{name.lower()}'; w.mkdir()
    put(w / 'C.CFG', DOSL_CFLAGS + [rf'-IC:\{directory};C:\INC;K:\SRC;B:\INCLUDE'])
    put(w / 'L.LNK', [r'B:\LIB\C0L ' + ' '.join(units), name, f'{name} /m', r'K:\LGCOMM B:\LIB\CL /n'])
    lines = [rf"BCC @C.CFG C:\{'COMMON' if u == 'LJNMISC2' else directory}\{u}.C > {u}.LOG" for u in units]
    if not dos(w, lines + ['TLINK @L.LNK > LINK.LOG'], extra={'k': OBJ / 'wg101'}): raise SystemExit(f'dosbox failed ({name}.EXE)')
    check_logs(w, [*units, 'LINK'])
    shutil.copy(w / f'{name}.EXE', OUT / f'dos/{name}.EXE')


def nt_all(stub):
    """The three NT files: Borland C++ 5.0.  Everything that stores no time is compiled first, under the real clock."""
    w = OBJ / 'nt'; w.mkdir(); obj = {}
    runtime = [BC5_AUG / 'CW32MTI.LIB', BC5 / 'LIB/import32.lib']; program = [WG3_LIB / 'ntgcomm.lib', *runtime]
    with wine_session():
        server = [implib(w, n) for n in ('wgserver', 'galgsbl')]
        for u in ('COMMON/LJNMISC2', 'DBCON/DBCON', 'UTL/WCCMMUTL', 'UTL/LJNUTIL', 'UTL/LJNAEDIT'):
            obj[u.split('/')[1]] = bcc32(w, SRC / f'{u}.C')
    with wine_session(CLOCK['pls-nt-compile']) as env: obj['LJNMMPLS'] = bcc32(w, SRC / 'PLS/LJNMMPLS.C', env)
    (w / 'gorun286.exe').write_bytes(stub)
    shutil.copy(SRC / 'UTL/WCCMMUTL.DEF', w)
    exe = '-V3.10 -Tpe -ap -m -c'.split(); dll = '-V3.10 -Tpd -ap -m -c'.split()
    for clock, target, objects, libraries, deffile, flags in (
            ('pls-nt-link', 'wccmmpls.DLL', ['LJNMMPLS', 'LJNMISC2'], runtime + server, SRC / 'PLS/WCCMMPLS.DEF', dll),
            ('dbcon-nt-link', 'dbcon.exe', ['DBCON'], program, None, exe),
            ('utl-nt-link', 'wccmmutl.exe', ['WCCMMUTL', 'LJNUTIL', 'LJNMISC2', 'LJNAEDIT'], program, w / 'WCCMMUTL.DEF', exe)):
        with wine_session(CLOCK[clock]) as env:
            tlink32(w, w / target, [BC5_AUG / ('C0D32.OBJ' if flags is dll else 'C0X32.OBJ'), *(obj[o] for o in objects)],
                    libraries, deffile, flags, env)
        shutil.copy(w / target, OUT / 'nt' / target.lower())


def compare(skip_icomp=False):
    """Compare out/ with ref/ (cmp -s); returns the exit status."""
    status = 0
    for name, (size, digest) in PINNED.items():
        if name.endswith('ICOMP.EXE'):
            if not skip_icomp: print(f'{name:18} NOT BUILT (no source, see HANDOFF.md)'); status = status or 2
            continue
        built = OUT / name
        same = built.exists() and subprocess.run(['cmp', '-s', built, REF / name]).returncode == 0
        got = hashlib.sha256(built.read_bytes()).hexdigest() if built.exists() else '-'
        print(f'{name:18} {built.stat().st_size if built.exists() else 0:7} {got}  cmp -s: {"0  IDENTICAL" if same and got == digest else "1  DIFFERENT"}')
        if not same or got != digest: status = 1
    return status


def main():
    options = set(sys.argv[1:])
    if options - {'--skip-icomp', '--keep'}: raise SystemExit(__doc__)
    if PREFIX.exists(): stop_wine()
    for d in (OBJ, OUT, REF, PREFIX): shutil.rmtree(d, ignore_errors=True)
    OBJ.mkdir(); (OUT / 'nt').mkdir(parents=True); (OUT / 'dos').mkdir()
    check_sources(); extract_references(); stub = extract_inputs()
    print('DOS: WCCMMPLS.DLL', flush=True); dos_dll()
    print('DOS: DBCON.EXE', flush=True); dos_program('DBCON', 'DBCON', ['DBCON'])
    print('DOS: WCCMMUTL.EXE', flush=True); dos_program('WCCMMUTL', 'UTL', ['WCCMMUTL', 'LJNMISC2', 'LJNUTIL', 'LJNAEDIT'])
    print('NT: wccmmpls.dll, dbcon.exe, wccmmutl.exe', flush=True)
    try: nt_all(stub)
    finally: stop_wine()
    status = compare('--skip-icomp' in options)
    if '--keep' not in options:
        for d in (OBJ, PREFIX): shutil.rmtree(d, ignore_errors=True)
    return status


if __name__ == '__main__': sys.exit(main())
