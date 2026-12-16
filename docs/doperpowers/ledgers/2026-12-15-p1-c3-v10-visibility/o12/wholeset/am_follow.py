"""ApplyMethod / MoveToTarget of a follower inside an AnimationGroup or LaggedStart (K1 for V5, 2026-12-16): a static
shape match over the whole owner set, not a run.

A follower is a name x with, earlier in the same function and not ended between (x.clear_updaters(),
x.remove_updater(...), x.suspend_updating()): x.add_updater(...), x = always_redraw(...), x.always..., or
f_always(x.method, ...). A site is `ApplyMethod(x.method, ...)` (x the method's owner, or the base of x[i]) or
`MoveToTarget(x)` inside an AnimationGroup or LaggedStart call within a play. A writer built in a comprehension over a
group is not matched (its element has no name the updater was given). Population and walk: sa_all.py's.

    python3 am_follow.py SA_ALL.py REFROOT REDRAW.py MANIM_PKG_DIR OUTDIR
"""
import ast
import collections as C
import json
import os
import sys

SA, REFROOT, REDRAW, MANIM, OUT = sys.argv[1:6]
os.makedirs(OUT, exist_ok=True)
src = open(SA).read()
g = {"__name__": "sa_pop"}
sys.argv = [SA, REFROOT, REDRAW, MANIM, os.path.join(OUT, "unused")]
exec(compile(src[:src.index("\nrows = []\n")], SA, "exec"), g)  # population, copy-union and walk helpers
entries, root, mod_for, resolve_name, class_chain = (g[k] for k in ("entries", "root", "mod_for", "resolve_name",
                                                                    "class_chain"))
WRAP = {"AnimationGroup", "LaggedStart"}
ENDS = {"clear_updaters", "remove_updater", "suspend_updating"}


def nm(e):
    while isinstance(e, ast.Subscript):
        e = e.value
    if isinstance(e, ast.Name):
        return e.id
    if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        return "self." + e.attr
    return None


def fname(c):
    f = c.func
    return f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None


def scan(fn):
    starts, ends = C.defaultdict(list), C.defaultdict(list)
    for n in ast.walk(fn):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute):
            x = nm(n.func.value)
            if n.func.attr == "add_updater" and x:
                starts[x].append(n.lineno)
            if n.func.attr in ENDS and x:
                ends[x].append(n.lineno)
        if isinstance(n, ast.Attribute) and n.attr == "always" and nm(n.value):
            starts[nm(n.value)].append(n.lineno)
        if isinstance(n, ast.Call) and fname(n) == "f_always" and n.args and isinstance(n.args[0], ast.Attribute):
            x = nm(n.args[0].value)
            if x:
                starts[x].append(n.lineno)
        if isinstance(n, ast.Assign) and len(n.targets) == 1 and nm(n.targets[0]) and isinstance(n.value, ast.Call) \
                and fname(n.value) == "always_redraw":
            starts[nm(n.targets[0])].append(n.lineno)

    def live(x, line):
        a = max((v for v in starts.get(x, ()) if v < line), default=None)
        return a is not None and a > max((v for v in ends.get(x, ()) if v < line), default=-1)

    out = []
    for p in ast.walk(fn):
        if not (isinstance(p, ast.Call) and isinstance(p.func, ast.Attribute) and p.func.attr == "play"):
            continue

        def walk(n, wraps):
            if not isinstance(n, ast.Call):
                return
            f = fname(n)
            if f in ("ApplyMethod", "MoveToTarget") and n.args and wraps:
                a = n.args[0]
                x = nm(a.value) if f == "ApplyMethod" and isinstance(a, ast.Attribute) else nm(a)
                if x and live(x, p.lineno):
                    out.append({"line": p.lineno, "anim": f, "x": x, "what": ast.unparse(n)[:80],
                                "wrappers": list(wraps)})
            w = wraps + ((f,) if f in WRAP else ())
            for a in list(n.args) + [k.value for k in n.keywords]:
                walk(a.value if isinstance(a, ast.Starred) else a, w)
        for a in p.args:
            walk(a.value if isinstance(a, ast.Starred) else a, ())
    return out


rows = []
for k, _h in entries:
    key = "|".join(k)
    video, unit, scene = k
    sd = os.path.join(REFROOT, video, "source")
    m = mod_for(os.path.join(sd, unit), sd)
    if m.tree is None:
        continue
    fns = [(mm, n) for mm, c in class_chain(m, scene) for n in c.body
           if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]
    seen, todo = {id(n) for _, n in fns}, list(fns)
    while todo:
        mm, fn = todo.pop()
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Name):
                r = resolve_name(mm, n.func.id)
                if r and not isinstance(r[1], ast.ClassDef) and id(r[1]) not in seen:
                    seen.add(id(r[1]))
                    fns.append(r)
                    todo.append(r)
    for mm, fn in fns:
        for h in scan(fn):
            rows.append({"scene": key, "file": os.path.relpath(mm.path, REFROOT), "function": fn.name, **h})

with open(os.path.join(OUT, "am_follow.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({root[s] for s in sc})} [{len(sc)}] scenes, {len({(r['file'], r['line'], r['x']) for r in rs})} sites"


comps = {root["|".join(k)] for k, _ in entries}
L = [f"Population: {len(comps)} distinct scenes [{len(entries)} files] (a shape match, not a run).",
     f"ApplyMethod or MoveToTarget of a follower inside AnimationGroup/LaggedStart: {fmt(rows)}",
     "by animation: " + "; ".join(f"{a} {fmt([r for r in rows if r['anim'] == a])}"
                                  for a in ("ApplyMethod", "MoveToTarget")), ""]
for r in sorted(rows, key=lambda r: (r["scene"], r["line"])):
    v, u, c = r["scene"].split("|")
    L.append(f"- {v} {u} {c}, line {r['line']}: {r['what']} (x = {r['x']}; {', '.join(r['wrappers'])})")
open(os.path.join(OUT, "am_follow.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
