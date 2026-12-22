"""ready.py WORK [--forks N]: a template process with the SDK, the runner and the native writer loaded, which forks a child per
edit. Checks the child's wire against a fresh `python3 scene.py` for every scene and edit; times save -> wire received."""
import contextlib, gc, hashlib, json, os, select, statistics, subprocess, sys, time, types
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(ROOT/"perf/c11"), str(HERE/"fbwriter")]
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
work = Path(sys.argv[1]); (work/"rt").mkdir(mode=0o700, parents=True, exist_ok=True)
os.environ.update(PALLADION_RUNTIME_DIR=str(work/"rt"), PALLADION_CACHE_DIR=str(work/"cache"))
import edit_stages as E
HOOK = "import palladion.runner as R, hashlib, os, time, sys\n_j=R.Runner._job\ndef _job(self,j,p,r=(),x=''):\n    if j=='build': open(os.environ['WIRE_OUT'],'w').write(hashlib.sha256(r[0]).hexdigest()+' '+str(time.perf_counter()))\n    return _j(self,j,p,r,x)\nR.Runner._job=_job\n"
native = "--python-writer" not in sys.argv
forks = int(sys.argv[sys.argv.index("--forks") + 1]) if "--forks" in sys.argv else 5
names = sys.argv[sys.argv.index("--scenes") + 1].split(",") if "--scenes" in sys.argv else list(E.SCENES)
stages = {n: E.stage(n, work) for n in names}
fresh = HERE/"fresh_hook"; fresh.mkdir(exist_ok=True); (fresh/"sitecustomize.py").write_text(HOOK)
def fresh_wire(script):
    out = work/"wire.txt"; out.unlink(missing_ok=True)
    env = {**os.environ, "WIRE_OUT": str(out), "PYTHONPATH": str(fresh) + ":" + os.environ["PYTHONPATH"]}
    t = time.perf_counter(); p = subprocess.run([sys.executable, str(script), "--build", "--out", str(work/"o1")], env=env, cwd=script.parent, capture_output=True, text=True)
    if p.returncode: sys.exit(p.stderr[-2000:])
    h, at = out.read_text().split(); return h, (float(at) - t)*1e3
import pkgutil, importlib, palladion, palladion.runner, numpy, numpy.ma, ctypes, ctypes.util
SKIP = (".tests", ".regen", "conftest", ".compat")
for m in pkgutil.walk_packages(palladion.__path__, "palladion."):
    if not any(s in m.name for s in SKIP) and not m.name.endswith(("tool", "_fb")):
        with contextlib.suppress(ImportError): importlib.import_module(m.name)
import palladion_materializer.blobstore  # noqa: F401
if native: import fbw; fbw.install(); print("expressions made at import:", fbw.install_expr()) if "--expr" in sys.argv else None
R = palladion.runner
gc.collect(); gc.freeze()
threads = len(os.listdir("/proc/self/task")) if os.path.isdir("/proc/self/task") else None
def forked(script):
    r, w = os.pipe(); t0 = time.perf_counter(); pid = os.fork()
    if pid == 0:
        code = 1
        try:
            os.close(r); null = os.open(os.devnull, os.O_RDWR); os.dup2(null, 1); err = os.open(str(work/"err.txt"), os.O_CREAT | os.O_TRUNC | os.O_WRONLY); os.dup2(err, 2)
            j0 = R.Runner._job
            def job(self, j, p, res=(), x=""):
                if j == "build": T = time.perf_counter(); os.write(w, f"{hashlib.sha256(res[0]).hexdigest()} {T}".encode())
                return j0(self, j, p, res, x)
            R.Runner._job = job
            m = types.ModuleType("__main__"); m.__file__ = str(script); m.__spec__ = None; m.__builtins__ = __builtins__
            sys.modules["__main__"] = m; sys.argv = [str(script), "--build", "--out", str(work/"o2")]; sys.orig_argv = [sys.executable, *sys.argv]
            sys.path[0:3] = [str(script.parent)]; os.chdir(script.parent)
            code = 0
            try: exec(compile(script.read_bytes(), str(script), "exec"), m.__dict__)
            except SystemExit as e: code = e.code or 0
            except BaseException: sys.excepthook(*sys.exc_info()); code = 1
        finally: os._exit(code if isinstance(code, int) else 1)
    os.close(w); data = b""
    while (b := os.read(r, 4096)): data += b
    os.close(r); _, st = os.waitpid(pid, 0)
    if st or not data: sys.exit((work/"err.txt").read_text()[-2000:] or "no wire")
    h, at = data.decode().split(); return h, (float(at) - t0)*1e3
print(f"template: {len(sys.modules)} modules, threads {threads}, native writer {native}")
bad = 0
for n, (dest, text, _, edits) in stages.items():
    s = dest/"scene.py"; F, C = [], []
    for kind, (old, new) in edits.items():
        s.write_text(text.replace(old, new(5))); h1, t1 = fresh_wire(s); F.append(t1)
        h2, t2 = forked(s); C.append(t2)
        if h1 != h2: bad += 1; print("DIFFER", n, kind)
    for _ in range(forks): C.append(forked(s)[1])
    print(f"{n:13s} save -> wire data ms: fresh {statistics.median(F):7.1f}   ready {statistics.median(C):6.1f}   edits {len(edits)}", flush=True)
subprocess.run([str(ROOT/"build/release/bin/palladion"), "daemon", "stop", "--wait", "5"], capture_output=True)
print("all wires equal" if not bad else f"{bad} wires differ")
