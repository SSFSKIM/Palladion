"""go_light.py SCENES [across] [rounds] [height]: strands found exactly and lit by the cells, beside the exact picture"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown

# rounds 0: from large cells to small ones
across, rounds, h = (int(x) for x in (sys.argv[2:5] + ["160", "6", "540"][len(sys.argv) - 2:]))


def beside(a, z, cell=12):
    """of light a held against the exact z, over squares of so many pixels that strands cover well"""
    H, W = z.shape[0] // cell * cell, z.shape[1] // cell * cell
    f = lambda x: x[:H, :W].reshape(H // cell, cell, W // cell, cell, -1).mean((1, 3))
    m = f(z[..., 3:])[..., 0] > .3
    p, q = f(a[..., :3])[m] @ [.2627, .6780, .0593], f(z[..., :3])[m] @ [.2627, .6780, .0593]
    r = p / np.maximum(q, 1e-9)
    return f"sum {p.sum() / q.sum():.3f}, rms over the mean {np.sqrt(((p - q) ** 2).mean()) / q.mean():.3f}, ratio's 5, 50, 95% {np.percentile(r, 5):.2f} {np.percentile(r, 50):.2f} {np.percentile(r, 95):.2f}"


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
