"""go_light.py SCENES [across] [rounds] [height]: strands found exactly and lit by the cells, beside the exact picture"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown
from measure import beside

# rounds 0: from large cells to small ones
across, rounds, h = (int(x) for x in (sys.argv[2:5] + ["160", "6", "540"][len(sys.argv) - 2:]))


for name in sys.argv[1].split(","):
    if name.endswith(".evenly"):
        c = Card(scenes.make(name)).structure()
        for n in ((rounds,) if rounds else (0,)):
            a = (Body(c, across, n) if n else Body.nested(c, across)).seen(scenes.width(name, h), h, 8, 7)
            v = (a[..., 1] / np.maximum(a[..., 3], 1e-9))[a[..., 3] > .5]
            print(f"{name}, {n} rounds: 1 is {v.mean():.3f}, 5 and 95% {np.percentile(v, 5):.3f} {np.percentile(v, 95):.3f}", flush=True)
        continue
    c = Card(scenes.make(name)).structure()
    w = scenes.width(name, h)
    b = None
    for mode, which, n in (("first", 5, rounds), ("second", 7, 1), ("third", 7, 2), ("strands", 7, rounds)):
        f = OUT / f"truth-{name}-{h}-{mode}.npz"
        if not f.exists():
            continue
        if b is None or b.rounds != n:
            b = Body(c, across, n) if n else Body.nested(c, across)
            b.rounds = n
        a = b.seen(w, h, 16, which)
        if mode == "first":
            print(f"{name}, lamps in 16 places: {beside(b.seen(w, h, 16, which, lampPlaces=4), np.load(f)['light'])}")
        z = np.load(f)["light"]
        print(f"{name}, {mode}: {beside(a, z)}", flush=True)
        if mode == "strands":
            e = scenes.expose(z)
            save(f"cells-{name}-{h}", np.concatenate([shown(z, e), shown(a, e)], 1))
