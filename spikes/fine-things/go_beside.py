"""go_beside.py SCENES HEIGHT WIDTH SPREAD SECONDS: the exact picture by paths, all of it, beside the one from cells and tiles; both alone, too"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown
from drawn import Drawn

h, wide, spread, seconds = int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4]), float(sys.argv[5])
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c)
    w, cam = h * 16 // 9, z["cam"]
    mid = z["p"].reshape(-1, 3).mean(0)
    px = 2 * float(np.median(z["r"])) / (2 * float((mid - cam["at"]) @ cam["ahead"]) * cam["tan"] / h)
    a = Drawn(b, w, h).draw(cam, kept=c.strands * min(1, px / wide), spread=spread)
    t, done = c.truth(w, h, 4096, seconds)
    e = scenes.expose(t)
    save(f"beside-{name}-{h}", np.concatenate([shown(t, e), shown(a, e)], 1), 94)
