#!/usr/bin/env python3
"""Search multi-jittered N-rooks patterns (with the 4 standard 4x MSAA positions fixed) for the
smallest worst-case single-edge coverage error (sup over edge direction and offset of
|sample fraction - exact area|). Moves swap substrata inside one cell column (x) or cell row (y),
which keeps N-rooks + n x n jitter. usage: opt_pattern.py <n> <iters> <seed> -> JSON on stdout"""
import json, math, sys
import numpy as np
n, iters, seed = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])
N = n * n
rng = np.random.default_rng(seed)
MSAA4 = [(0.375, 0.125), (0.875, 0.375), (0.125, 0.625), (0.625, 0.875)]
fixed = set()
P = np.zeros((n, n), int); Q = np.zeros((n, n), int)  # P[cx][cy] = x substratum, Q[cy][cx] = y substratum
fx = {}
for (x, y) in MSAA4:
    X, Y = round(x * N), round(y * N)
    fx[(X // n, Y // n)] = (X % n, Y % n)
for cx in range(n):
    while True:
        p = rng.permutation(n)
        if all(p[cy] == sx for (c, cy), (sx, sy) in fx.items() if c == cx): break
    P[cx] = p
for cy in range(n):
    while True:
        q = rng.permutation(n)
        if all(q[cx] == sy for (cx, c), (sx, sy) in fx.items() if c == cy): break
    Q[cy] = q

def points(P, Q):
    cx, cy = np.meshgrid(np.arange(n), np.arange(n), indexing='ij')
    X = cx * n + P[cx, cy]; Y = cy * n + Q[cy, cx]
    xs = (X + 0.5) / N; ys = (Y + 0.5) / N
    for (c0, c1) in fx:
        xs[c0, c1] = (c0 * n + fx[(c0, c1)][0]) / N; ys[c0, c1] = (c1 * n + fx[(c0, c1)][1]) / N
    return np.stack([xs.ravel(), ys.ravel()], 1)

TH = np.radians(np.arange(0.25, 180, 0.5))
def area(a, b, c):  # area of {a x + b y < c} in the unit square, a, b >= 0 (arrays), c array
    Pf = lambda t: np.maximum(t, 0) ** 2
    with np.errstate(divide='ignore', invalid='ignore'):
        two = (Pf(c) - Pf(c - a) - Pf(c - b) + Pf(c - a - b)) / (2 * a * b)
    one = np.where(a >= b, np.clip(c / np.maximum(a, 1e-12), 0, 1), np.clip(c / np.maximum(b, 1e-12), 0, 1))
    return np.where(np.minimum(a, b) < 1e-6, one, two)
def score(pts, th=TH):
    a = np.cos(th)[:, None]; b = np.sin(th)[:, None]
    x = pts[:, 0][None, :]; y = pts[:, 1][None, :]
    # make both normal components non-negative by mirroring x
    neg = a < 0
    xx = np.where(neg, 1 - x, x); aa = np.abs(a)
    s = np.sort(aa * xx + b * y, axis=1)
    A = area(np.broadcast_to(aa, s.shape), np.broadcast_to(b, s.shape), s)
    i = np.arange(N)[None, :]
    return np.maximum(np.abs(i / N - A), np.abs((i + 1) / N - A)).max()

def is_fixed_col(cx, cy): return (cx, cy) in fx
cur = score(points(P, Q)); best = cur; bestPQ = (P.copy(), Q.copy())
T0 = 0.004
for it in range(iters):
    T = T0 * (1 - it / iters) + 1e-5
    P2, Q2 = P.copy(), Q.copy()
    if rng.random() < 0.5:
        cx = rng.integers(n); a, b = rng.choice(n, 2, replace=False)
        if (cx, a) in fx or (cx, b) in fx: continue
        P2[cx, a], P2[cx, b] = P2[cx, b], P2[cx, a]
    else:
        cy = rng.integers(n); a, b = rng.choice(n, 2, replace=False)
        if (a, cy) in fx or (b, cy) in fx: continue
        Q2[cy, a], Q2[cy, b] = Q2[cy, b], Q2[cy, a]
    sc = score(points(P2, Q2))
    if sc < cur or rng.random() < math.exp((cur - sc) / T):
        P, Q, cur = P2, Q2, sc
        if cur < best: best = cur; bestPQ = (P.copy(), Q.copy())
pts = points(*bestPQ)
fine = score(pts, np.radians(np.arange(0, 180, 0.01)))
order = np.argsort(pts[:, 1])
pts = pts[order]
msaa_bits = [int(np.where((np.abs(pts[:, 0] - x) < 1e-9) & (np.abs(pts[:, 1] - y) < 1e-9))[0][0]) for x, y in MSAA4]
print(json.dumps(dict(n=n, N=N, seed=seed, iters=iters, coarse_best=best, fine_max_err=fine, msaa4_bits=msaa_bits, xy=pts.tolist())))
