"""cones.py NAME...: what a strand makes of the scattered light if that is held as lying on its cone, beside what it truly makes."""
import sys

import numpy as np

from scipy.spatial import cKDTree

import scenes
import strand as S
from hold import Mean

OUT = scenes.DATA.parent / "out"
Y = np.array([.2627, .6780, .0593])


def spread(mu, var):
    """nodes in s and weights of a distribution on -1..1 with this middle and variance: a cut normal's"""
    x = np.linspace(-1, 1, 65)
    x = (x[1:] + x[:-1]) / 2
    wide = np.maximum(var, 2e-4) / np.maximum(1 - (3 * var) ** 2, 1e-4)  # on a cut line a normal of any width has less than 1/3
    w = np.exp(-(x[None] - mu[:, None]) ** 2 / 2 / wide[:, None])
    return x, w / w.sum(1, keepdims=True)


if __name__ == "__main__":
    for name in sys.argv[1:]:
        z, sc = np.load(OUT / f"cone-{name}.npz"), scenes.make(name)
        p = z["place"]
        c = sc["root"][p["strand"]] * (1 - p["along"][:, None]) + sc["tip"][p["strand"]] * p["along"][:, None]
        loss = S.loss(c, sc["roughness"])
        f = Mean(sc["roughness"], sc["tilt"])
        t, v = p["way"].astype(float), p["v"].astype(float)
        e = v - t * (v * t).sum(1, keepdims=True)
        e /= np.linalg.norm(e, axis=1, keepdims=True)
        so = (v * t).sum(1)
        for k in range(len(z["out"])):
            o = z["out"][k]
            wants = [o[i][:, 16, :3] @ Y for i in (0, 1)]
            want = (wants[0] + wants[1]) / 2
            noise = [np.sqrt((x ** 2).mean()) / 2 / want.mean() for x in (wants[0] - wants[1], (wants[0] - wants[1])[cKDTree(p["at"]).query(p["at"], 24)[1]].mean(1))]
            m = (o[0] + o[1])[:, :16, :3] / 2
            C = m[:, 0] / .28209479
            q = m @ Y
            y = np.maximum(C @ Y, 1e-9)
            first = np.stack([q[:, 3], q[:, 1], q[:, 2]], 1) / .48860251 / y[:, None]
            zz = (q[:, 6] / .31539157 / y + 1) / 3
            d = q[:, 8] / .54627422 / y
            xx, yy = (1 - zz + d) / 2, (1 - zz - d) / 2
            xy, yz, xz = (q[:, i] / 1.0925484 / y for i in (4, 5, 7))
            mu = np.nan_to_num((first * t).sum(1)).clip(-1, 1)
            square = xx * t[:, 0] ** 2 + yy * t[:, 1] ** 2 + zz * t[:, 2] ** 2 + 2 * (xy * t[:, 0] * t[:, 1] + yz * t[:, 1] * t[:, 2] + xz * t[:, 0] * t[:, 2])
            var = np.clip(np.nan_to_num(square) - mu ** 2, 0, .3333)
            side = (first - t * mu[:, None]) / np.sqrt(np.maximum(1 - square, 1e-2))[:, None]  # its length: the first moment of the side
            if k < len(z["lamps"]):
                l = z["lamps"][k] - p["at"]
                l /= np.linalg.norm(l, axis=1, keepdims=True)
                sl = (l * t).sum(1)
            else:
                sl = mu
            r = []
            near = cKDTree(p["at"]).query(p["at"], 24)[1]
            mean = lambda a: a[near].mean(1)  # over the places about it: what a cell can know
            for what, M, V, first in (("measured cone", mu, var, 1), ("no side", mu, var, 0), ("the lamp's cone", sl, var, 1), ("the lamp's cone, its width about that", sl, np.clip(square - 2 * mu * sl + sl ** 2, 0, .3333), 1), ("even along", 0 * mu, 0 * mu + 1e3, 1)):
                x, w = spread(M, V)
                ph = (np.arange(16) + .5) / 16 * np.pi
                g = 0
                ce = (side * e).sum(1)
                for q in ph:
                    F = f(so, loss, np.broadcast_to(x, w.shape), np.full(w.shape, np.cos(q)))
                    g = g + (F * w[..., None]).sum(1) * (np.maximum(1 + first * 2 * ce * np.cos(q), 0)[:, None] / 16)
                g = g * C @ Y
                r.append(f"{what} {g.sum() / want.sum():.3f} / {np.sqrt(((mean(g) - mean(want)) ** 2).mean()) / want.mean():.3f}")
            print(f"{name} {k}: noise {noise[0]:.3f}, of 24 {noise[1]:.3f}; middle off the lamp's {np.sqrt(np.average((mu - sl) ** 2, weights=y)):.2f}, width {np.sqrt(np.average(var, weights=y)):.2f}, side {np.average(np.linalg.norm(side, axis=1), weights=y):.2f};  sum / rms: " + "; ".join(r), flush=True)
