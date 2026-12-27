"""go_grain.py SCENES HEIGHT SECONDS WIDTH:SPREAD,...: how much detail of each size the picture has against the exact one; first light alone and all of it"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown
from drawn import Drawn
from measure import alike, beside, grain

h, seconds = int(sys.argv[2]), float(sys.argv[3])
only = sys.argv[5:]  # first or all
wides = [tuple(float(y) for y in x.split(":")) for x in sys.argv[4].split(",")]
say = lambda v: " ".join(f"{x:.3f}" for x in v)
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c, 80)
    w = h * 16 // 9
    for what, part, which, most in (("first light", 5, 5, 0), ("all light", 4, 7, 200)):
        if only and what.split()[0] not in only:
            continue
        p, n = c.truth(w, h, 4096, seconds, part=part, most=most)
        q, m = c.truth(w, h, 4096, seconds, seed=1 << 20, part=part, most=most)
        t = (p + q) / 2
        print(f"{name}, {what}: exact, grain by 1 2 4 8 px {say(grain(p, q))}", flush=True)
        rows = [t]
        for sharp in (0., 1., 2.):
            b.sharp = min(sharp, 1.)
            a = b.seen(w, h, 48, which + (16 if sharp == 2 else 0), lampPlaces=4 if sharp == 2 else 1)
            print(f"   lit by cells, near shadows {('smooth', 'as rays', 'as rays, by the place across a strand')[int(sharp)]}: {say(grain(a))}, alike {say(alike(a, t))}; {beside(a, t)}", flush=True)
            rows.append(a)
        if which == 7:
            cam, mid = z["cam"], z["p"].reshape(-1, 3).mean(0)
            px = 2 * float(np.median(z["r"])) / (2 * float((mid - cam["at"]) @ cam["ahead"]) * cam["tan"] / h)
            d = Drawn(b, w, h)
            for wide, spread in wides:
                a = d.draw(cam, kept=c.strands * min(1, px / wide), spread=spread, solids=False)
                print(f"   drawn, a strand {px:.2f} px at least {wide:.2f} over {spread}: {say(grain(a))}, alike {say(alike(a, t))}; {beside(a, t)}", flush=True)
                rows.append(a)
        e = scenes.expose(t)
        save(f"grain-{name}-{h}-{what.split()[0]}", np.concatenate([shown(x, e) for x in rows], 1), 94)
