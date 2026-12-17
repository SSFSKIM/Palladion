"""`become` inside updaters, over the whole owner set (M1 for V10, 2026-12-16): a shape match on the source, crossed with
the census's records (a run of the mirror). An updater here is a callable handed to `add_updater` within the scene's
class chain in its file: a lambda, a name bound to a lambda or a def (nested or at module level), or `self.<method>`;
it holds become when `.become(` is called in its body, or in a def or method of the file it calls by name (one level).
Each distinct scene is read on its census copy.

    python3 become_scan.py REFROOT population.json census.jsonl admit_summary.py OUT.md"""
import ast
import collections as C
import json
import os
import sys

REF, POP, SRC, ADS, OUT = sys.argv[1:6]
ns = {"__file__": ADS, "__name__": "m"}
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR",
                                         "cp[", "core_set")):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
pop = json.load(open(POP))
size = C.Counter(e[3] for e in pop["entries"])
want = {tuple(v): r for r, v in pop["kept"].items()}
ST_C = frozenset({"MANIM_IDIOM:state", "MANIM_IDIOM:state (shape)"})


def calls_become(node):
    return any(isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute) and x.func.attr == "become"
               for x in ast.walk(node))


def scan(video, unit, scene):
    p = os.path.join(REF, video, "source", unit)
    try:
        tree = ast.parse(open(p, errors="replace").read())
    except (OSError, SyntaxError):
        return None
    classes = {n.name: n for n in ast.walk(tree) if isinstance(n, ast.ClassDef)}
    defs = {n.name: n for n in ast.walk(tree) if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))}
    chain, todo = [], [scene]
    while todo:
        c = classes.get(todo.pop())
        if c is None or c in chain:
            continue
        chain.append(c)
        todo += [b.id for b in c.bases if isinstance(b, ast.Name)]
    if not chain:
        return None
    methods = {f.name: f for c in chain for f in c.body if isinstance(f, (ast.FunctionDef, ast.AsyncFunctionDef))}
    lambdas = {}
    for c in chain:
        for x in ast.walk(c):
            if isinstance(x, ast.Assign) and isinstance(x.value, ast.Lambda):
                for t in x.targets:
                    if isinstance(t, ast.Name):
                        lambdas[t.id] = x.value

    def holds(fn):
        if calls_become(fn):
            return True
        for x in ast.walk(fn):  # one level into what it calls by name
            if isinstance(x, ast.Call):
                f = x.func
                tgt = defs.get(f.id) if isinstance(f, ast.Name) else methods.get(f.attr) if (
                    isinstance(f, ast.Attribute) and isinstance(f.value, ast.Name) and f.value.id == "self") else None
                if tgt is not None and tgt is not fn and calls_become(tgt):
                    return True
        return False
    for c in chain:
        for x in ast.walk(c):
            if not (isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute) and x.func.attr == "add_updater"
                    and x.args):
                continue
            a = x.args[0]
            fn = a if isinstance(a, ast.Lambda) else lambdas.get(a.id) or defs.get(a.id) if isinstance(a, ast.Name) \
                else methods.get(a.attr) if isinstance(a, ast.Attribute) and isinstance(a.value, ast.Name) and \
                a.value.id == "self" else None
            if fn is not None and holds(fn):
                return True
    return False


hit, unread = set(), set()
for r, (v, u, s) in pop["kept"].items():
    x = scan(v, u, s)
    if x is None:
        unread.add(r)
    elif x:
        hit.add(r)
fires, first, sole = (C.defaultdict(set) for _ in range(3))
buf = []
for line in open(SRC):
    d = json.loads(line)
    if d.get("t") != "unit":
        buf.append(d)
        continue
    k = (d["video"], d["unit"], d["only"][0])
    adm = [x for x in buf if x.get("t") == "admit" and x.get("scene") == k[2]]
    buf = []
    if k not in want or want[k] not in hit or not adm or adm[0].get("error"):
        continue
    a, r = adm[0], want[k]
    for clock in ("default", "manim"):
        o = outcome(a, clock)
        if set(o[2]) & ST_C:
            fires[clock].add(r)
        if o[0] == "refused" and o[1] in ST_C:
            first[clock].add(r)
        if o[0] == "refused" and outcome(a, clock, ST_C)[0] == "builds":
            sole[clock].add(r)


def fmt(rs):
    return f"{len(rs):,} [{sum(size[r] for r in rs):,}]"


L = ["# become inside updaters (a shape match on the source, crossed with the census: a run of the mirror)", "",
     f"Distinct scenes whose census copy hands add_updater a callable that calls become: {fmt(hit)}; sources not "
     f"read: {fmt(unread)}.", ""]
for clock in ("default", "manim"):
    L.append(f"- {clock}: the state family fires on {fmt(fires[clock])} of them; is first on {fmt(first[clock])}; "
             f"is the sole refusal (lifting the family alone builds) of {fmt(sole[clock])}.")
L += ["", "Scenes: " + ", ".join(f"`{r}`" for r in sorted(hit))]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L[:8]))
