#!/usr/bin/env python3
"""Compare out/wccmmud.DLL with the reference DLL: PE header, sections, relocations, imports, exports, cmp."""
import hashlib
import importlib.util
import struct
import subprocess
import sys

from config import ARCHIVE, CABINET, HERE, LINKED, MEMBER, REF, REFERENCE, TARGET_SHA256


def extract_reference():
    """RAR, then InstallShield 3 .Z, into ref/; the archive itself is only read."""
    if not REFERENCE.exists():
        spec = importlib.util.spec_from_file_location('unz3', HERE / 'tools/unz3.py')
        unz3 = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(unz3)
        cabinet = subprocess.run(['7z', 'e', '-so', str(ARCHIVE), CABINET], stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL, check=True).stdout
        REF.mkdir(exist_ok=True)
        REFERENCE.write_bytes(unz3.read(cabinet, MEMBER))
    assert hashlib.sha256(REFERENCE.read_bytes()).hexdigest() == TARGET_SHA256, 'unexpected reference DLL'


class PE:
    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from('<I', data, 0x3c)[0]
        count, opt = struct.unpack_from('<H12xH', data, pe + 6)
        self.sections = []
        for i in range(count):
            name, vsize, va, size, raw = struct.unpack_from('<8s4I', data, pe + 24 + opt + 40 * i)
            self.sections.append((name.rstrip(b'\0').decode(), va, vsize, raw, size))
        self.dirs = [struct.unpack_from('<II', data, pe + 24 + 96 + 8 * i) for i in range(16)]
        self.header = data[:min(s[3] for s in self.sections)]

    def at(self, rva):
        for _, va, vsize, raw, size in self.sections:
            if va <= rva < va + max(vsize, size):
                return raw + rva - va
        raise ValueError(hex(rva))

    def u32(self, rva):
        return struct.unpack_from('<I', self.data, self.at(rva))[0]

    def text(self, rva):
        k = self.at(rva)
        return self.data[k:self.data.index(b'\0', k)].decode('latin-1')

    def relocs(self):
        rva, size = self.dirs[5]
        out, k = set(), 0
        while k < size:
            page, length = self.u32(rva + k), self.u32(rva + k + 4)
            if not length:
                break
            for j in range(8, length, 2):
                e = struct.unpack_from('<H', self.data, self.at(rva + k + j))[0]
                if e >> 12:
                    out.add(page + (e & 0xfff))
            k += length
        return out

    def imports(self):
        out, k = [], self.dirs[1][0]
        while self.u32(k + 12):
            dll, thunk = self.text(self.u32(k + 12)), self.u32(k) or self.u32(k + 16)
            while self.u32(thunk):
                v = self.u32(thunk)
                out.append((dll, v & 0xffff if v >> 31 else self.text(v + 2)))
                thunk += 4
            k += 20
        return out

    def exports(self):
        k = self.dirs[0][0]
        base, _, names, funcs, namep, ords = (self.u32(k + 16 + 4 * i) for i in range(6))
        return {self.text(self.u32(namep + 4 * i)):
                (base + struct.unpack_from('<H', self.data, self.at(ords + 2 * i))[0],
                 self.u32(funcs + 4 * struct.unpack_from('<H', self.data, self.at(ords + 2 * i))[0]))
                for i in range(names)}


def main():
    extract_reference()
    a, b = PE(REFERENCE.read_bytes()), PE(LINKED.read_bytes())
    for label, x in (('reference', a), ('built', b)):
        print(f'{label:9} {len(x.data)} bytes  sha256 {hashlib.sha256(x.data).hexdigest()}')
    print(f'  {"PE header":10} {len(a.header):7} bytes  {sum(x != y for x, y in zip(a.header, b.header))} differ')
    for s, t in zip(a.sections, b.sections):
        x, y = a.data[s[3]:s[3] + s[4]], b.data[t[3]:t[3] + t[4]]
        print(f'  {s[0]:10} {s[4]:7} bytes, built {t[4]:7}, at {s[1]:#x}/{t[1]:#x}  '
              f'{sum(p != q for p, q in zip(x, y)) + abs(len(x) - len(y))} differ')
    ra, rb = a.relocs(), b.relocs()
    print(f'  relocations: {len(ra)} reference, {len(rb)} built, {len(ra & rb)} at the same place')
    ia, ib = a.imports(), b.imports()
    print(f'  imports: {len(ia)} reference, {len(ib)} built,', 'same order' if ia == ib else 'missing '
          f'{sorted(set(ia) - set(ib))[:9]} extra {sorted(set(ib) - set(ia))[:9]}')
    ea, eb = a.exports(), b.exports()
    print(f'  exports: {len(ea)} reference, {len(eb)} built; missing {sorted(set(ea) - set(eb))[:9]} '
          f'extra {sorted(set(eb) - set(ea))[:9]}; same number {sum(ea[n][0] == eb.get(n, (0,))[0] for n in ea)}, '
          f'same address {sum(ea[n][1] == eb.get(n, (0, 0))[1] for n in ea)}')
    status = subprocess.run(['cmp', '-s', str(REFERENCE), str(LINKED)]).returncode
    print('cmp -s exit', status)
    return status


if __name__ == '__main__':
    sys.exit(main())
