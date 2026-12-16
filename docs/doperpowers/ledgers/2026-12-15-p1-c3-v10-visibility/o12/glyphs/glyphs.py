"""Glyph-to-glyph morphs in the owner's scenes (V10 for C3, 2026-12-16): a shape match. A played Transform,
ReplacementTransform, TransformMatchingTex or TransformMatchingShapes (TransformFromCopy counted apart) whose source
and target are both text objects (Tex, MathTex, Text, MarkupText, DecimalNumber, Integer, ...: bound to one in the
same function, built inline, returned by an author helper that builds one, or a `.copy()` of one) or parts of one
(`x[i]`, `x[i:j]`, a name bound to such a part). Split by whole (both operands whole objects) or indexed (either is a
part), and by P1's census verdict for the scene (a mirror at b60c79f4b).

    <pinned venv>/bin/python -I glyphs.py REFROOT scenes.json copies.json redraw.py OUTDIR
"""
import ast
import collections as C
import json
import os
import sys

REFROOT, SCENES, COPIES, REDRAW, OUTDIR = sys.argv[1:6]
os.makedirs(OUTDIR, exist_ok=True)
ns = {"__name__": "redraw"}
for n in ast.parse(open(REDRAW).read()).body:
    if isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "scenes" for t in n.targets):
        break
    if isinstance(n, ast.Assign) and "argv" in ast.unparse(n.value) or isinstance(n, ast.Expr) and "makedirs" in ast.unparse(n):
        continue
    exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
TEXT = {"Tex", "MathTex", "Text", "MarkupText", "DecimalNumber", "Integer", "SingleStringMathTex", "Variable",
        "Title", "Paragraph", "BulletedList"}
MORPH = {"Transform", "ReplacementTransform", "TransformMatchingTex", "TransformMatchingShapes", "TransformFromCopy"}


def text_ctor(e, fn, m):
    s = ns["shape_of"](e, fn, m)
    return any(t == s.split("(")[0].split(".")[0] or s.startswith(t + " ") for t in TEXT) if s else False


def operand(e, kinds, parts, fn, m):
    """'whole' / 'indexed' / None for a morph operand."""
    while isinstance(e, ast.Call) and isinstance(e.func, ast.Attribute) and e.func.attr in (
            "copy", "set_color", "scale", "move_to", "next_to", "shift", "set_opacity", "to_edge", "align_to"):
        e = e.func.value
    if isinstance(e, ast.Subscript):
        base = e.value
        while isinstance(base, ast.Subscript):
            base = base.value
        nm = ns["root_name"](base) if not isinstance(base, ast.Attribute) else base.attr
        return "indexed" if nm in kinds else None
    if isinstance(e, ast.Name):
        if e.id in parts:
            return "indexed"
        return "whole" if e.id in kinds else None
    if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        return "whole" if e.attr in kinds else ("indexed" if e.attr in parts else None)
    if isinstance(e, ast.Call):
        return "whole" if text_ctor(e, fn, m) else None
    return None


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
    # text names: bound to a text object anywhere in the scene's functions (self.x included), and parts of them
    kinds, parts = set(), set()
    for _ in range(2):
        for mm, fn in fns:
            for n in ast.walk(fn):
                if isinstance(n, ast.Assign) and len(n.targets) == 1:
                    t = n.targets[0]
                    nm = t.id if isinstance(t, ast.Name) else t.attr if isinstance(t, ast.Attribute) else None
                    if not nm:
                        continue
                    v = n.value
                    if isinstance(v, ast.Call) and text_ctor(v, fn, mm):
                        kinds.add(nm)
                    elif isinstance(v, ast.Subscript) and operand(v, kinds, parts, fn, mm):
                        parts.add(nm)
                    elif isinstance(v, ast.Call) and isinstance(v.func, ast.Attribute) and v.func.attr == "copy" and \
                            operand(v.func.value, kinds, parts, fn, mm) == "whole":
                        kinds.add(nm)
    for mm, fn in fns:
        for n in ast.walk(fn):
            if not (isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id in MORPH and len(n.args) >= 2):
                continue
            a, b = operand(n.args[0], kinds, parts, fn, mm), operand(n.args[1], kinds, parts, fn, mm)
            if a and b:
                rows.append({"scene": key, "file": os.path.relpath(mm.path, src), "line": n.lineno, "anim": n.func.id,
                             "form": "indexed" if "indexed" in (a, b) else "whole",
                             "verdict": scenes[key]["verdict"], "first": scenes[key]["first"]})

with open(os.path.join(OUTDIR, "glyphs.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({s for s in sc if tuple(s.split('|')) in kept})} [{len(sc)}]"


main4 = [r for r in rows if r["anim"] != "TransformFromCopy"]
L = ["# Glyph-to-glyph morphs in the owner's scenes (a shape match)", "",
     f"Population: P1's core scenes, {len(kept)} distinct [{len(scenes)} files]. Counts are scenes, distinct [files].", "",
     "| | whole | indexed | either |", "|---|---|---|---|"]
for v in ("builds", "refused", "release-error"):
    rv = [r for r in main4 if r["verdict"] == v]
    L.append(f"| P1 verdict {v} | {fmt([r for r in rv if r['form'] == 'whole'])} | "
             f"{fmt([r for r in rv if r['form'] == 'indexed'])} | {fmt(rv)} |")
L.append(f"| all | {fmt([r for r in main4 if r['form'] == 'whole'])} | {fmt([r for r in main4 if r['form'] == 'indexed'])}"
         f" | {fmt(main4)} |")
L += ["", "By animation (scenes): " + ", ".join(f"{a} {fmt([r for r in rows if r['anim'] == a])}" for a in sorted(MORPH)),
      "", "First refusal of the scenes with a glyph morph (P1, default clock): " + ", ".join(
          f"{k} {fmt([r for r in main4 if r['first'] == k])}" for k, _ in C.Counter(
              r["first"] for r in {r['scene']: r for r in main4}.values()).most_common(8))]
open(os.path.join(OUTDIR, "glyphs.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
