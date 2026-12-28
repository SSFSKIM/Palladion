import sys, itertools
from pathlib import Path
import numpy as np
ARGS = list(sys.argv)
src = open(Path(__file__).with_name("fit.py")).read().split('if __name__')[0]
exec(src)
sys.argv = ARGS
F = int(sys.argv[2]) if len(sys.argv) > 2 else FIXED
which = sys.argv[3]
WH = 2 * F + W * H

def bestcap(s, fixed, prior, cap=99, tables=None, step=1):
    """As best(), at most `cap` cells, column layouts from `tables` (tuples of cuts in places)."""
    cc = {}
    def column(x0, x1):
        if (x0, x1) in cc: return cc[x0, x1]
        d = s[:, :, x1] - s[:, :, x0]; w = XS[x1] - XS[x0]
        m = min(cap, 17)
        f = np.full((m + 1, B + 1), np.inf); f[0, 0] = 0; back = np.zeros((m + 1, B + 1), int)
        for y1 in range(2, B + 1):
            if y1 == B - 1 or (y1 % step and y1 != B): continue
            y0 = np.arange(0, y1 - 1)
            k = (d[:, y1:y1 + 1] - d[:, :y1 - 1] > 0).sum(0)
            area = w * (YS[y1] - np.array(YS)[y0])
            c = f[:m, y0] + (k + prior * area / (W * H)) * (fixed + area)
            j = c.argmin(1); back[1:, y1] = j; f[1:, y1] = c[np.arange(m), j]
        cc[x0, x1] = f, back
        return cc[x0, x1]
    out = (np.inf, None)
    for cuts in tables:
        e = (0, *cuts, P)
        cols = [column(a, b) for a, b in zip(e, e[1:])]
        tot = np.full(cap + 1, np.inf); tot[0] = 0; pick = []
        for f, back in cols:
            new = np.full(cap + 1, np.inf); ch = [0] * (cap + 1)
            for n in range(1, cap + 1):
                for m in range(1, min(n, f.shape[0] - 1) + 1):
                    v = tot[n - m] + f[m, B]
                    if v < new[n]: new[n], ch[n] = v, m
            tot = new; pick.append(ch)
        n = int(tot.argmin())
        if tot[n] < out[0]:
            cells, left = [], n
            for i in range(len(cols) - 1, -1, -1):
                m = pick[i][left]; left -= m
                y = B
                for q in range(m, 0, -1):
                    y0 = cols[i][1][q, y]; cells.append((e[i], e[i + 1], y0, y)); y = y0
            out = (tot[n], cells)
    return out

ok = lambda c: all(b - a >= 2 for a, b in zip((0, *c), (*c, P)))
one = [(a,) for a in range(2, 14)]
two = [c for c in itertools.combinations(range(2, 14), 2) if ok(c)]
three = [c for c in itertools.combinations(range(2, 14), 3) if ok(c)]
twoeven = [c for c in two if (c[1] - c[0]) in (2, 3, 4, 6, 8, 11) or True and c[0] % 2 == 0 and c[1] % 2 == 1]
T = {"none": [()], "1cut": [()] + one, "2cuts": [()] + one + two, "3cuts": [()] + one + two + three,
     "2coarse": [()] + one + [c for c in two if c[0] % 2 == 0 and c[1] % 2 == 1]}
print({k: len(v) for k, v in T.items()})
V = {"tables": [(8, 12, 8, t) for t in T], "caps": [(8, c, 8, "2coarse") for c in (4, 6, 8, 12, 16)],
     "ahead": [(a, 12, p, "2coarse") for a in (4, 8, 12, 16) for p in (2, 8, 16)]}[which]
tot = np.zeros(2 + len(V))
print("whole, strips |", V)
for file in sorted(Path(sys.argv[1]).glob("*.cells")):
    if file.stem in ("kirchhoff", "saddle", "orbits", "physics", "forces"): continue
    row = np.zeros(len(tot))
    for p in filter(None, parts(file)):
        whole = len(p) * WH
        c8 = [(b, m, c - FIXED + F) for b, m, c in LAYOUTS["8x1"]]; full = sum(c for *_, c in c8)
        costs = [full] + [cost(k, c8) for k in p[1:]]
        row[0] += whole; row[1] += sum(costs) if sum(costs[1:9]) < .85 * min(len(p) - 1, 8) * WH else whole
        s = price(grid(p), F)
        for i, (a, cap, prior, t) in enumerate(V):
            _, cells = bestcap(s[:a + 1], F, prior, cap, T[t])
            ahead = apply(s[:a + 1], cells, F)
            row[2 + i] += apply(s, cells, F) if ahead < .9 * len(s[:a + 1]) * WH else whole
    tot += row
    print(file.stem, "|", " ".join(f"{x / RATE / 2000:.2f}" for x in row), flush=True)
print("all |", " ".join(f"{x / RATE / 2000:.2f}" for x in tot))
