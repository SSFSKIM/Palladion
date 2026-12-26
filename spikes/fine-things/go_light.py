"""go_light.py SCENES [across] [rounds] [height]: the strands found exactly and lit by the cells, beside the exact picture"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown

across, rounds, h = (int(x) for x in (sys.argv[2:5] + ["160", "6", "540"][len(sys.argv) - 2:]))
for name in sys.argv[1].split(","):
    c = Card(scenes.make(name)).structure()
    b = Body(c, across, rounds)
    a = b.seen(960 * h // 540 if not name.startswith("lock") else 480 * h // 540, h, 16)
    np.savez(OUT / f"cells-{name}-{h}.npz", light=a)
    f = OUT / f"truth-{name}-{h}.npz"
    if f.exists():
        z = np.load(f)["light"]
        lit = z[..., 3] > .5
        e = .35 / max(np.percentile(z[..., :3][lit].mean(-1), 80), 1e-9)
        save(f"cells-{name}-{h}", np.concatenate([shown(z, e), shown(a, e)], 1))
        g = [x[..., :3].reshape(h // 12, 12, -1, 12, 3).mean((1, 3)) for x in (a, z)]
        m = z[..., 3].reshape(h // 12, 12, -1, 12).mean((1, 3)) > .3
        r = g[0][m].mean(-1) / g[1][m].mean(-1)
        print(f"{name}: sum {g[0][m].sum() / g[1][m].sum():.3f}; by 12 x 12 pixels: rms over the mean {np.sqrt(((g[0] - g[1])[m] ** 2).mean()) / g[1][m].mean():.3f}, ratio's 5, 50, 95% {np.percentile(r, [5, 50, 95]).round(2)}", flush=True)
