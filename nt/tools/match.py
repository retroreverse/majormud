"""Development aid: compare the compiled objects (obj/dev, built by cc.py --dev) with the reference DLL.

    match.py                 per unit: functions that match, and those that do not
    match.py NAME ...        differing instructions of these functions;  NAME+ shows everything
    match.py UNIT            the functions of one unit
Functions of the activation check are masked: only instruction shapes are shown, no constants or texts."""
import bisect, collections, difflib, pickle, re, struct, sys
import capstone
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from image import Image, decode, HERE
from omf import Obj
ORDER = ('LJNGAME LJNPARSE LJNCMDS LJNUTIL LJNBKGND LJNTABLE LJNMONST LJNCOMBT LJNBUFF LJNGLOBL LJNDISP LJNABIL LJNSPELL LJNUSE '
         'LJNHELP LJNABTXT LJNACMB LJNMAP LJNEVIL LJNMISC1 LJNEXITS LJNGANG LJNPEND LJNCMDA LJNRSTK LJNUPDT LJNACTS LJNCMDB LJNMULT LJNFIND '
         'LJNTELL LJNMISC3 LJNGLOB2 LJNSUPP LJNMISC4 LJNMISC5 LJNSPEC LJNPERM LJNBULL LJNPRMPT LJNADDON LJNMISC2 LJNROOMC LJNFORGT LJNLOG LJNLOG2 '
         'LJNSPDAT LJNTOP').split()
HIDDEN = {'init__wccmmud', 'is_bturno_listed', 'is_bturno_listed_lead0', 'check_activation_code', 'make_activation_code', 'make_tcpip_code',
          'make_addon_code', 'is_addon_activated', 'user_ip_is_authorized'}
class Fn: pass
def ours(unit): return ours_from(unit, HERE / 'obj/dev' / f'{unit}.OBJ')
def ours_from(unit, p):
    if not p.exists(): return []
    o = Obj(p); sg = next(i for i, x in enumerate(o.segs) if x and x[0] == '_TEXT'); L = o.segs[sg][1]
    pub = sorted((off, n) for n, (s, off) in o.pub.items() if s == sg); out = []
    for i, (off, n) in enumerate(pub):
        f = Fn(); f.unit, f.name, f.off, f.obj, f.sg = unit, n[1:], off, o, sg; f.end = pub[i + 1][0] if i + 1 < len(pub) else L
        f.code = bytes(o.data[sg][off:f.end]); f.fix = {k - off: v for k, v in o.fix[sg].items() if off <= k < f.end}; f.len = f.end - off; out.append(f)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); at = {f.off: f for f in out}
    for f in out:                                               # calls inside the file have no fixup
        f.calls = {}
        for a, sz, x in decode2(md, f):
            if x.startswith('call ') and sz == 5 and a + 1 not in f.fix: f.calls[a + 1] = at.get(f.off + a + 5 + struct.unpack_from('<i', f.code, a + 1)[0])
        f.mask = mask(mask(f.code, f.fix), f.calls)
    return out
def mask(b, fix):
    b = bytearray(b)
    for k in fix: b[k:k + 4] = b'\0\0\0\0'
    return bytes(b)
class Target:
    def __init__(s, im):
        s.im = im; s.exp = {n[1:]: a for n, a in im.exp.items() if a < im.cend}; code = im.rd(im.code, im.cend - im.code); s.bytes = code
        c = HERE / 'obj/target.pkl'
        if c.exists(): s.calls = pickle.loads(c.read_bytes())
        else:
            s.calls = set(s.exp.values()); k = sorted(s.calls) + [im.cend]
            for a, b in zip(k, k[1:]):
                for ad, sz, t in decode(im.md, im.rd(a, b - a), a, im.rel.__contains__):
                    m = re.match(r'call 0x([0-9a-f]+)$', t)
                    if m and im.code <= int(m[1], 16) < im.cend: s.calls.add(int(m[1], 16))
            for r in im.rel:
                if im.data <= r and im.code <= im.u32(r) < im.cend: s.calls.add(im.u32(r))
            k = sorted(s.calls) + [im.cend]                     # and what follows a "ret" that no jump passes
            for a, b in zip(k, k[1:]):
                far = a
                for ad, sz, x in decode(im.md, im.rd(a, b - a), a, im.rel.__contains__):
                    m = re.match(r'(?:j\w+|loop\w*) 0x([0-9a-f]+)$', x)
                    if x == 'dd' and ad in im.rel: far = max(far, im.u32(ad))
                    if m: far = max(far, int(m[1], 16))
                    for q in range(ad + 1, ad + sz - 3):
                        if q in im.rel and a < im.u32(q) < b: far = max(far, im.u32(q))
                    if x.startswith('ret') and far < ad + sz < b: s.calls.add(ad + sz)
            c.write_bytes(pickle.dumps(s.calls))
        s.starts = sorted(s.calls); s.rels = sorted(im.rel)
    def fix(s, a, n):
        """dwords that name an address: relocations, and calls out of the function are found by the caller"""
        i = bisect.bisect_left(s.rels, a); out = []
        while i < len(s.rels) and s.rels[i] < a + n: out.append(s.rels[i] - a); i += 1
        return out
def equal(f, t, a):
    """same bytes but for the fixups, and fixups at the same places"""
    b = t.im.rd(a, f.len)
    if len(b) != f.len or mask(mask(b, f.fix), f.calls) != f.mask: return False
    for k, g in f.calls.items():
        v = a + k + 4 + struct.unpack_from('<i', b, k)[0]
        if g is None or (g.name in t.exp and t.exp[g.name] != v) or v not in t.calls: return False
    absf = [k for k, v in f.fix.items() if not v[1]]
    return sorted(absf) == t.fix(a, f.len)
def hist(code): return collections.Counter(code)
def place(fns, t):
    """pair our functions, in link order, with addresses of the original"""
    known = {}
    for f in fns:
        if f.name in t.exp: known[f.name] = t.exp[f.name]
    i = 0; pos = t.im.code
    while i < len(fns):
        if fns[i].name in known: fns[i].at = known[fns[i].name]; pos = fns[i].at + fns[i].len; i += 1; continue
        j = i
        while j < len(fns) and fns[j].name not in known: j += 1
        lo = fns[i - 1].at + 1 if i else t.im.code; hi = known[fns[j].name] if j < len(fns) else t.im.cend
        gap = fns[i:j]; c = [a for a in t.starts if lo <= a < hi]
        # chain of exact matches first: a function starts where the one before ends
        if i and equal(fns[i - 1], t, fns[i - 1].at): c = sorted(set(c) | {fns[i - 1].at + fns[i - 1].len})
        for f in gap: # exact places anywhere in the gap
            f.at = None
        n, m = len(gap), len(c); ends = c[1:] + [hi]; H = [hist(mask(t.im.rd(a, e - a), t.fix(a, e - a))) for a, e in zip(c, ends)]; G = [hist(g.mask) for g in gap]
        def sim(x, y):
            if c[y] + gap[x].len <= hi + 0 and equal(gap[x], t, c[y]): return 3
            A, B = G[x], H[y]; inter = sum((A & B).values()); return 2 * inter / max(1, sum(A.values()) + sum(B.values())) - .45
        best = [[0] * (m + 1) for _ in range(n + 1)]; ch = {}
        for x in range(n - 1, -1, -1):
            for y in range(m - 1, -1, -1):
                q = sim(x, y); r = max((best[x + 1][y + 1] + q, 2), (best[x + 1][y], 1), (best[x][y + 1], 0)); best[x][y], ch[x, y] = r
        x = y = 0
        while x < n and y < m:
            k = ch[x, y]
            if k == 2: gap[x].at = c[y]; x += 1; y += 1
            elif k == 1: x += 1
            else: y += 1
        i = j
    F = fns                                                     # functions nobody calls: next to a neighbour whose bounds are known
    for x in range(1, len(F)):
        if F[x].at is None and F[x - 1].at and equal(F[x - 1], t, F[x - 1].at): F[x].at = F[x - 1].at + F[x - 1].len
    for x in range(len(F) - 2, -1, -1):
        if F[x].at is None and F[x + 1].at and equal(F[x], t, F[x + 1].at - F[x].len): F[x].at = F[x + 1].at - F[x].len
    placed = sorted(f.at for f in fns if f.at); pset = sorted(set(placed) | t.calls)
    for f in fns:
        f.tend = None
        if f.at: k = bisect.bisect_right(pset, f.at); f.tend = pset[k] if k < len(pset) else t.im.cend; f.ok = equal(f, t, f.at)
        else: f.ok = False
    for f in fns:
        if f.ok: f.tend = f.at + f.len
def symbols(fns, t):
    """votes: what address each of our symbols has in the original"""
    V = collections.defaultdict(collections.Counter)
    for f in fns:
        if not f.ok: continue
        b = t.im.rd(f.at, f.len)
        for k in f.fix:
            nm, add, rel = f.obj.target(f.sg, f.off + k)
            if isinstance(nm, tuple): nm = (f.unit,) + nm
            v = struct.unpack_from('<I', b, k)[0]
            if rel: v = v + f.at + k + 4 & 0xFFFFFFFF; add += 0
            V[nm][v - add if not rel else v] += 1
    return V
def text(rows, name, hide):
    """disassembly text with addresses replaced by names"""
    out = []
    for a, sz, t in rows:
        out.append((a, name(a, sz, t)))
    return out
def show(f, t, V, full):
    im = t.im; hide = f.name in HIDDEN; n = f.tend - f.at; rev = {}
    for nm, c in V.items():
        v = c.most_common(1)[0][0]
        if not isinstance(nm, tuple): rev[v] = nm
    segb = sorted((c.most_common(1)[0][0], nm) for nm, c in V.items() if isinstance(nm, tuple))
    for a, nm in im.thunk.items(): rev[a] = nm
    for nm, a in im.exp.items(): rev[a] = nm
    for g in FNS:
        if g.at: rev.setdefault(g.at, '_' + g.name)
    segbase = {nm: a for a, nm in segb}
    def lit(a):
        if hide: return 'TEXT'
        if im.data <= a < im.data + im.drs:
            s = im.cs(im.off(a))[:46]
            if len(s) >= 1 and all(32 <= c < 127 or c in b'\r\n\t\x1b\b' for c in s): return repr(s.decode('latin-1'))
        return None
    def nameof(a):
        if a in im.imp: return '&' + im.imp[a]
        if a in rev: return rev[a]
        l = lit(a)
        if l and len(l) > 3: return l
        i = bisect.bisect_right(segb, (a, ('~',))) - 1
        if i >= 0 and a - segb[i][0] < 0x8000: return f'{segb[i][1][0][3:]}.{segb[i][1][2]}+{a - segb[i][0]:x}'
        return f'D{a:x}'
    def tn(a, sz, tx):
        m = re.match(r'(j\w+|call|loop\w*) (?:0x)?([0-9a-f]+)$', tx)
        if m:
            v = int(m[2], 16)
            if m[1] == 'call' or not f.at <= v < f.tend: return f'{m[1]} {nameof(v)}'
            return f'{m[1]} L{v - f.at:x}'
        if tx == 'dd': return f'dd L{im.u32(a) - f.at:x}'
        for k in range(sz - 3):
            if a + k in im.rel:
                v = im.u32(a + k); s = f'<{nameof(v)}>' if not f.at < v < f.tend else f'<L{v - f.at:x}>'; tx = tx.replace(hex(v), s, 1); break
        return hidec(tx)
    def hidec(tx): return re.sub(r'0x[0-9a-f]+|\b\d+\b', '#', tx) if hide else tx
    def on(a, sz, tx):
        k = a
        m = re.match(r'(j\w+|call|loop\w*) (?:0x)?([0-9a-f]+)$', tx)
        for j in range(sz):
            if k + j in f.fix:
                nm, add, rel = f.obj.target(f.sg, f.off + k + j)
                if rel: return f'{tx.split()[0]} {nm if isinstance(nm, str) else nm}'
                if isinstance(nm, tuple):
                    if nm[1] == '_TEXT' and not f.off < add < f.end:
                        s = local(f, add - f.off)
                    elif nm[1] == '_TEXT':
                        s = f'L{add - f.off:x}'; tx = tx.replace(hex(add - f.off), hex(FAKE + k + j), 1)
                        if tx == 'dd': return 'dd ' + s
                    else:
                        base = segbase.get((f.unit,) + nm)
                        s = None
                        if nm[1] == '_DATA':
                            dsg = next(i for i, x in enumerate(f.obj.segs) if x and x[0] == '_DATA'); q = bytes(f.obj.data[dsg][add:add + 200]).split(b'\0')[0][:46]
                            if hide: s = 'TEXT'
                            elif len(q) > 1 and all(32 <= c < 127 or c in b'\r\n\t\x1b\b' for c in q): s = repr(q.decode('latin-1'))
                        if s is None: s = nameof(base + add) if base else f'{f.unit[3:]}.{nm[1]}+{add:x}'
                else: s = nm if not add else (nameof(V[nm].most_common(1)[0][0] + add) if nm in V else f'{nm}+{add:x}')
                if isinstance(nm, str) and im_has(nm): s = '&' + nm if not add else s
                return hidec(tx.replace(hex(FAKE + k + j), f'<{s}>', 1))
        if m:
            v = int(m[2], 16)
            if m[1] == 'call' or not 0 <= v < f.len: return f'{m[1]} {local(f, v)}'
            return f'{m[1]} L{v:x}'
        return hidec(tx)
    impn = set(im.imp.values())
    def im_has(nm): return nm in impn
    A = [(a - f.at, tn(a, sz, x)) for a, sz, x in decode(im.md, im.rd(f.at, n), f.at, im.rel.__contains__)]
    absf = {k for k, v in f.fix.items() if not v[1]}
    code = bytearray(f.code)
    B = [(a, on(a, sz, x)) for a, sz, x in decode2(im.md, f)]
    fnames = {'_' + g.name for g in FNS}
    def plain(x):                                               # which variable it is does not count here
        x = re.sub(r'\bL[0-9a-f]+', 'L', x)
        return re.sub(r"<([^&'][^>]*)>", lambda m: m[0] if m[1] in fnames else '<D>', re.sub(r"<'.*'>", '<D>', x))
    ka = [plain(x) for _, x in A]; kb = [plain(x) for _, x in B]
    sm = difflib.SequenceMatcher(None, ka, kb, False); r = []
    lone = len(sm.get_opcodes()) == 1; at = {a: b for (a, _), (b, _) in zip(A, B)} if lone else {}
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == 'equal':
            if lone:                                            # same instructions, so the jumps differ
                for (a, x), (b, y) in zip(A, B):
                    la, lb = re.search(r'\bL([0-9a-f]+)', x), re.search(r'\bL([0-9a-f]+)', y)
                    if la and lb and at.get(int(la[1], 16)) != int(lb[1], 16): r += [f'  O {a:4x}  {x}', f'  N {b:4x}  {y}']
                continue
            rows = A[i1:i2]
            if not full and len(rows) > 4: rows = rows[:2] + [(None, '...')] + rows[-2:]
            r += ['    ' + ('' if a is None else f'{a:4x}  ') + x for a, x in rows]
        else: r += [f'  O {a:4x}  {x}' for a, x in A[i1:i2]] + [f'  N {a:4x}  {x}' for a, x in B[j1:j2]]
    return f'==== {f.unit} {f.name}  original {f.at:x} {n} bytes; ours {f.len} bytes', r, sum(1 for o in sm.get_opcodes() if o[0] != 'equal'), sm.ratio()
def decode2(md, f):
    absf = {k for k, v in f.fix.items() if not v[1]}
    # table detection needs in-function addresses in the fixups to our own text
    code = bytearray(f.code)
    for k in absf:
        nm, add, rel = f.obj.target(f.sg, f.off + k)
        if nm == ('SEG', '_TEXT') and 0 <= add - f.off < f.len: struct.pack_into('<I', code, k, add - f.off)
        else: struct.pack_into('<I', code, k, FAKE + k)
    return decode(md, bytes(code), 0, absf.__contains__)
def local(f, v):
    for g in FNS:
        if g.unit == f.unit and g.off == f.off + v & 0xFFFFFFFF: return '_' + g.name
    return f'?{v:x}'
FNS = []
FAKE = 0x70000000                                       # stands for a fixup's operand while disassembling
def load():
    im = Image(HERE / 'ref/wccmmud.dll'); t = Target(im)
    for u in ORDER: FNS.extend(ours(u))
    place(FNS, t); return t, symbols(FNS, t)
def main():
    t, V = load(); args = sys.argv[1:]; byu = collections.OrderedDict()
    for f in FNS: byu.setdefault(f.unit, []).append(f)
    if not args or all(a in ORDER for a in args):
        tot = 0
        for u, L in byu.items():
            if args and u not in args: continue
            bad = [f for f in L if not f.ok]; tot += len(L) - len(bad); print(f'{u:9}{len(L) - len(bad):4} of {len(L):3} match', '' if args else ' '.join(f'{f.name}' for f in bad)[:150])
            if args:
                for f in bad:
                    if f.at: h, r, k, q = show(f, t, V, False); print(f'   {f.name:42} {f.at:x} orig {f.tend - f.at:5} ours {f.len:5} {k:4} places {q:.3f}')
                    else: print('   ', f.name, 'not placed; ours', f.len)
        if not args:
            p = HERE / 'obj/ok.txt'; was = set(p.read_text().split()) if p.exists() else set(); now = {f.name for f in FNS if f.ok}; p.write_text(' '.join(sorted(now)))
            if was - now: print('LOST', ' '.join(sorted(was - now)))
        print('matching:', tot, 'of', len(FNS), ' bytes', sum(f.len for f in FNS if f.ok), 'of', t.im.cend - t.im.code); return
    for a in args:
        for f in FNS:
            if f.name == a.rstrip('+'):
                if not f.at: print(f.name, 'not placed'); continue
                h, r, k, q = show(f, t, V, a.endswith('+')); print(h, 'MATCH' if f.ok else ''); print('\n'.join(r))
if __name__ == '__main__': main()
