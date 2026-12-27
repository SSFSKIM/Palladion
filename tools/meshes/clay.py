"""Meshes side by side without colour, then with their colours alone: the form that a maker gave, and what it painted instead.   python3 clay.py out.jpg [--turn 25] [--high 640] a.glb ..."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from stood import Whole, glb, shown

a = argparse.ArgumentParser(description=__doc__)
a.add_argument("out"), a.add_argument("files", nargs="+", type=Path), a.add_argument("--turn", type=float, default=25), a.add_argument("--up", type=float, default=10), a.add_argument("--high", type=int, default=640), a.add_argument("--near", help="x,y,share: the middle of a closer look and how much of the thing it shows, in shares of its box")
a = a.parse_args()
cols = []
for f in a.files:
    g = Whole(f)
    P, F, N, uv = g.mesh()
    _, pic, _ = g.pictures()
    N = glb.normals_of(P, F) if N is None else N
    t, u = np.radians((a.turn, a.up))
    R = np.array([[1, 0, 0], [0, np.cos(u), -np.sin(u)], [0, np.sin(u), np.cos(u)]]) @ np.array([[np.cos(t), 0, -np.sin(t)], [0, 1, 0], [np.sin(t), 0, np.cos(t)]])
    V, N = P @ R.T, N @ R.T
    lo, hi = V.min(0), V.max(0)
    big, mid = float((hi - lo)[:2].max()) * 1.04, (hi + lo)[:2] / 2
    if a.near:
        x, y, s = map(float, a.near.split(","))
        mid, big = lo[:2] + (hi - lo)[:2] * (x, y), big * s
    two = a.high * 2
    xy = np.stack([two / 2 + (V[:, 0] - mid[0]) / big * two, two / 2 - (V[:, 1] - mid[1]) / big * two], 1).astype(np.float32)
    who, _ = shown(xy, (-V[:, 2]).astype(np.float32), F, two)
    j, i = np.nonzero(who >= 0)
    A, B, C = (xy[F[who[j, i], k]] for k in range(3))
    q = np.stack([i + .5, j + .5], 1)
    cross = lambda p, r: p[:, 0] * r[:, 1] - p[:, 1] * r[:, 0]  # noqa: E731
    whole = cross(B - A, C - A)
    w1, w2 = cross(q - A, C - A) / whole, cross(B - A, q - A) / whole
    w = np.stack([1 - w1 - w2, w1, w2], 1)[..., None]
    n = (N[F[who[j, i]]] * w).sum(1)
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    key, side = np.array([-.65, .55, .52]), np.array([.9, .1, .1])
    lit = np.clip(n @ key / np.linalg.norm(key), 0, 1) * .85 + np.clip(n @ side, 0, 1) * .22 + .08 + .06 * n[:, 1]
    clay, col = np.full((two, two, 3), 40.0), np.full((two, two, 3), 40.0)
    clay[j, i] = np.clip(lit, 0, 1)[:, None] ** .6 * np.array([225, 218, 208])
    if pic["colour"] is not None:
        c = np.asarray(pic["colour"].convert("RGB"), np.float32)
        at = (uv[F[who[j, i]]] * w).sum(1) % 1.0
        col[j, i] = c[np.clip((at[:, 1] * c.shape[0]).astype(int), 0, c.shape[0] - 1), np.clip((at[:, 0] * c.shape[1]).astype(int), 0, c.shape[1] - 1)]
    small = [Image.fromarray(x.reshape(a.high, 2, a.high, 2, 3).mean((1, 3)).clip(0, 255).astype(np.uint8)) for x in (clay, col)]
    ImageDraw.Draw(small[0]).text((5, 3), f"{f.stem}  {len(F)}", fill=(255, 255, 255))
    cols.append(small)
page = Image.new("RGB", (len(cols) * a.high, 2 * a.high))
for x, two in enumerate(cols):
    for y, im in enumerate(two):
        page.paste(im, (x * a.high, y * a.high))
page.save(a.out, quality=90)
