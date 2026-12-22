"""counts.py WORK SCENE: how many distinct traced expressions, the time in trace(), and modules first imported while the script runs."""
import builtins, collections, json, os, sys, time, types
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/"perf/c11"), str(Path(__file__).parent/"fbwriter")]
import edit_stages as E
work, name = Path(sys.argv[1]), sys.argv[2]
(work/"rt").mkdir(mode=0o700, exist_ok=True, parents=True)
os.environ.update(PALLADION_RUNTIME_DIR=str(work/"rt"), PALLADION_CACHE_DIR=str(work/"cache"))
stagedir = work/f"s{os.getpid()}"; stagedir.mkdir(); dest = E.stage(name, stagedir)[0]
import palladion, palladion.runner as R, palladion.expr as X
import fbw; fbw.install()
if os.environ.get("EXPR"): fbw.install_expr()
if "pre" in sys.argv[3:]:  # preload what the scenes load on first use, from an earlier run's list
    import importlib
    for m in json.loads((work/"late.json").read_text()): importlib.import_module(m)
Op = X.Op; T = collections.Counter(); exact, shape, codes = set(), set(), set(); n = 0; depth = [0]
memo = {}
def sig(e):  # the expression with every constant abstracted, children by id
    s = memo.get(id(e))
    if s is None:
        s = memo[id(e)] = intern.setdefault((e.op, e.type, tuple(sig(a) for a in e.args), e.index, None if e.op == Op.Const else id(e.owner)), len(intern))
    return s
intern = {}; keep = []
orig = X.trace
calls = []
def trace(fn, arity=1):
    global n
    depth[0] += 1; t = time.perf_counter()
    try: out = orig(fn, arity)
    finally:
        depth[0] -= 1
        if not depth[0]: T["trace"] += time.perf_counter() - t
    n += 1; keep.append(out); calls.append((getattr(fn, "__code__", None), out)); return out
for m in list(sys.modules.values()):
    if getattr(m, "__name__", "").startswith("palladion") and getattr(m, "trace", None) is orig: m.trace = trace
before = set(sys.modules)
imp = builtins.__import__; d = [0]
def timed(*a, **k):
    d[0] += 1; t = time.perf_counter(); b = len(sys.modules)
    try: return imp(*a, **k)
    finally:
        d[0] -= 1
        if not d[0] and len(sys.modules) != b: T["late imports"] += time.perf_counter() - t
builtins.__import__ = timed
f_run = R.run
def run(*a, **k): T["construct"] = time.perf_counter() - t0; T["late in construct"] = T["late imports"]; return f_run(*a, **k)
R.run = run
j0 = R.Runner._job
def job(self, j, *a, **k):
    t = time.perf_counter(); 
    if j == "build": T["to build"] = t - t0
    try: return j0(self, j, *a, **k)
    finally: T["daemon " + j] += time.perf_counter() - t
R.Runner._job = job
m = types.ModuleType("__main__"); m.__file__ = str(dest/"scene.py"); m.__spec__ = None; sys.modules["__main__"] = m
sys.argv = [m.__file__, "--build", "--out", str(work/"out")]
code = compile(open(m.__file__).read(), m.__file__, "exec")
import gc
if "pre" in sys.argv: pass
t0 = time.perf_counter()
try: exec(code, m.__dict__)
except SystemExit: pass
builtins.__import__ = imp
late = sorted(set(sys.modules) - before)
(work/"late.json").write_text(json.dumps([x for x in late if x.startswith(("palladion", "numpy", "flatbuffers")) and x != "__main__"]))
for c, out in calls:
    exact.add(tuple(id(e) for e in out)); shape.add(tuple(sig(e) for e in out)); codes.add(c)
print(f"{name:13s} traces {n:5d} distinct {len(exact):5d} by shape {len(shape):4d} code objects {len(codes):4d} | " + "  ".join(f"{k} {v*1e3:.1f}" for k, v in T.items()) + f" | late modules {len(late)}")
if "list" in sys.argv: print(late)
sys.stdout.flush(); os._exit(0)
