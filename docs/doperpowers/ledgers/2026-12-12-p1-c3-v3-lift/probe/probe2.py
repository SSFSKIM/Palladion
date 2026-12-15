import json, subprocess, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
E = __import__("palladion.timeline.solve", fromlist=["tool"]).tool()  # pld-ir as the solve finds it
tmp = Path(tempfile.mkdtemp(prefix="srprobe"))
def snaps(s, frames):
    (tmp / "s.wire").write_bytes(s.to_wire())
    subprocess.run([E, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], check=True, capture_output=True)
    out = []
    for f in frames:
        snap = json.loads(subprocess.run([E, "snapshot", str(tmp / "s.pldn"), "--frame", str(f)], capture_output=True, text=True).stdout)
        out.append([d for st in snap["overlay"]["steps"] for d in st.get("draws", [])])
    return out
def run(make, added):
    s = TL.Scene(fps=30); b = P.Circle().shift(3 * P.RIGHT); s.add(b)
    anim, src = make()
    if added: s.add(src)
    s.timeline = TL.Sequential(anim, b.animate.shift(P.UP))
    return snaps(s, [1, 15, 29, 45])
def tms_full():
    src = P.VGroup(P.Square(), P.Circle().shift(P.LEFT)); return P.TransformMatchingShapes(src, P.VGroup(P.Square().shift(P.DOWN), P.Circle().shift(P.UP))), src
def tms_part():
    src = P.VGroup(P.Square(), P.Circle().shift(P.LEFT)); return P.TransformMatchingShapes(src, P.VGroup(P.Square().shift(P.DOWN), P.Star())), src
def ft():
    src = P.Square(); return P.FadeTransform(src, P.Triangle()), src
for name, mk in [("TMS all matched", tms_full), ("TMS one unmatched", tms_part), ("FadeTransform", ft)]:
    a, b = run(mk, False), run(mk, True)
    print(name, "counts never/added", [len(x) for x in a], [len(x) for x in b], "equal frames", [x == y for x, y in zip(a, b)])
a, b = run(tms_full, False), run(tms_full, True)
import pprint
print(sorted(a[1][0].keys()))
for x, y in zip(a[1], b[1]):
    diff = {k: (str(x.get(k))[:80], str(y.get(k))[:80]) for k in set(x) | set(y) if x.get(k) != y.get(k)}
    print(diff)
def strip(fr): return [{k: v for k, v in d.items() if k != "entity"} for d in fr]
print("TMS all matched, equal but entity ids, per frame:", [strip(x) == strip(y) for x, y in zip(a, b)])
