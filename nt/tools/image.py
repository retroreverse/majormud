"""Read-only view of the reference DLL: sections, relocations, exports, imports, disassembly with names."""
import bisect, re, struct
from pathlib import Path
import capstone
HERE = Path(__file__).resolve().parent.parent
class Image:
    def __init__(s, path):
        d = s.d = Path(path).read_bytes(); u = s.u32f; pe = u(60); opt = pe + 24; n = struct.unpack_from('<H', d, pe + 6)[0]
        so = opt + struct.unpack_from('<H', d, pe + 20)[0]; s.base = u(opt + 28); s.sec = {}
        for i in range(n):
            o = so + 40 * i; vs, va, rs, ro = struct.unpack_from('<4I', d, o + 8); s.sec[d[o:o + 8].rstrip(b'\0').decode()] = (s.base + va, vs, rs, ro)
        s.code, s.cvs, s.crs, s.cro = s.sec['CODE']; s.data, s.dvs, s.drs, s.dro = s.sec['DATA']
        dirs = [struct.unpack_from('<II', d, opt + 96 + 8 * i) for i in range(6)]
        s.rel = set(); p, e = s.off(s.base + dirs[5][0]), dirs[5][1]; e += p
        while p < e:
            pg, sz = struct.unpack_from('<II', d, p)
            if not sz: break
            for q in range(p + 8, p + sz, 2):
                w = struct.unpack_from('<H', d, q)[0]
                if w >> 12 == 3: s.rel.add(s.base + pg + (w & 0xFFF))
            p += sz
        s.imp = {}; p = s.off(s.base + dirs[1][0])
        while u(p + 12):
            q = s.off(s.base + (u(p) or u(p + 16))); a = s.base + u(p + 16)
            while u(q): s.imp[a] = s.cs(s.off(s.base + u(q)) + 2).decode(); q += 4; a += 4
            p += 20
        p = s.off(s.base + dirs[0][0]); nf, nn = u(p + 20), u(p + 24); s.exp = {}
        f, m, o = (s.off(s.base + u(p + k)) for k in (28, 32, 36)); s.ords = {}
        for i in range(nn):
            k = struct.unpack_from('<H', d, o + 2 * i)[0]; nm = s.cs(s.off(s.base + u(m + 4 * i))).decode(); s.exp[nm] = s.base + u(f + 4 * k); s.ords[nm] = k
        s.thunk = {}
        for a in range(s.code, s.code + s.crs - 5):
            if s.d[s.o(a):s.o(a) + 2] == b'\xff\x25' and a + 2 in s.rel and s.u32(a + 2) in s.imp: s.thunk[a] = s.imp[s.u32(a + 2)]
        s.cend = min(a for a in s.thunk if a > s.code + 0x70000)
        s.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); s._rows = None
    def u32f(s, o): return struct.unpack_from('<I', s.d, o)[0]
    def off(s, a):
        for va, vs, rs, ro in s.sec.values():
            if va <= a < va + max(vs, rs): return a - va + ro
    o = off
    def u32(s, a): return s.u32f(s.off(a))
    def cs(s, o): return s.d[o:s.d.index(b'\0', o)]
    def rd(s, a, n):
        o = s.off(a); return s.d[o:o + n]
def decode(md, code, addr, isreloc, tables=()):
    """[(addr, size, text)]; relocated dwords at an instruction start, and case-value tables, are data"""
    out = []; p = 0; n = len(code); tables = set(tables); tab = set()
    while p < n:
        a = addr + p
        if isreloc(a): out.append((a, 4, 'dd')); p += 4; continue
        if a in tab:                                            # case values up to the jump table
            q = p
            while q < n and not isreloc(addr + q): q += 1
            for k in range(p, q): out.append((addr + k, 1, 'db %02x' % code[k]))
            p = q; continue
        i = next(md.disasm(code[p:p + 16], a, 1), None)
        if i is None: out.append((a, 1, 'db %02x' % code[p])); p += 1; continue
        out.append((a, i.size, (i.mnemonic + ' ' + i.op_str).strip())); p += i.size
        for k in range(1, i.size - 3):
            if isreloc(a + k):
                v = struct.unpack_from('<I', code, p - i.size + k)[0]
                if addr <= v < addr + n and i.mnemonic in ('mov', 'cmp', 'lea'): tab.add(v)
    return out
