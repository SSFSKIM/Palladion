"""Cells fitted to each part: the picture cut into columns (tiles, 256 px or more), each column into its own rows (slices).
Optimal by DP: with the whole part known, or from the first AHEAD pictures and applied to all of the part."""
import sys
from pathlib import Path
import numpy as np
sys.argv = [sys.argv[0], sys.argv[1]]
src = open(Path(__file__).with_name("cells.py")).read().split("total = {}")[0]
exec(src)
P, B = 15, 34  # places of 128 px, rows of blocks of 32 px
XS = [128 * i for i in range(P)] + [W]
YS = [32 * i for i in range(B)] + [H]

def grid(part):
    a = np.zeros((len(part), B, P), bool)
    for i, m in enumerate(part):
        for b, bits in enumerate(m):
            if bits:
                a[i, b // 2] |= [(bits >> x) & 1 for x in range(P)]
    a[0] = True
    return a

def price(a, fixed):
    """cost[x0][x1][y0][y1] over the pictures of a, by prefix sums."""
    s = np.zeros((a.shape[0], B + 1, P + 1), np.int32)
    s[:, 1:, 1:] = a.cumsum(1).cumsum(2)
    return s

def best(s, fixed, prior=0.):
    """The cheapest cells for the pictures of s: (cost, cells). prior: pictures more in which a cell of the area share changes."""
    top = {}
    n = s.shape[0]
    colcost, colcells = {}, {}
    for x0 in range(P):
        for x1 in range(x0 + 2, P + 1):
            if P - x1 == 1 or x0 == 1: continue
            d = s[:, :, x1] - s[:, :, x0]
            w = XS[x1] - XS[x0]
            f = np.full(B + 1, np.inf); f[0] = 0; back = [0] * (B + 1)
            for y1 in range(2, B + 1):
                if y1 == B - 1: continue
                y0 = np.arange(0, y1 - 1)
                k = (d[:, y1:y1 + 1] - d[:, :y1 - 1] > 0).sum(0)
                area = w * (YS[y1] - np.array(YS)[y0])
                c = f[y0] + (k + prior * area / (W * H)) * (fixed + area)
                j = int(np.argmin(c)); f[y1] = c[j]; back[y1] = j
            cells, y = [], B
            while y: cells.append((back[y], y)); y = back[y]
            colcost[x0, x1], colcells[x0, x1] = f[B], cells
    g = {0: (0., [])}
    for x1 in range(2, P + 1):
        opts = [(g[x0][0] + colcost[x0, x1], g[x0][1] + [(x0, x1, *c) for c in colcells[x0, x1]]) for x0 in g if (x0, x1) in colcost]
        if opts: g[x1] = min(opts, key=lambda o: o[0])
    return g[P]

def apply(s, cells, fixed):
    t = 0
    for x0, x1, y0, y1 in cells:
        k = int((s[:, y1, x1] - s[:, y0, x1] - s[:, y1, x0] + s[:, y0, x0] > 0).sum())
        t += k * (fixed + (XS[x1] - XS[x0]) * (YS[y1] - YS[y0]))
    return t

if __name__ == "__main__":
    tot = np.zeros(6)
    print("shot | whole | 8 strips, by the rule | fitted, known afterwards | fitted from 8 ahead, prior 0, 4, 16 | cells")
    for file in sorted(Path(sys.argv[1]).glob("*.cells")):
        if file.stem in ("kirchhoff", "saddle", "orbits", "physics", "forces"): continue
        row = np.zeros(6); nc = []
        for p in parts(file):
            whole = len(p) * WHOLE
            c8 = LAYOUTS["8x1"]; full = sum(c for *_, c in c8)
            costs = [full] + [cost(k, c8) for k in p[1:]]
            seen = min(len(p) - 1, 8) * WHOLE
            row[0] += whole
            row[1] += sum(costs) if sum(costs[1:9]) < .85 * seen else whole
            s = price(grid(p), FIXED)
            c, cells = best(s, FIXED)
            nc.append(len(cells))
            row[2] += min(c, whole)
            for i, prior in enumerate((0., 4., 16.)):
                _, cells = best(s[:9], FIXED, prior)
                ahead = apply(s[:9], cells, FIXED)
                row[3 + i] += apply(s, cells, FIXED) if ahead < .9 * len(s[:9]) * WHOLE else whole
        tot += row
        print(file.stem, "|", " ".join(f"{x / RATE / 2000:.2f}" for x in row), "| cells", np.median(nc), max(nc), flush=True)
    print("all |", " ".join(f"{x / RATE / 2000:.2f}" for x in tot))
