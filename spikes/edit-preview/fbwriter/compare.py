"""compare.py WORK SCENE[,SCENE]: wire bytes and time with the SDK's writer and the native one, alternating fresh processes."""
import hashlib, json, os, statistics, subprocess, sys, time, types
from pathlib import Path
ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(Path(__file__).parent), str(ROOT/"perf/c11")]
if len(sys.argv) > 3:
    work, script, arm = sys.argv[1:4]
    import palladion, palladion.runner as R
    from palladion.core.scene import Scene as Core
    if arm == "native":
        t = time.perf_counter(); import fbw; n = fbw.install(); inst = time.perf_counter() - t
    T = dict(emit=0.)
    orig = Core.to_wire
    def to_wire(self, *a, **k):
        t = time.perf_counter()
        try: return orig(self, *a, **k)
        finally: T["emit"] += time.perf_counter() - t
    Core.to_wire = to_wire
    job = R.Runner._job
    def _job(self, j, payload, resources=(), reply_root=""):
        if j == "build": T["wire_at"] = time.perf_counter(); T["hash"] = hashlib.sha256(resources[0]).hexdigest()
        return job(self, j, payload, resources, reply_root)
    R.Runner._job = _job
    m = types.ModuleType("__main__"); m.__file__ = script; m.__spec__ = None; sys.modules["__main__"] = m
    sys.argv = [script, "--build", "--out", work + "/out"]
    code = compile(open(script).read(), script, "exec")
    t0 = time.perf_counter()
    try: exec(code, m.__dict__)
    except SystemExit as e:
        if e.code: raise
    print("@@" + json.dumps(dict(emit=T["emit"]*1e3, all=(T["wire_at"]-t0)*1e3 + (inst*1e3 if arm == "native" else 0), inst=inst*1e3 if arm == "native" else 0, hash=T["hash"])), flush=True); os._exit(0)
import edit_stages as E
work = Path(sys.argv[1]); (work/"rt").mkdir(mode=0o700, exist_ok=True, parents=True)
env = {**os.environ, "PALLADION_RUNTIME_DIR": str(work/"rt"), "PALLADION_CACHE_DIR": str(work/"cache")}
print(f"{'scene':14s} {'bytes':6s} script+SDK ms: SDK / native   emit ms: SDK / native")
for name in sys.argv[2].split(","):
    dest = E.stage(name, work)[0]; got = {"sdk": [], "native": []}
    for i in range(6):
        for arm in (("sdk", "native") if i % 2 else ("native", "sdk")):
            p = subprocess.run([sys.executable, __file__, str(work), str(dest/"scene.py"), arm], env=env, capture_output=True, text=True)
            if p.returncode: sys.exit(f"{name} {arm}\n" + p.stderr[-3000:])
            if i: got[arm].append(json.loads(p.stdout.split("@@")[1]))
            else: got[arm + "0"] = json.loads(p.stdout.split("@@")[1])
    h = {r["hash"] for a in ("sdk", "native") for r in got[a]}
    med = lambda a, k: statistics.median(r[k] for r in got[a])
    print(f"{name:14s} {'same' if len(h) == 1 else 'DIFFER':6s} {med('sdk','all'):8.1f} / {med('native','all'):6.1f}          {med('sdk','emit'):8.1f} / {med('native','emit'):6.1f}   install {med('native','inst'):.1f}", flush=True)
subprocess.run([str(ROOT/"build/release/bin/palladion"), "daemon", "stop", "--wait", "5"], env=env, capture_output=True)
