#!/usr/bin/env python3
"""The 32- and 16-sample patterns of CPUX's narrower-mask variants (Q2), printed as C++ tables.

No every-2nd or every-4th subset of the 64-sample standard pattern is stratified in x (25 of 32 and 10 of 16 columns),
and no 32-sample n-rooks subset holds the four 3D positions; so each pattern is built new on the same grid: N-rooks
(one sample in each of N rows and N columns, sample k in row k, so a span of rows is a run of bits), multi-jittered
(one in each cell of an 8 x 4 / 4 x 4 grid), holding the standard 4x positions exactly (b_s stays a point test), the
other samples at their fine cells' centres, exact on the 2^-10 grid. Of 400 seeded candidates the one with the
smallest single-edge error (the worst |covered fraction - area| of a straight edge across the pixel, over 90
directions and 120 offsets) is kept.

usage: gen_small_pattern.py   (needs numpy)
"""
import math
import random
import numpy as np

FORCED = [(0.375, 0.125), (0.875, 0.375), (0.125, 0.625), (0.625, 0.875)]


def build(n, cw, ch, rng):
    """cw x ch multi-jitter cells; returns per row its column, or None."""
    col_of = [None] * n
    for x, y in FORCED:
        col_of[int(y * n)] = int(x * n)
    used = {c for c in col_of if c is not None}
    cells = {(c * cw // n, r * ch // n) for r, c in enumerate(col_of) if c is not None}
    rows = [r for r in range(n) if col_of[r] is None]
    rng.shuffle(rows)

    def rec(i):
        if i == len(rows):
            return True
        r = rows[i]
        cands = [c for c in range(n) if c not in used and (c * cw // n, r * ch // n) not in cells]
        rng.shuffle(cands)
        for c in cands:
            col_of[r] = c
            used.add(c)
            cells.add((c * cw // n, r * ch // n))
            if rec(i + 1):
                return True
            used.discard(c)
            cells.discard((c * cw // n, r * ch // n))
            col_of[r] = None
        return False

    return col_of if rec(0) else None


def positions(n, col_of):
    xs, ys = [], []
    forced_rows = {int(y * n): (x, y) for x, y in FORCED}
    for r in range(n):
        if r in forced_rows:
            x, y = forced_rows[r]
        else:
            x, y = (col_of[r] + 0.5) / n, (r + 0.5) / n
        xs.append(x)
        ys.append(y)
    return np.array(xs), np.array(ys)


def area_right(nx, ny, d):
    """area of {p in [0,1]^2 : nx px + ny py > d}, by polygon clipping"""
    poly = [(0, 0), (1, 0), (1, 1), (0, 1)]
    out = []
    for i in range(4):
        a, b = poly[i], poly[(i + 1) % 4]
        fa, fb = nx * a[0] + ny * a[1] - d, nx * b[0] + ny * b[1] - d
        if fa > 0:
            out.append(a)
        if (fa > 0) != (fb > 0):
            t = fa / (fa - fb)
            out.append((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])))
    s = 0.0
    for i in range(len(out)):
        s += out[i][0] * out[(i + 1) % len(out)][1] - out[(i + 1) % len(out)][0] * out[i][1]
    return abs(s) / 2


ANG = [math.pi * k / 90 for k in range(90)]
TABLE = []
for th in ANG:
    nx, ny = math.cos(th), math.sin(th)
    lo, hi = min(0, nx) + min(0, ny), max(0, nx) + max(0, ny)
    ds = [lo + (hi - lo) * (j + 0.5) / 120 for j in range(120)]
    TABLE.append((nx, ny, np.array(ds), np.array([area_right(nx, ny, d) for d in ds])))


def edge_error(xs, ys):
    worst = 0.0
    for nx, ny, ds, ar in TABLE:
        proj = nx * xs + ny * ys
        frac = (proj[None, :] > ds[:, None]).mean(axis=1)
        worst = max(worst, float(np.abs(frac - ar).max()))
    return worst


for n, cw, ch in [(32, 8, 4), (16, 4, 4)]:
    best = None
    for seed in range(400):
        col_of = build(n, cw, ch, random.Random(seed))
        if col_of is None:
            continue
        xs, ys = positions(n, col_of)
        e = edge_error(xs, ys)
        if best is None or e < best[0]:
            best = (e, seed, xs, ys)
    e, seed, xs, ys = best
    print(f'// N = {n}: seed {seed}, single-edge error {e:.4f}')
    print(f'constexpr float kPat{n}X[{n}] = {{' + ', '.join(f'{v:.9g}f' for v in xs) + '};')
    print(f'constexpr float kPat{n}Y[{n}] = {{' + ', '.join(f'{v:.9g}f' for v in ys) + '};')
    print(f'constexpr int kPat{n}Bits[4] = {{' + ', '.join(str(int(y * n)) for x, y in FORCED) + '};')
