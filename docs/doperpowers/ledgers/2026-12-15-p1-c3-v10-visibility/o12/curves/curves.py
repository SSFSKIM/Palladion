"""V11's two unheld shapes in the owner's scenes (V10, 2026-12-16): always_redraw sites whose redraw builds a plotted
curve or a surface (axes.plot, get_graph, plot_parametric_curve, ParametricFunction, FunctionGraph, Surface,
ParametricSurface, ImplicitFunction), and of those, the ones a play animates (directly or through a group holding the
object) while the same play moves a ValueTracker (`t.animate...`, `t.set_value`/`increment_value` inside the play,
or an `UpdateFromAlphaFunc`/`ApplyMethod` on it). A shape match over P1's core scenes; redraw.py's walk, verbatim.

    <pinned venv>/bin/python -I curves.py REFROOT scenes.json copies.json redraw.py OUTDIR
"""
import ast
import collections as C
import json
import os
import sys

REFROOT, SCENES, COPIES, REDRAW, OUTDIR = sys.argv[1:6]
os.makedirs(OUTDIR, exist_ok=True)
src_tree = ast.parse(open(REDRAW).read())
ns = {"__name__": "redraw"}
for n in src_tree.body:
    if isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "scenes" for t in n.targets):
        break
    if isinstance(n, ast.Assign) and isinstance(n.value, ast.Subscript) and "argv" in ast.unparse(n.value):
        continue
    if isinstance(n, ast.Expr) and "makedirs" in ast.unparse(n):
        continue
    exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
CURVE = ("plot", "get_graph", "plot_parametric_curve", "get_parametric_curve", "plot_polar_graph", "ParametricFunction",
         "FunctionGraph", "Surface", "ParametricSurface", "ImplicitFunction", "plot_implicit_curve")
SURF = ("Surface", "ParametricSurface")


def trackers(fn):
    out = set()
    for n in ast.walk(fn):
        if isinstance(n, ast.Assign) and isinstance(n.value, ast.Call) and isinstance(n.value.func, ast.Name) and \
                n.value.func.id in ("ValueTracker", "ComplexValueTracker"):
            x = ns["root_name"](n.targets[0]) if not isinstance(n.targets[0], ast.Attribute) else n.targets[0].attr
            if x:
                out.add(x)
    return out


def moves_tracker(play, tr):
    for n in ast.walk(play):
        if isinstance(n, ast.Attribute) and n.attr in ("animate", "set_value", "increment_value"):
            r = n.value
            nm = r.id if isinstance(r, ast.Name) else r.attr if isinstance(r, ast.Attribute) else None
            if nm in tr:
                return True
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id in (
                "UpdateFromAlphaFunc", "UpdateFromFunc", "ApplyMethod") and n.args:
            r = n.args[0]
            nm = r.id if isinstance(r, ast.Name) else r.attr if isinstance(r, ast.Attribute) else None
            if nm in tr or (isinstance(r, ast.Attribute) and isinstance(r.value, ast.Name) and r.value.id in tr):
                return True
    return False


scenes = json.load(open(SCENES))["default"]
kept = {tuple(x) for x in json.load(open(COPIES))["kept"]}
rows = []
for key in sorted(scenes):
    video, unit, scene = key.split("|")
    src = os.path.join(REFROOT, video, "source")
    m = ns["mod_for"](os.path.join(src, unit), src)
    if m.tree is None:
        continue
    chain = ns["class_chain"](m, scene)
    fns = [(mm, n) for mm, c in chain for n in c.body if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]
    seen, todo = {id(n) for _, n in fns}, list(fns)
    while todo:
        mm, fn = todo.pop()
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Name):
                r = ns["resolve_name"](mm, n.func.id)
                if r and not isinstance(r[1], ast.ClassDef) and id(r[1]) not in seen:
                    seen.add(id(r[1]))
                    fns.append(r)
                    todo.append(r)
    for mm, fn in fns:
        for n in ast.walk(fn):
            if not (ns["is_redraw_call"](n) and n.args):
                continue
            r = ns["resolve_fn"](mm, chain, n, n.args[0])
            if r[0] is None:
                continue
            rets = ns["returned"](r[1]) if isinstance(r[1], (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)) else []
            shape = " | ".join(sorted({ns["shape_of"](e, r[1], r[0]) for e in rets}))
            body = ast.unparse(r[1])
            kind = "surface" if any(s in shape or s + "(" in body for s in SURF) else \
                "curve" if any(c in shape or ("." + c + "(" in body or c + "(" in body) for c in CURVE) else None
            if kind is None:
                continue
            name = ns["bound_name"](n)
            encl = next((e for e in ns["enclosing_fns"](n) if isinstance(e, (ast.FunctionDef, ast.AsyncFunctionDef))), fn)
            holders = ns["groups_holding"](encl, name) if name else set()
            tr = trackers(encl) | trackers(fn)
            played, moving = [], []
            for _, p in ns["plays_of"]([encl]):
                a = []
                for x in p.args:
                    a += ns["anim_names"](x, holders)
                if a:
                    played.append((p.lineno, a))
                    if moves_tracker(p, tr):
                        moving.append((p.lineno, a))
            rows.append({"scene": key, "distinct": (video, unit, scene) in kept, "file": os.path.relpath(mm.path, src),
                         "line": n.lineno, "kind": kind, "shape": shape, "bound": name, "played": played,
                         "played_while_tracker_moves": moving})

with open(os.path.join(OUTDIR, "curves.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({s for s in sc if tuple(s.split('|')) in kept})} [{len(sc)}] scenes, " \
           f"{sum(1 for r in rs if r['distinct'])} [{len(rs)}] sites"


L = ["# V11's unheld shapes: always_redraw curves and surfaces under their own play while a tracker moves "
     "(a shape match)", "", "| kind | always_redraw sites | played by a play naming the object | that play also moves a "
     "tracker |", "|---|---|---|---|"]
for k in ("curve", "surface"):
    rk = [r for r in rows if r["kind"] == k]
    L.append(f"| {k} | {fmt(rk)} | {fmt([r for r in rk if r['played']])} | "
             f"{fmt([r for r in rk if r['played_while_tracker_moves']])} |")
an = C.Counter(a for r in rows for _, aa in r["played_while_tracker_moves"] for a in aa)
L += ["", "Animations in those plays: " + ", ".join(f"{a} {n}" for a, n in an.most_common()), "",
      "| scene | file | line | kind | shape | plays (line: animations) |", "|---|---|---|---|---|---|"]
for r in rows:
    if r["played_while_tracker_moves"] and r["distinct"]:
        L.append(f"| {r['scene'].split('|')[0]} {r['scene'].split('|')[2]} | {r['file']} | {r['line']} | {r['kind']} | "
                 f"{r['shape']} | {r['played_while_tracker_moves']} |")
open(os.path.join(OUTDIR, "curves.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
