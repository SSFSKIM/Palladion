"""go_grain.py SCENES HEIGHT SECONDS WIDTH:SPREAD,...: how much detail of each size the picture has against the exact one; first light alone and all of it"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown
from drawn import Drawn
from measure import alike, beside, grain

h, seconds = int(sys.argv[2]), float(sys.argv[3])
wides = [tuple(float(y) for y in x.split(":")) for x in sys.argv[4].split(",")]
say = lambda v: " ".join(f"{x:.3f}" for x in v)
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c, 80)
    w = h * 16 // 9
    for what, part, which in (("first light", 5, 5), ("all light", 4, 7)):
        p, n = c.truth(w, h, 4096, seconds, part=part)
        q, m = c.truth(w, h, 4096, seconds, seed=1 << 20, part=part)
        t = (p + q) / 2
        print(f"{name}, {what}: exact, grain by 1 2 4 8 px {say(grain(p, q))}", flush=True)
        rows = [t]
        for sharp in (0., 1.):
            b.sharp = sharp
            a = b.seen(w, h, 48, which)
            print(f"   lit by cells, near shadows {'as rays' if sharp else 'smooth'}: {say(grain(a))}, alike {say(alike(a, t))}; {beside(a, t)}", flush=True)
            rows.append(a)
        e = scenes.expose(t)
        save(f"grain-{name}-{h}-{what.split()[0]}", np.concatenate([shown(x, e) for x in rows], 1), 94)
