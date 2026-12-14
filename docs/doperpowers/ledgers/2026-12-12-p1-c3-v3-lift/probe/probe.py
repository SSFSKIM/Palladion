import json, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
E = __import__("palladion.timeline.solve", fromlist=["tool"]).tool()  # pld-ir as the solve finds it
tmp = Path(tempfile.mkdtemp(prefix="srprobe"))

def draws(s, frames):
    try:
        w = s.to_wire()
    except Exception as e:
        return f"refused {type(e).__name__}: {str(e)[:160]}"
    (tmp / "s.wire").write_bytes(w)
    r = subprocess.run([E, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], capture_output=True, text=True)
    if r.returncode:
        return "rejected " + r.stderr[:200]
    out = []
    for f in frames:
        snap = json.loads(subprocess.run([E, "snapshot", str(tmp / "s.pldn"), "--frame", str(f)], capture_output=True, text=True).stdout)
        out.append(sum(len(st.get("draws", [])) for st in snap["overlay"]["steps"]))
    return out

def scene(build):
    s = TL.Scene(fps=30)
    b = P.Circle().shift(3 * P.RIGHT)
    s.add(b)
    s.timeline = TL.Sequential(build(), b.animate.shift(P.UP))
    return s

cases = {
  "FadeOut never added": lambda: P.FadeOut(P.Square()),
  "FadeOut added": None,
  "FadeTransform src never, tgt never": lambda: P.FadeTransform(P.Square(), P.Triangle()),
  "TMS src never (matched+unmatched)": lambda: P.TransformMatchingShapes(P.VGroup(P.Square(), P.Circle().shift(P.LEFT)), P.VGroup(P.Square().shift(P.DOWN), P.Star())),
  "FadeTransformPieces src never": lambda: P.FadeTransformPieces(P.VGroup(P.Square(), P.Circle()), P.VGroup(P.Triangle(), P.Star())),
  "Uncreate never added": lambda: P.Uncreate(P.Square()),
  "ShrinkToCenter never added": lambda: P.ShrinkToCenter(P.Square()),
}
for name, mk in cases.items():
    if mk is None:
        s = TL.Scene(fps=30); b = P.Circle().shift(3 * P.RIGHT); a = P.Square(); s.add(b, a)
        s.timeline = TL.Sequential(P.FadeOut(a), b.animate.shift(P.UP))
    else:
        s = scene(mk)
    print(name, "->", draws(s, [1, 15, 29, 45]))
