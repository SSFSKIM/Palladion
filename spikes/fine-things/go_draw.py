"""go_draw.py SCENES HEIGHT WIDTH[:SPREAD],...: a body drawn in tiles, each strand WIDTH pixels wide at the least, beside the same strands found by rays; and times"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown
from drawn import Drawn

Y = np.array([.2627, .6780, .0593])
h, widths = int(sys.argv[2]), [tuple(float(y) for y in (x + ":0:1").split(":")[:3]) for x in sys.argv[3].split(",")]
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c)
    w = h * 16 // 9
    cam = z["cam"]
    mid = z["p"].reshape(-1, 3).mean(0)
    wide = 2 * float(np.median(z["r"])) / (2 * float((mid - cam["at"]) @ cam["ahead"]) * cam["tan"] / h)
    full = b.seen(w, h, 48)
    d = Drawn(b, w, h)
    rows = [full]
    for to, spread, own in widths:
        a = d.draw(cam, kept=c.strands * min(1, wide / to), timed=8, spread=spread, own=own)
        said = []
        for m in (1, 4, 12):
            H, W = h // m * m, w // m * m
            f = lambda x: x[:H, :W].reshape(H // m, m, W // m, m, 4).mean((1, 3))
            p, q = f(a), f(full)
            on = q[..., 3] > .5
            said.append(f"{np.sqrt((((p - q)[..., :3] @ Y)[on] ** 2).mean()) / (q[..., :3] @ Y)[on].mean():.3f}")
        print(f"{name} at {w} x {h}: a strand is {wide:.2f} px, drawn {max(wide, to):.2f} over {spread}, own {own}; {d.found} pieces in tiles; light {(a[..., :3] @ Y).sum() / (full[..., :3] @ Y).sum():.3f}, rms by 1, 4, 12 px {' '.join(said)}; " + ", ".join(f"{k} {v:.2f} ms" for k, v in d.times.items()), flush=True)
        rows.append(a)
    e = scenes.expose(full)
    save(f"drawn-{name}-{h}", np.concatenate([shown(x, e) for x in rows], 1))
