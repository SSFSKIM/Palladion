"""How fine a mesh a bent picture needs: the largest distance between a limb's bend and its triangles' affine maps, in
shares of the limb's length. Columns stand closer where the joint turns. `python3 mesh_count.py`"""
import math

import numpy as np

import rigmath as R


def error(deg, near, far, rows, r=.12, h=.12):
    rest = R.Spine([(0, 0), (.5, 0), (1, 0)], round=h)
    posed = R.Spine(R.chain((0, 0), 0, [.5, .5], [math.radians(deg)]), rest.L, round=h)
    s = np.unique(np.concatenate([np.linspace(0, .5 - h, far + 1), np.linspace(.5 - h, .5 + h, near + 1), np.linspace(.5 + h, 1, far + 1)]))
    d = np.linspace(-r, r, rows + 1)
    P = posed.at(*np.meshgrid(s, d, indexing="ij"))
    u, v = [x.ravel() for x in np.meshgrid(np.linspace(0, 1, 9), np.linspace(0, 1, 9))]
    worst = 0
    for i in range(len(s) - 1):
        for j in range(rows):
            true = posed.at(s[i] + u * (s[i + 1] - s[i]), d[j] + v * (d[j + 1] - d[j]))
            a, b, c, e = P[i, j], P[i + 1, j], P[i, j + 1], P[i + 1, j + 1]
            lo = a + u[:, None] * (b - a) + v[:, None] * (c - a)
            hi = e + (1 - u)[:, None] * (c - e) + (1 - v)[:, None] * (b - e)
            worst = max(worst, np.hypot(*(np.where((u + v <= 1)[:, None], lo, hi) - true).T).max())
    return worst, 2 * (len(s) - 1) * rows


for near, far, rows in ((8, 1, 4), (16, 1, 4), (16, 1, 8), (24, 1, 8), (32, 1, 8), (48, 1, 12)):
    e = [error(a, near, far, rows) for a in (45, 90, 120, 150)]
    print(f"{near:3d} x {rows:2d}: {e[0][1]:5d} triangles, largest error at 45, 90, 120, 150 degrees:",
          ", ".join(f"{100 * x:.3f}%" for x, _ in e), "of the limb;", ", ".join(f"{1000 * x:.1f}" for x, _ in e), "px on a limb 1,000 px long")
