"""go_trial.py SCENES: the trial's own picture of a body (body.py, drawn.py) beside the exact one that go_engine.py kept: is what differs the engine's or the method's?"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card
from drawn import Drawn
from measure import beside, grain

h, w, wide = 540, 960, .12
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c)
    cam = z["cam"]
    px = 2 * float(np.median(z["r"])) / (2 * float((z["p"].reshape(-1, 3).mean(0) - cam["at"]) @ cam["ahead"]) * cam["tan"] / h)
    a = Drawn(b, w, h).draw(cam, kept=c.strands * min(1, px / wide), spread=0).astype(float)
    t = np.load(OUT / f"truth-{name}-{h}-whole.npz")
    hair, t = t["strands"].astype(float), t["light"].astype(float)
    on = hair > .97
    print(name, "a strand is", round(px, 3), "px; whole light where strands cover: trial", np.round(a[on][:, :3].mean(0), 4), "exact", np.round(t[on][:, :3].mean(0), 4), "trial covers", round(float(a[on][:, 3].mean()), 4))
    print("  strands, squares of 12 px:", beside(np.concatenate([a[..., :3], hair[..., None]], -1), np.concatenate([t[..., :3], hair[..., None]], -1)))
