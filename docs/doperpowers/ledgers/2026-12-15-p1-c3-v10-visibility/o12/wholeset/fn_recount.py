"""V5's recount of fn_all.jsonl under the built rule (K1, 2026-12-16): no new scan.

Refused: the tracker moves in the play, or the leaf is Write/Unwrite, the Transform family or `.animate.become`, or
`.animate.rotate`. Admitted: everything else. Also: FadeIn/FadeOut sites whose play or animation passes
suspend_mobject_updating=False, and those reached through a group.

    python3 fn_recount.py FN_ALL.py REFROOT REDRAW.py MANIM_PKG_DIR FN_OUT_DIR
"""
import ast
import json
import os
import sys
import tempfile

FN, REFROOT, REDRAW, MANIM, OUT = sys.argv[1:6]
src = open(FN).read()
g = {"__name__": "fn_pop"}
sys.argv = [FN, REFROOT, REDRAW, MANIM, tempfile.mkdtemp()]
exec(compile(src[:src.index("\nrows = []\n")], FN, "exec"), g)  # population and copy-union, as fn_all.py has them
root = g["root"]
F = [json.loads(x) for x in open(os.path.join(OUT, "fn_all.jsonl"))]
TF = {"Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces",
      "TransformMatchingShapes", "TransformMatchingTex", "ClockwiseTransform", "CounterclockwiseTransform",
      "MoveToTarget"}


def refused(r):
    a = r["anim"]
    return r["tracker_moves"] or a in ("Write", "Unwrite") or a in TF or a in (".animate.become", ".animate.rotate")


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({root[s] for s in sc})} [{len(sc)}] scenes, {len(rs)} sites"


R = [r for r in F if refused(r)]
A = [r for r in F if not refused(r)]
print("all:", fmt(F))
print("refused:", fmt(R))
print("admitted:", fmt(A))
for r in sorted(R, key=lambda r: (r["scene"], r["line"])):
    v, u, c = r["scene"].split("|")
    why = "tracker moves" if r["tracker_moves"] else r["anim"]
    print(f"  {v}\t{u}\t{c}\tline {r['line']}\t{r['anim']} on {r['number']} ({r['via']})\t{why}")

trees = {}


def play_at(path, line):
    if path not in trees:
        trees[path] = ast.parse(open(os.path.join(REFROOT, path), errors="replace").read())
    for n in ast.walk(trees[path]):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "play" and \
                n.lineno == line:
            return n
    return None


fades = [r for r in F if r["anim"] in ("FadeIn", "FadeOut")]
nosusp, missing = [], 0
for r in fades:
    p = play_at(r["file"], r["line"])
    if p is None:
        missing += 1
        continue
    if any(isinstance(k, ast.keyword) and k.arg == "suspend_mobject_updating" and
           not (isinstance(k.value, ast.Constant) and k.value.value is True) for k in ast.walk(p)):
        nosusp.append(r)
print("FadeIn/FadeOut:", fmt(fades), f"(play not found at its line: {missing})")
print("  with suspend_mobject_updating not True:", fmt(nosusp))
print("  through a group:", fmt([r for r in fades if r["via"] != "direct"]))
print("  of those, refused anyway:", fmt([r for r in fades if refused(r) and r["via"] != "direct"]))
