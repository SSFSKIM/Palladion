"""Glyph-to-glyph morphs over the whole owner set (V10 for C3, 2026-12-16): a shape match. A played Transform,
ReplacementTransform, TransformMatchingTex or TransformMatchingShapes (TransformFromCopy counted apart) whose source
and target are both text objects (Tex, MathTex, Text, MarkupText, DecimalNumber, Integer, ...: bound to one in the
same function, built inline, returned by an author helper that builds one, or a `.copy()` of one) or parts of one
(`x[i]`, `x[i:j]`, a name bound to such a part). Split by whole (both operands whole objects) or indexed (either is a
part), and by P1's census verdict for the scene (a mirror at b60c79f4b).

Population: threed.py's (every class defining construct in every .py file under each INDEX.md video's source/,
media/ skipped; distinct scenes the union of copies.py's rules (i) and (ii); a distinct scene matches when any of
its copies does). Verdict: P1's census (a mirror at b60c79f4b) where it covers the scene (its 557 updater-scene
files); no other scene has a measured verdict.

    <pinned venv>/bin/python -I glyphs_all.py REFROOT scenes.json redraw.py OUTDIR
"""
import ast
import collections as C
import json
import os
import sys

REFROOT, SCENES, REDRAW, OUTDIR = sys.argv[1:5]
import hashlib
import re
os.makedirs(OUTDIR, exist_ok=True)
ns = {"__name__": "redraw"}
for n in ast.parse(open(REDRAW).read()).body:
    if isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "scenes" for t in n.targets):
        break
    if isinstance(n, ast.Assign) and "argv" in ast.unparse(n.value) or isinstance(n, ast.Expr) and "makedirs" in ast.unparse(n):
        continue
    exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
_shape_of = ns["shape_of"]


def _guarded_shape_of(e, fn, m=None, depth=0):  # a name rebound from itself (x = x.copy()) recurses without end
    return "?" if depth > 8 else _shape_of(e, fn, m, depth)


ns["shape_of"] = _guarded_shape_of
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




def scan_scene(key, verdict):
    rows = []
    video, unit, scene = key.split("|")
    src = os.path.join(REFROOT, video, "source")
    m = ns["mod_for"](os.path.join(src, unit), src)
    if m.tree is None:
        return rows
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
                             "verdict": verdict})

    return rows

names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", open(os.path.join(REFROOT, "INDEX.md")).read(), re.M)))


def bname(b):
    return b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None


entries, unparsed, nfiles = [], 0, 0
for v in names:
    sd = os.path.join(REFROOT, v, "source")
    if not os.path.isdir(sd):
        continue
    for dp, dns, fns in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in os.path.relpath(dp, sd).split(os.sep):
            continue
        for fn in sorted(fns):
            if not fn.endswith(".py"):
                continue
            p = os.path.join(dp, fn)
            u = os.path.relpath(p, sd)
            try:
                text = open(p, errors="replace").read()
                tree = ast.parse(text)
            except Exception:  # noqa: BLE001
                unparsed += 1
                continue
            nfiles += 1
            cls = {n.name: n for n in ast.walk(tree) if isinstance(n, ast.ClassDef)}

            def chain(n, seen=()):
                out = [n]
                for b in n.bases:
                    nm = bname(b)
                    if nm in cls and nm not in seen and cls[nm] is not n:
                        out += chain(cls[nm], seen + (n.name,))
                return out
            for n in cls.values():
                ch = chain(n)
                if not any(isinstance(f, (ast.FunctionDef, ast.AsyncFunctionDef)) and f.name == "construct"
                           for c in ch for f in c.body):
                    continue
                bases = {bname(b) for c in ch for b in c.bases}
                srcs = [ast.get_source_segment(text, c) or "" for c in ch]
                body = "\n".join(srcs)
                calls = {x.func.attr if isinstance(x.func, ast.Attribute) else x.func.id if isinstance(x.func, ast.Name) else None
                         for c in ch for x in ast.walk(c) if isinstance(x, ast.Call)}
                idents = {x.id for c in ch for x in ast.walk(c) if isinstance(x, ast.Name)} | \
                         {x.attr for c in ch for x in ast.walk(c) if isinstance(x, ast.Attribute)}
                m = {}
                h = hashlib.sha256(re.sub(r"\s+", " ", ast.get_source_segment(text, n) or "").strip().encode()).hexdigest()
                entries.append(((v, u, n.name), h, m))
par = {e[0]: e[0] for e in entries}


def find(x):
    while par[x] != x:
        par[x] = par[par[x]]
        x = par[x]
    return x


by_src, by_vs = C.defaultdict(list), C.defaultdict(list)
for k, h, _ in entries:
    by_src[h].append(k)
    by_vs[(k[0], k[2])].append(k)
for g in by_src.values():
    for a in g[1:]:
        par[find(a)] = find(g[0])
pk = lambda u: "patch/" in u or "repair/" in u  # noqa: E731
for g in by_vs.values():
    for a in g:
        for b in g:
            if a < b and (pk(a[1]) != pk(b[1])):
                par[find(a)] = find(b)

comps = C.defaultdict(list)
for k, _, _ in entries:
    comps[find(k)].append(k)
p1 = json.load(open(SCENES))["default"]
rows = []
for k, _, _ in entries:
    key = "|".join(k)
    v = p1[key]["verdict"] if key in p1 else "not in P1's census"
    rows += scan_scene(key, v)
with open(os.path.join(OUTDIR, "glyphs_all.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")
root = {"|".join(k): "|".join(find(k)) for k, _, _ in entries}


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({root[s] for s in sc})} [{len(sc)}]"


main4 = [r for r in rows if r["anim"] != "TransformFromCopy"]
L = ["# Glyph-to-glyph morphs over the whole owner set (a shape match)", "",
     f"Population: {len(comps)} distinct scenes [{len(entries)} entries], every class defining construct. Counts are "
     "scenes, distinct [files]. Animations: ReplacementTransform, TransformMatchingTex, Transform, "
     "TransformMatchingShapes, TransformFromCopy.", "",
     "| verdict (P1's mirror where it covers the scene) | whole | indexed | either |", "|---|---|---|---|"]
for v in ("builds", "refused", "release-error", "not in P1's census"):
    rv = [r for r in rows if r["verdict"] == v]
    L.append(f"| {v} | {fmt([r for r in rv if r['form'] == 'whole'])} | {fmt([r for r in rv if r['form'] == 'indexed'])}"
             f" | {fmt(rv)} |")
L.append(f"| all | {fmt([r for r in rows if r['form'] == 'whole'])} | {fmt([r for r in rows if r['form'] == 'indexed'])}"
         f" | {fmt(rows)} |")
L += ["", "Without TransformFromCopy: " + fmt(main4) + "; by animation (scenes): " + ", ".join(
    f"{a} {fmt([r for r in rows if r['anim'] == a])}" for a in sorted(MORPH)),
      "", "A distinct scene is counted once, in every row any of its copies reaches (a scene with whole and indexed "
      "morphs is in both columns)."]
open(os.path.join(OUTDIR, "glyphs_all.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
