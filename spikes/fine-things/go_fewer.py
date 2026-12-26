"""go_fewer.py SCENES HEIGHTS WIDTHS: the first strands alone, wider by as much, so that one is WIDTH pixels wide, beside all of them. Both are
found exactly by rays and lit by the cells, so what differs is what fewer strands do.
A strand of the full body is thinner than that at these heights; HEIGHT is the picture's."""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown

Y = [.2627, .6780, .0593]
heights, widths = [int(x) for x in sys.argv[2].split(",")], [float(x) for x in sys.argv[3].split(",")]


def blocks(x, n):
    H, W = x.shape[0] // n * n, x.shape[1] // n * n
    return x[:H, :W].reshape(H // n, n, W // n, n, -1).mean((1, 3))


for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c)
    n = len(z["p"])
    middle = z["p"].reshape(-1, 3).mean(0)
    far = float(np.dot(middle - z["cam"]["at"], z["cam"]["ahead"]))
    for h in heights:
        w = scenes.width(name, h)
        full = b.seen(w, h, 64)
        wide = 2 * float(np.median(z["r"])) / (2 * far * z["cam"]["tan"] / h)
        rows = [full]
        for to in widths:
            f = min(1., wide / to)
            some = max(1, int(round(n * f)))
            y = dict(z)
            for k in ("p", "r", "root", "tip"):
                y[k] = z[k][:some]
            y["r"] = y["r"] * (n / some)
            y["name"] = f"{name}, {some} strands"
            d = Card(y).structure()
            a = Body.nested(d).seen(w, h, 64)
            rows.append(a)
            said = []
            for m in (1, 4, 12):
                p, q = blocks(a, m), blocks(full, m)
                on = q[..., 3] > .5
                l, k = p[..., :3] @ Y, q[..., :3] @ Y
                said.append(f"{np.sqrt(((l - k)[on] ** 2).mean()) / k[on].mean():.3f}")
            l, k = a[..., :3] @ Y, full[..., :3] @ Y
            print(f"{name} at {h}: a strand is {wide:.3f} px; {some} of {n} at {wide / f:.2f} px: light {l.sum() / k.sum():.3f}, cover {a[..., 3].sum() / full[..., 3].sum():.3f}, rms over the mean by 1, 4, 12 px {' '.join(said)}", flush=True)
        e = scenes.expose(full)
        times = max(1, 360 // h)
        save(f"fewer-{name}-{h}", np.concatenate([np.repeat(np.repeat(shown(x, e), times, 0), times, 1) for x in rows], 1))
