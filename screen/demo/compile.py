#!/usr/bin/env python3
"""Camera code -> web code, with the compiler that is already on this Mac (Apple clang can make wasm32 pieces). link.py puts the pieces together."""
import json, shlex, subprocess, sys, hashlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
H = Path(__file__).resolve().parent; X = Path(sys.argv[1]); O = X.parent / "o"; O.mkdir(exist_ok=True)
FLAGS = "--target=wasm32-unknown-unknown -O2 -mbulk-memory -msign-ext -mnontrapping-fptoint -std=gnu11 -w -ffunction-sections -fdata-sections -fno-strict-aliasing -D__arm__ -D__ARM_EABI__ -D__linux__ -D__unix__ -D__gnu_linux__ -D__SOFTFP__ -Dconstructor=unused -Ddestructor=unused -nostdlibinc".split() + ["-D__builtin_return_address(x)=((void*)0)", "-D__builtin___clear_cache(a,b)=((void)0)"] + ["-isystem", str(X / "inc"), f"-fmacro-prefix-map={X}/=", f"-fmacro-prefix-map={H}/="]
SKIP = ("dl_stub.c", "m_stub.c", ".S", "hal_log.c", "hal_canvas.c"); jobs = []; keep = None
def fix(a): return a.replace("/w/", f"{X}/w/") if "/w/" in a else str(X / "w") if a == "/w" else a
for c in json.load(open(X / "compile_commands.json")):
    f = c["file"]; a = shlex.split(c["command"]); d = [fix(x) for i, x in enumerate(a) if x[:2] in ("-D", "-I") or x == "-isystem" or a[i - 1] == "-isystem"]
    keep = keep or None
    if f.endswith("hal_canvas.c"): keep = d
    if any(f.endswith(s) for s in SKIP): continue
    jobs.append((fix(f), d))
jobs.append((str(H / "demo.c"), keep + ["-I" + str(X / "w"), "-I" + str(H)])); jobs.append((str(H / "mini_libc.c"), ["-fno-builtin"]))
stamp = hashlib.sha256(" ".join(FLAGS).encode()); [stamp.update(p.read_bytes()) for p in sorted((X / "w/include").glob("*.h")) + sorted(p for p in (X / "w/src").rglob("*") if p.is_file() and p.suffix not in (".c", ".S")) + sorted((X / "w/include").rglob("*.inc")) + [X / "w/lv_conf.h"]]; stamp = stamp.hexdigest()
def go(j):
    f, d = j; src = Path(f).read_bytes(); own = f.startswith(str(H)); k = hashlib.sha256((("lv" + hashlib.sha256((" ".join(FLAGS)).encode() + (X / "w/lv_conf.h").read_bytes()).hexdigest()) if "/third_party/" in f else stamp).encode() + src + " ".join(d).encode()).hexdigest()[:24]
    o = O / (f.replace(str(X), "").replace("/", "_").strip("_") + ".o"); s = o.with_suffix(".key")
    if not own and o.exists() and s.exists() and s.read_text() == k: return f, 0, ""
    r = subprocess.run(["clang", *FLAGS, *d, "-c", f, "-o", str(o)], capture_output=True, text=True)
    if r.returncode: o.unlink(missing_ok=True)
    else: s.write_text(k)
    return f, r.returncode, r.stderr
with ThreadPoolExecutor(5) as p: res = list(p.map(go, jobs))
bad = [r for r in res if r[1]]
for f, _, e in bad: print("---", f.replace(str(X), ""), "\n", "\n".join(l for l in e.split("\n") if "error" in l)[:700])
print(len(res) - len(bad), "of", len(res), "pieces"); (O / "list.txt").write_text("\n".join(str(O / (f.replace(str(X), "").replace("/", "_").strip("_") + ".o")) for f, c, _ in res if not c)); sys.exit(bool(bad))
