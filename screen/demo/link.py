#!/usr/bin/env python3
"""A small linker for wasm32 pieces (there is none on this Mac): takes the .o files of compile.py, keeps only what is reached from the demo_* functions and writes one .wasm.
   link.py list.txt out.wasm        A function that nobody has becomes an empty one that returns 0 and tells its number to env.missing."""
import sys, struct
STACK = 1 << 20; HEAP = 0
JS_MATH = {n + s for n in "sin cos tan asin acos atan atan2 pow exp log log10 log2 fmod cbrt sinh cosh tanh hypot expm1 log1p exp2".split() for s in ("", "f")}
class R:
    def __init__(s, b, p=0, e=None): s.b = b; s.p = p; s.e = len(b) if e is None else e
    def u8(s): v = s.b[s.p]; s.p += 1; return v
    def u(s):
        r = k = 0
        while True:
            c = s.b[s.p]; s.p += 1; r |= (c & 127) << k; k += 7
            if c < 128: return r
    def i(s):
        r = k = 0
        while True:
            c = s.b[s.p]; s.p += 1; r |= (c & 127) << k; k += 7
            if c < 128: return r - (1 << k) if c & 64 else r
    def name(s): n = s.u(); v = s.b[s.p:s.p + n].decode(); s.p += n; return v
    def raw(s, n): v = s.b[s.p:s.p + n]; s.p += n; return v
def lu(v):
    o = bytearray()
    while True:
        c = v & 127; v >>= 7
        if v: o.append(c | 128)
        else: o.append(c); return bytes(o)
def ls(v):
    o = bytearray()
    while True:
        c = v & 127; v >>= 7
        if (v == 0 and not c & 64) or (v == -1 and c & 64): o.append(c); return bytes(o)
        o.append(c | 128)
def pad_u(v): v &= 0xFFFFFFFF; return bytes([v & 127 | 128, v >> 7 & 127 | 128, v >> 14 & 127 | 128, v >> 21 & 127 | 128, v >> 28])
def pad_s(v): return bytes([v & 127 | 128, v >> 7 & 127 | 128, v >> 14 & 127 | 128, v >> 21 & 127 | 128, v >> 28 & 127])
def s32(v): v &= 0xFFFFFFFF; return v - (1 << 32) if v >> 31 else v
ADD = {3, 4, 5, 8, 9}
class Func: __slots__ = ("name", "type", "body", "rel", "obj", "idx", "tab")
class Seg: __slots__ = ("name", "data", "rel", "obj", "align", "addr")
class Obj: pass
def load(path):
    b = open(path, "rb").read(); r = R(b, 8); o = Obj(); o.path = path; types = []; imp = []; fty = []; o.funcs = []; o.segs = []; o.syms = []; rels = {}; secpos = []; gimp = []
    while r.p < len(b):
        i = r.u8(); n = r.u(); s = r.p; e = s + n; q = R(b, s, e); r.p = e; secpos.append((i, s))
        if i == 1:
            for _ in range(q.u()): assert q.u8() == 0x60; a = tuple(q.raw(q.u())); types.append((a, tuple(q.raw(q.u()))))
        elif i == 2:
            for _ in range(q.u()):
                m = q.name(); f = q.name(); k = q.u8()
                if k == 0: imp.append((m, f, types[q.u()]))
                elif k == 1: q.u8(); fl = q.u(); q.u(); fl & 1 and q.u()
                elif k == 2: fl = q.u(); q.u(); fl & 1 and q.u()
                elif k == 3: q.u8(); q.u8(); gimp.append(f)
        elif i == 3: fty = [types[q.u()] for _ in range(q.u())]
        elif i == 10:
            for k in range(q.u()):
                z = q.u(); f = Func(); f.type = fty[k]; f.body = (q.p - s, bytearray(q.raw(z))); f.rel = []; f.obj = o; f.idx = f.tab = None; f.name = None; o.funcs.append(f)
        elif i == 11:
            for k in range(q.u()):
                fl = q.u(); assert fl == 0; assert q.u8() == 0x41; q.i(); assert q.u8() == 0x0B; z = q.u(); g = Seg(); g.data = (q.p - s, bytearray(q.raw(z))); g.rel = []; g.obj = o; g.addr = None; g.align = 0; g.name = ""; o.segs.append(g)
        elif i == 0:
            nm = q.name()
            if nm == "linking":
                assert q.u() == 2
                while q.p < e:
                    t = q.u8(); z = q.u(); w = R(b, q.p, q.p + z); q.p += z
                    if t == 5:
                        for g in o.segs[:w.u()]: g.name = w.name(); g.align = w.u(); w.u()
                    elif t == 8:
                        for _ in range(w.u()):
                            k = w.u8(); fl = w.u(); y = dict(k=k, fl=fl, name=None)
                            if k in (0, 2, 4, 5):
                                y["i"] = w.u()
                                if not fl & 16 or fl & 64: y["name"] = w.name()
                                elif k == 0: y["name"] = imp[y["i"]][1]
                                elif k == 2: y["name"] = gimp[y["i"]]
                                if k == 0 and fl & 16: y["type"] = imp[y["i"]][2]; y["mod"] = imp[y["i"]][0]
                            elif k == 1:
                                y["name"] = w.name()
                                if not fl & 16: y["seg"] = w.u(); y["off"] = w.u(); y["size"] = w.u()
                            elif k == 3: y["sec"] = w.u()
                            o.syms.append(y)
            elif nm.startswith("reloc."):
                sec = q.u(); rels[sec] = [(q.u8(), q.u(), q.u(), 0) if False else None for _ in range(0)]; n = q.u(); l = []
                for _ in range(n): t = q.u8(); at = q.u(); ix = q.u(); l.append((t, at, ix, q.i() if t in ADD else 0))
                rels[sec] = l
    o.types = types; o.nimp = len(imp)
    for sec, l in rels.items():
        kind = secpos[sec][0]; parts = o.funcs if kind == 10 else o.segs if kind == 11 else None
        if parts is None: continue
        k = 0; getp = (lambda p: p.body) if kind == 10 else (lambda p: p.data)
        for t, at, ix, ad in l:
            while at >= getp(parts[k])[0] + len(getp(parts[k])[1]): k += 1
            parts[k].rel.append((t, at - getp(parts[k])[0], ix, ad))
    return o
objs = [load(p) for p in open(sys.argv[1]).read().split()]
G = {}                                                             # name -> (obj, symbol) of what exists
for o in objs:
    for y in o.syms:
        if y["k"] in (0, 1) and not y["fl"] & 16 and not y["fl"] & 2:
            have = G.get((y["k"], y["name"]))
            if have and not have[1]["fl"] & 1 and not y["fl"] & 1: print("twice:", y["name"], o.path.split("/")[-1], have[0].path.split("/")[-1])
            if not have or have[1]["fl"] & 1 and not y["fl"] & 1: G[(y["k"], y["name"])] = (o, y)
missing, jsf, lost = {}, {}, set()
def func_of(o, ix):
    y = o.syms[ix]
    if not y["fl"] & 16: return o.funcs[y["i"] - o.nimp]
    h = G.get((0, y["name"]))
    if h: return h[0].funcs[h[1]["i"] - h[0].nimp]
    n = y["name"]
    if n in JS_MATH or n.startswith("js_"):
        if n not in jsf: f = Func(); f.name = n; f.type = y["type"]; f.rel = []; f.idx = f.tab = None; f.body = None; f.obj = None; jsf[n] = f
        return jsf[n]
    if y["fl"] & 1 and False: return None
    if (n, y["type"]) not in missing:
        f = Func(); f.name = n; f.type = y["type"]; f.rel = []; f.idx = f.tab = None; f.obj = None; f.body = None; missing[(n, y["type"])] = f
    return missing[(n, y["type"])]
def data_of(o, ix):
    y = o.syms[ix]
    if not y["fl"] & 16: return o.segs[y["seg"]], y["off"]
    h = G.get((1, y["name"]))
    if h: return h[0].segs[h[1]["seg"]], h[1]["off"]
    lost.add(y["name"]); return None, 0
roots = [(o, y) for (k, n), (o, y) in G.items() if k == 0 and n.startswith("demo_")]
fs, gs, todo, tabs = [], [], [], [None]; seenf, seeng = set(), set()
def want(f):
    if id(f) not in seenf: seenf.add(id(f)); fs.append(f); todo.append(f)
def wantg(g):
    if g is not None and id(g) not in seeng: seeng.add(id(g)); gs.append(g); todo.append(g)
ex = []
for o, y in roots: f = o.funcs[y["i"] - o.nimp]; f.name = y["name"]; ex.append(f); want(f)
diff = {}
while todo:
    x = todo.pop()
    for t, at, ix, ad in x.rel:
        if t in (0, 1, 2, 26):
            f = func_of(x.obj, ix); want(f); y = x.obj.syms[ix]
            if t == 0 and y["fl"] & 16 and y["type"] != f.type: diff[y["name"]] = (y["type"], f.type)
            if t in (1, 2) and f.tab is None: f.tab = len(tabs); tabs.append(f)
        elif t in (3, 4, 5): wantg(data_of(x.obj, ix)[0])
for n, d in diff.items(): print("other type:", n, d)
types = {}; ty = lambda t: types.setdefault(t, len(types))
imports = list(jsf.values()); MISS = Func(); MISS.type = ((0x7F,), ()); MISS.idx = len(imports)
for i, f in enumerate(imports): f.idx = i
real = [f for f in fs if f.body is not None] + [f for f in fs if f.body is None and f.name not in jsf]
for i, f in enumerate(real): f.idx = len(imports) + 1 + i
at = STACK; nz = 0
gs.sort(key=lambda g: not any(g.data[1]))                          # what is all zero comes last and is not in the file
for g in gs: a = 1 << g.align; at = (at + a - 1) & ~(a - 1); g.addr = at; at += len(g.data[1])
heap = (at + 15) & ~15; pages = (heap + HEAP + 65535) >> 16
def patch(x, buf):
    for t, p, ix, ad in x.rel:
        if t in (0, 26): v = func_of(x.obj, ix).idx; buf[p:p + 5] = pad_u(v) if t == 0 else buf[p:p + 5]
        elif t == 1: buf[p:p + 5] = pad_s(func_of(x.obj, ix).tab)
        elif t == 2: buf[p:p + 4] = struct.pack("<I", func_of(x.obj, ix).tab)
        elif t in (3, 4, 5):
            g, off = data_of(x.obj, ix); v = (g.addr + off + ad) & 0xFFFFFFFF if g is not None else 0
            if t == 3: buf[p:p + 5] = pad_u(v)
            elif t == 4: buf[p:p + 5] = pad_s(s32(v))
            else: buf[p:p + 4] = struct.pack("<I", v)
        elif t == 6: buf[p:p + 5] = pad_u(ty(x.obj.types[ix]))
        elif t == 7: assert x.obj.syms[ix]["name"] == "__stack_pointer", x.obj.syms[ix]; buf[p:p + 5] = pad_u(0)
        elif t == 20: buf[p:p + 5] = pad_u(0)
        else: raise SystemExit(f"unknown kind {t}")
    return buf
missname = []
def body(f):
    if f.body is not None: return bytes(patch(f, f.body[1]))
    missname.append(f.name); o = b"\0\x41" + ls(len(missname) - 1) + b"\x10" + lu(MISS.idx)
    for r in f.type[1]: o += {0x7F: b"\x41\0", 0x7E: b"\x42\0", 0x7D: b"\x43" + bytes(4), 0x7C: b"\x44" + bytes(8)}[r]
    return o + b"\x0b"
code = [body(f) for f in real]
seg = [(g.addr, bytes(patch(g, g.data[1]))) for g in gs]; seg = [(a, d) for a, d in seg if any(d)]
joined = []                                                        # near pieces become one
for a, d in seg:
    if joined and a - (joined[-1][0] + len(joined[-1][1])) < 64: q = joined[-1]; q[1].extend(bytes(a - q[0] - len(q[1])) + d)
    else: joined.append((a, bytearray(d)))
str_ = lambda s: lu(len(s.encode())) + s.encode(); sec = lambda i, b: bytes([i]) + lu(len(b)) + b; vec = lambda l: lu(len(l)) + b"".join(l)
im = [str_("env") + str_(f.name) + b"\0" + lu(ty(f.type)) for f in imports] + [str_("env") + str_("missing") + b"\0" + lu(ty(MISS.type))]; fn = [lu(ty(f.type)) for f in real]
out = b"\0asm\1\0\0\0" + sec(1, vec([b"\x60" + lu(len(a)) + bytes(a) + lu(len(r)) + bytes(r) for a, r in types])) + sec(2, vec(im)) + sec(3, vec(fn)) + sec(4, vec([b"\x70\0" + lu(len(tabs))])) + sec(5, vec([b"\0" + lu(pages)]))
out += sec(6, vec([b"\x7f\x01\x41" + ls(STACK) + b"\x0b", b"\x7f\0\x41" + ls(heap) + b"\x0b"])) + sec(7, vec([str_("memory") + b"\x02\0", str_("heap") + b"\x03\x01"] + [str_(f.name) + b"\0" + lu(f.idx) for f in ex]))
out += sec(9, vec([b"\0\x41\x01\x0b" + vec([lu(f.idx) for f in tabs[1:]])])) + sec(12, lu(len(joined))) + sec(10, vec([lu(len(c)) + c for c in code])) + sec(11, vec([b"\0\x41" + ls(a) + b"\x0b" + lu(len(d)) + bytes(d) for a, d in joined]))
if "-names" in sys.argv: allf = imports + [MISS] + real; MISS.name = "missing"; loc = {id(o.funcs[y["i"] - o.nimp]): y["name"] for o in objs for y in o.syms if y["k"] == 0 and not y["fl"] & 16}; nm = vec([lu(f.idx) + str_(loc.get(id(f)) or f.name or "?") for f in allf]); out += sec(0, str_("name") + b"\1" + lu(len(nm)) + nm)
open(sys.argv[2], "wb").write(out); open(sys.argv[2] + ".missing", "w").write("\n".join(missname))
print(f"{len(real)} functions, {len(gs)} data pieces, memory {pages * 64} KB, file {len(out) // 1024} KB, empty ones: {len(missname)}"); print("data that nobody has:", *sorted(lost))
