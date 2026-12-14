import json, subprocess, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
from palladion.animation.add import Add
E = __import__("palladion.timeline.solve", fromlist=["tool"]).tool()  # pld-ir as the solve finds it
tmp = Path(tempfile.mkdtemp(prefix="srrem"))
def snaps(s, frames):
    (tmp / "s.wire").write_bytes(s.to_wire())
    subprocess.run([E, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], check=True, capture_output=True)
    out = []
    for f in frames:
        snap = json.loads(subprocess.run([E, "snapshot", str(tmp / "s.pldn"), "--frame", str(f)], capture_output=True, text=True).stdout)
        out.append([{k: v for k, v in d.items() if k != "entity"} for st in snap["overlay"]["steps"] for d in st.get("draws", [])])
    return out
def mk(form):
    s = TL.Scene(fps=30); b = P.Circle().shift(3 * P.RIGHT); a = P.Square(); s.add(b)
    w = TL.Wait(1)
    if form == "add_before": s.timeline = TL.Sequential(w, Add(a), P.FadeOut(a), b.animate.shift(P.UP))
    if form == "silent": s.timeline = TL.Sequential(w, P.FadeOut(a), b.animate.shift(P.UP))
    if form == "fadein_first": s.timeline = TL.Sequential(w, P.FadeIn(a), P.FadeOut(a), b.animate.shift(P.UP))
    return s
F = [15, 31, 45, 59, 75]
base = snaps(mk("add_before"), F)
print("add_before draw counts", [len(x) for x in base])
print("silent counts", [len(x) for x in snaps(mk("silent"), F)])
print("fadein_first counts", [len(x) for x in snaps(mk("fadein_first"), F)])
