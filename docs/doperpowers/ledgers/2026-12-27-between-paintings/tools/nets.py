"""What two whole paintings on nets cost a frame: nets.py out.wire plain|nets|pieces. A trial's scene, not kept."""
import sys, numpy as np
from pathlib import Path
import palladion as P
out, how = sys.argv[1:]; H = Path(__file__).parent
s = P.Scene(fps=60, background="#201410"); W = 8 * 1024 / 864; t = P.ValueTracker(0)
def one(name, over):
    if how == "plain": return P.ImageMobject(np.load(H / name), height=8).set_opacity(1 - over * .5)
    cuts = [(0, 0, 1024, 864)] if how == "nets" else [(int(x), int(y), 256, 288) for y in range(0, 864, 288) for x in range(0, 1024, 256)]
    rig = P.Rig(joints={f"j{k}": (0, 4 - 2 * k) for k in range(5)}, chains={"back": " ".join(f"j{k}" for k in range(5))})
    for x, y, w, h in cuts:
        part = P.ImageMobject(np.load(H / name)[y:y + h, x:x + w].copy(), height=8 * h / 864).shift(((x + w / 2) / 1024 * W - W / 2, 4 - (y + h / 2) / 108, 0)); rig.add(part, on="back")
    return rig.set_opacity(1 - over * .5) if over else rig
a, b = one("a.npy", 0), one("b.npy", 1); s.add(a, b)
if how == "plain": s.play(a.animate.shift(.1 * P.RIGHT), b.animate.shift(.1 * P.LEFT))
else: s.play(P.Act(a, {1: {"j1": .1, "j2": -.12, "j3": .08}}), P.Act(b, {1: {"j1": -.1, "j2": .1, "j3": .1}}))
open(out, "wb").write(s.to_wire()); print(how, len(open(out, "rb").read()))
