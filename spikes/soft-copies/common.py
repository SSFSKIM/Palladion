"""Drives the probe: shaders compiled when they changed, commands fed, rows read back with the card's clock and power while each ran."""
import os, sys, json, glob, subprocess, threading, time, socket, struct
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
HERE = Path(__file__).resolve().parent; HOST = socket.gethostname()
ROOT = Path.home() / "c1/softcopies"; DATA, OUT, SPV = ROOT / "data", ROOT / "out", ROOT / "spv"
for d in (DATA, OUT, SPV): d.mkdir(parents=True, exist_ok=True)
SLANGC = (glob.glob(str(Path.home() / ".local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc")) + ["slangc"])[0]
WANT = {}
def spv(src, stage="compute", entry="main", **d):
    """the path of a compiled variant; made by build()"""
    p = SPV / (src.replace(".slang", "") + f".{entry}" + "".join(f".{k}{v}" for k, v in sorted(d.items())) + ".spv"); WANT[p] = (src, stage, entry, d); return str(p)
def build():
    new = max(p.stat().st_mtime for p in HERE.glob("*.slang")); lib = (HERE / "lib.slang").stat().st_mtime
    def one(it):
        p, (src, stage, entry, d) = it
        if p.exists() and p.stat().st_mtime > max(lib, (HERE / src).stat().st_mtime): return
        r = subprocess.run([SLANGC, str(HERE / src), "-target", "spirv", "-profile", "spirv_1_6", "-entry", entry, "-stage", stage, "-fvk-use-entrypoint-name" if False else "-fvk-use-scalar-layout", "-O3", "-warnings-disable", "30081,39001,41024,41012,41035", *[f"-D{k}={v}" for k, v in d.items()], "-o", str(p)], capture_output=True, text=True)
        if r.returncode: print(r.stderr[:3000]); raise SystemExit(f"{src} {d}")
    with ThreadPoolExecutor(8) as ex: list(ex.map(one, list(WANT.items())))
def summed(ws):
    o = {}
    for x in ws: k, v = x.split("="); o[k] = round(o.get(k, 0) + float(v), 4)
    return o
class Smi:
    """the card's clock, memory clock, power and use, four times a second"""
    def __init__(s):
        s.rows = []
        try: s.start()
        except FileNotFoundError: s.p = None
    def start(s): s.p = subprocess.Popen(["nvidia-smi", "--query-gpu=clocks.sm,clocks.mem,power.draw,utilization.gpu,temperature.gpu", "--format=csv,noheader,nounits", "-lms", "250"], stdout=subprocess.PIPE, text=True); threading.Thread(target=s.read, daemon=True).start()
    def read(s):
        for l in s.p.stdout:
            try: s.rows.append((time.time(), *[float(x) for x in l.split(",")]))
            except ValueError: pass
    def over(s, a, b):
        r = [x for x in s.rows if a <= x[0] <= b + .1] or s.rows[-1:]
        return dict(mhz=round(sum(x[1] for x in r) / len(r)), watt=round(sum(x[3] for x in r) / len(r), 1), temp=r[-1][5]) if r else {}
    def stop(s): s.p and s.p.terminate()
def go(cmds, rows=None, tag="", echo=True):
    """runs the commands; every `time` line becomes a row {name, ms, least, n, passes, mhz, watt, tag, host, at}"""
    build()
    if os.environ.get("ONLYBUILD"): return []      # shaders and data made ready outside the queue
    smi = Smi(); env = dict(os.environ); env["LD_LIBRARY_PATH"] = ":".join(glob.glob(str(Path.home() / ".local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/lib/VulkanLoader/lib")) + [env.get("LD_LIBRARY_PATH", "")]); p = subprocess.Popen([str(ROOT / "probe")], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=env, bufsize=1); out = []
    def feed():
        try: p.stdin.write("\n".join(cmds) + "\n"); p.stdin.close()
        except BrokenPipeError: pass
    threading.Thread(target=feed, daemon=True).start()
    for l in p.stdout:
        w = l.split()
        if len(w) > 4 and w[3].startswith("n") and w[-2].startswith("t"):
            if w[0].startswith("warm:"): continue
            r = dict(name=w[0], ms=float(w[1]), least=float(w[2]), n=int(w[3][1:]), passes=summed(w[4:-2])); r.update(smi.over(float(w[-2][1:]), float(w[-1]))); r.update(tag=tag, host=HOST, at=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())); out.append(r)
            if echo: print(f"{r['name']:<46}{r['ms']:9.3f} ms  {r.get('mhz', 0):5.0f} MHz {r.get('watt', 0):5.1f} W  " + " ".join(f"{k} {v:.3f}" for k, v in r["passes"].items()), flush=True)
        elif echo: print(l.rstrip(), flush=True)
    rc = p.wait(); smi.stop()
    if rows:
        with open(ROOT / rows, "a") as f:
            for r in out: f.write(json.dumps(r) + "\n")
    if rc: raise SystemExit(f"probe ended with {rc}")
    return out
def f32(*v): return struct.pack(f"<{len(v)}f", *v)
def u32(*v): return struct.pack(f"<{len(v)}I", *v)
def groups(n, k=8): return (n + k - 1) // k
