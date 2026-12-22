"""stable.py WORK SCENE: for each edit, how many nodes, clips and distinct expressions differ when every reference is by a stable
name (a node by its path of type/key and ordinal, an interval by its path, an expression by its structure) and not by its index."""
import collections, hashlib, json, os, subprocess, sys, types
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]; sys.path[:0] = [str(ROOT/"perf/c11")]
import edit_stages as E
h = lambda *x: int.from_bytes(hashlib.blake2b(repr(x).encode(), digest_size=8).digest(), "little")
if len(sys.argv) > 3:
    script, out = sys.argv[3:5]
    import palladion, palladion.runner as R, flatbuffers
    from palladion.core import scene as CS
    Op = palladion.expr.Op if hasattr(palladion, "expr") else __import__("palladion.expr", fromlist=["Op"]).Op
    Em = next(c for c in vars(CS).values() if isinstance(c, type) and "_emit" in vars(c))
    rec = {"node": [], "clip": [], "expr": set()}
    def job(self, j, p, res=(), x=""):
        if j == "build":
            Path(out).write_text(json.dumps({k: sorted(v) for k, v in rec.items()})); sys.stdout.flush(); os._exit(0)
        return j0(self, j, p, res, x)
    j0 = R.Runner._job; R.Runner._job = job
    emit = Em._emit
    def _emit(self):
        wire = emit(self); s = self.s; names, exprs, ivs = {}, {}, {}
        def walk(n, path):
            names[id(n)] = path; seen = collections.Counter()
            for c in n.children:
                k = c.key if c.key is not None else c.type_name
                walk(c, h(path, k, seen[k])); seen[k] += 1
        walk(s.root, 0)
        grouped = s._grouped
        def ivwalk(iv, path):
            ivs[id(iv)] = path
            for i, c in enumerate(iv.children): ivwalk(c, h(path, i))
        for i, iv in enumerate(x for x in s._intervals if id(x) not in grouped): ivwalk(iv, h("root", i))
        X = type(self.graph.nodes[0]) if self.graph.nodes else None
        def ex(e):
            if id(e) in exprs: return exprs[id(e)]
            o = e.owner
            if e.op == Op.Read: o = (names.get(id(o.node)), o.channel, o.property, o.component, o.captured, None if o.frame is None else names.get(id(o.frame)))
            elif o is not None: o = getattr(o, "resource_bytes", lambda: "owner")()
            r = exprs[id(e)] = h(int(e.op), int(e.type), [ex(a) for a in e.args], repr(e.value), int(e.index), o); return r
        def val(v, d=0):
            if X is not None and isinstance(v, X): return ex(v)
            if id(v) in names: return names[id(v)]
            if id(v) in ivs: return ivs[id(v)]
            if isinstance(v, (tuple, list)): return [val(x, d + 1) for x in v]
            if isinstance(v, dict): return [(val(k, d + 1), val(x, d + 1)) for k, x in v.items()]
            if hasattr(v, "tobytes") and hasattr(v, "dtype"): return h(v.tobytes())
            if isinstance(v, (str, int, float, bytes, bool, type(None))): return repr(v)
            if callable(v) or d > 4: return type(v).__name__
            return type(v).__name__, [(k, val(x, d + 1)) for k, x in sorted(getattr(v, "__dict__", {}).items()) if k not in ("parent", "children", "_clips", "site", "_site_of", "seq")]
        sys.setrecursionlimit(20000)
        for n in self.nodes:
            fields = {}
            for k in dir(type(n)):
                if k in getattr(n, "__dict__", {}): pass
            d = {k: v for k, v in getattr(n, "__dict__", {}).items() if k not in ("parent", "children", "_clips", "site", "_owner", "mobject", "owner", "scene")}
            rec["node"].append(f"{names[id(n)]}:{h([(k, val(v, 1)) for k, v in sorted(d.items())])}")
            for c in n._clips:
                rec["clip"].append("%x" % h(names[id(n)], c.prop.pid, c.kind, ivs.get(id(c.interval)), val([getattr(c, k, None) for k in ("start", "end", "expr", "rate", "spring", "additive", "release")])))
        rec["expr"] |= {str(ex(e)) for e in self.graph.nodes}
        return wire
    Em._emit = _emit
    m = types.ModuleType("__main__"); m.__file__ = script; m.__spec__ = None; sys.modules["__main__"] = m
    sys.argv = [script, "--build", "--out", sys.argv[1] + "/o"]
    exec(compile(open(script).read(), script, "exec"), m.__dict__); sys.exit("no build")
work, name = Path(sys.argv[1]), sys.argv[2]; (work/"rt").mkdir(mode=0o700, parents=True, exist_ok=True)
env = {**os.environ, "PALLADION_RUNTIME_DIR": str(work/"rt"), "PALLADION_CACHE_DIR": str(work/"cache")}
dest, text, _, edits = E.stage(name, work)
def one(t):
    (dest/"scene.py").write_text(t); p = subprocess.run([sys.executable, __file__, str(work), name, str(dest/"scene.py"), str(work/"r.json")], env=env, capture_output=True, text=True)
    if p.returncode: sys.exit(p.stderr[-1800:])
    return {k: collections.Counter(v) for k, v in json.loads((work/"r.json").read_text()).items()}
a, again = one(text), one(text)
third = one(text)
noisy = {x.split(":")[0] for o in (again, third) for x in (a["node"] - o["node"]) + (o["node"] - a["node"])}  # records this probe cannot reduce the same way twice
def net(d): d["node"] = collections.Counter({k: v for k, v in d["node"].items() if k.split(":")[0] not in noisy}); return d
net(a); net(again)
print(f"## {name}: same script twice:", {k: (a[k] - again[k]).total() for k in a}, f"after leaving out {len(noisy)} nodes this probe cannot compare")
for kind, (old, new) in edits.items():
    b = net(one(text.replace(old, new(3))))
    print(f"  {kind:10s} " + "  ".join(f"{k}s changed {(b[k]-a[k]).total()}/{b[k].total()}" for k in b))
subprocess.run([str(ROOT/"build/release/bin/palladion"), "daemon", "stop", "--wait", "5"], env=env, capture_output=True)
