"""Reader for Borland C++ 5.0 32-bit object files (OMF)."""
import struct
class Obj:
    def __init__(s, path):
        d = open(path, 'rb').read(); s.names = ['']; s.segs = [None]; s.ext = [None]; s.pub = {}; s.data = {}; s.fix = {}; s.groups = [None]; s.common = {}
        p = 0; last = None; s.theads = {}
        while p < len(d):
            t, n = d[p], struct.unpack_from('<H', d, p + 1)[0]; r = d[p + 3:p + 3 + n - 1]; p += 3 + n
            big = t & 1; w = t & 0xFE
            if w == 0x96:
                q = 0
                while q < len(r): s.names.append(r[q + 1:q + 1 + r[q]].decode('latin-1')); q += 1 + r[q]
            elif w == 0x98:
                a = r[0]; q = 1 + (3 if a >> 5 == 0 else 0)
                L = struct.unpack_from('<I' if big else '<H', r, q)[0]; q += 4 if big else 2
                ni, q = idx(r, q); s.segs.append((s.names[ni], L)); s.data[len(s.segs) - 1] = bytearray(L); s.fix[len(s.segs) - 1] = {}
            elif w == 0x9A: s.groups.append(s.names[idx(r, 0)[0]])
            elif w in (0x8C, 0xB4):
                q = 0
                while q < len(r): L = r[q]; s.ext.append(r[q + 1:q + 1 + L].decode('latin-1')); q += 1 + L; _, q = idx(r, q)
            elif w == 0xB0:
                q = 0
                while q < len(r):
                    L = r[q]; nm = r[q + 1:q + 1 + L].decode('latin-1'); s.ext.append(nm); q += 1 + L; _, q = idx(r, q); k = r[q]; q += 1
                    a, q = clen(r, q)
                    if k == 0x61: b, q = clen(r, q); a *= b
                    s.common[nm] = a
            elif w in (0x90, 0xB6):
                g, q = idx(r, 0); sg, q = idx(r, q)
                if sg == 0: q += 2
                while q < len(r):
                    L = r[q]; nm = r[q + 1:q + 1 + L].decode('latin-1'); q += 1 + L
                    o = struct.unpack_from('<I' if big else '<H', r, q)[0]; q += 4 if big else 2; _, q = idx(r, q); s.pub[nm] = (sg, o)
            elif w == 0xA0:
                sg, q = idx(r, 0); o = struct.unpack_from('<I' if big else '<H', r, q)[0]; q += 4 if big else 2
                s.data[sg][o:o + len(r) - q] = r[q:]; last = (sg, o)
            elif w == 0xA2:
                sg, q = idx(r, 0); o = struct.unpack_from('<I' if big else '<H', r, q)[0]; q += 4 if big else 2
                b = b''
                while q < len(r): c, q = s.lid(r, q, big); b += c
                s.data[sg][o:o + len(b)] = b; last = (sg, o)
            elif w == 0x9C: s.fixups(r, big, last)
    def lid(s, r, q, big):
        n = struct.unpack_from('<I' if big else '<H', r, q)[0]; q += 4 if big else 2
        k = struct.unpack_from('<H', r, q)[0]; q += 2
        if k == 0: L = r[q]; return r[q + 1:q + 1 + L] * n, q + 1 + L
        b = b''
        for _ in range(k): c, q = s.lid(r, q, big); b += c
        return b * n, q
    def fixups(s, r, big, last):
        q = 0
        while q < len(r):
            b = r[q]
            if not b & 0x80:
                q += 1; m = b >> 2 & 7; v = None
                if m < 3 or not b & 0x40: v, q = idx(r, q)
                s.theads[(b >> 6 & 1, b & 3)] = (m, v); continue
            o = (b & 3) << 8 | r[q + 1]; loc = b >> 2 & 15; selfrel = not b & 0x40; f = r[q + 2]; q += 3
            if not f & 0x80:
                if (f >> 4 & 7) < 3: _, q = idx(r, q)
            if f & 8: tm, tv = s.theads[(0, f & 3)]; tm &= 3
            else: tm = f & 3; tv, q = idx(r, q)
            disp = 0
            if not f & 4: disp = struct.unpack_from('<I' if big else '<H', r, q)[0]; q += 4 if big else 2
            sg, base = last; s.fix[sg][base + o] = (loc, selfrel, tm, tv, disp)
    def target(s, sg, o):
        """(symbol or segment name, addend, self-relative) of the 32-bit fixup at offset o"""
        loc, rel, tm, tv, disp = s.fix[sg][o]
        add = struct.unpack_from('<i', s.data[sg], o)[0] + disp
        return (s.ext[tv] if tm == 2 else ('SEG', s.segs[tv][0]) if tm == 0 else ('GRP', tv)), add, rel
def idx(r, q):
    if r[q] & 0x80: return (r[q] & 0x7F) << 8 | r[q + 1], q + 2
    return r[q], q + 1
def clen(r, q):
    c = r[q]
    if c <= 0x80: return c, q + 1
    n = {0x81: 2, 0x84: 3, 0x88: 4}[c]; return int.from_bytes(r[q + 1:q + 1 + n], 'little'), q + 1 + n
if __name__ == '__main__':
    import sys
    o = Obj(sys.argv[1]); print(o.segs, len(o.ext), len(o.pub)); print(sorted((v, k) for k, v in o.pub.items())[:12])
