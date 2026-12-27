#!/usr/bin/env python3
"""Writes the table layers.slang reads for a gloss drawn out one way: cpp/render/light/src/drawn_lobes.inc.

    tools/env python3 shaders/light/fit_drawn_lobes.py [--jobs N] [--out FILE]      (about 50 core minutes)

The model is the 3D light page's anisotropic GGX (docs/doperpowers/specs/2026-12-24-3d-light-definition.md): of the width A
along T, B across it, B <= A. As in fit_lobes.py, whose fit by half-spaces this is, the lobe D V cos(l) is stood for by a
linearly transformed cosine, the clamped cosine lobe of directions W l.

What is held is M = W^-1, whose third column is the lobe's middle and whose first two are its half axes. By the half vector
h = normalize(v + m) of the middle m the reflection turns a small lean p of the half vector into 2 ((v . p) h + (v . h) p), so with
E1 and E2 what it makes of T and of n x T, both made perpendicular to h,
    first  = A ((1 + x2) E1 + x3 E2 + x4 m)
    second = (B + x5 A^2) E2 + x6 A m
    third  = m
Where the surface is smooth m is the mirror direction and all the x are 0. A streak that is wide one way follows a small circle,
which a cosine lobe can't: x5 is what that adds to its width across. m = (2 x0, 2 x1, 1 - x0^2 - x1^2) / (1 + x0^2 + x1^2) by q, b
and r: t the unit tangent towards the eye (v = s t + nv n), b = n x t, r = -s t + nv n the mirror direction, q = nv t + s n.
That leaves no turn of the two axes free, and the x are smooth.

A cell holds ten 16-bit numbers: x0 .. x6 as signed fractions of kDrawnRange, the length of the lobe's mean direction, and
e0 and e1 of fit_lobes.py, what one bounce sends back of an even light with F = 1 and with F = (1 - vh)^5.
Axes, evenly: sqrt(nv), the angle of T from the eye's side to a quarter turn, roughness sqrt(B), and Anisotropy,
sqrt((A - B) / (1 - B)). The other quarters are this one's mirror images: x1 and x3
change their sign with that of (T . t)(T . b), x4 with that of T . t and x6 with that of T . b.
"""
import argparse
import multiprocessing
from pathlib import Path

import numpy as np
from scipy.optimize import least_squares

RANGE = 4.0
SHAPE = (12, 7, 9, 7)  # kDrawnCells
LEAST_NV, MOST_NV, LEAST_B = 1e-4, 0.9995, 1e-3
HOLDS = 3e-3


def axes():
    n, f, r, a = (np.arange(k) / (k - 1) for k in SHAPE)
    return np.clip(n * n, LEAST_NV, MOST_NV), f * np.pi / 2, np.maximum(r * r, LEAST_B), a


def unit(x):
    return x / np.linalg.norm(x, axis=-1, keepdims=True)


def samples(v, along, across, n):
    """Directions by h drawn from D cos(h), T along x, and the lobe's light each stands for."""
    u = (np.arange(n) + 0.5) / n
    e, p = (x.ravel() for x in np.meshgrid(u, u, indexing="ij"))
    m = np.sqrt(e / (1 - e))
    h = unit(np.stack([m * np.cos(2 * np.pi * p) * along, m * np.sin(2 * np.pi * p) * across, np.ones_like(m)], -1))
    vh = h @ v
    l = 2 * vh[:, None] * h - v
    ok = (l[:, 2] > 0) & (vh > 0)
    nl, nv = np.where(ok, l[:, 2], 1.0), v[2]
    root = lambda d: np.sqrt((d[..., 0] * along) ** 2 + (d[..., 1] * across) ** 2 + d[..., 2] ** 2)  # noqa: E731
    vis = 0.5 / (nl * root(v) + nv * root(l))
    return l, np.where(ok, vis * nl * 4 * vh / h[:, 2], 0.0) / (n * n), np.clip(1 - vh, 0, 1) ** 5


def lobe_to_world(x, v, along, across):
    nv = v[2]
    s = np.sqrt(1 - nv * nv)
    n = np.array([0.0, 0.0, 1.0])
    t = np.array([v[0], v[1], 0.0]) / s
    b, r, q = np.cross(n, t), nv * n - s * t, nv * t + s * n
    far = x[0] * x[0] + x[1] * x[1]
    m = (2 * x[0] * q + 2 * x[1] * b + (1 - far) * r) / (1 + far)
    h = unit(v + m)

    def moved(way):
        p = way - h * (h @ way)
        return 2 * ((v @ p) * h + (v @ h) * p)
    e1, e2 = moved(np.array([1.0, 0.0, 0.0])), moved(np.array([0.0, 1.0, 0.0]))
    return np.stack([along * ((1 + x[2]) * e1 + x[3] * e2 + x[4] * m), (across + x[5] * along * along) * e2 + x[6] * along * m, m], -1)


def beyond(lobe_to_world, planes):
    g = planes @ lobe_to_world
    return 0.5 * (1 + g[..., 2] / np.linalg.norm(g, axis=-1))


class Cell:
    def __init__(self, nv, angle, across, drawn, fine=384, coarse=140, points=14, turns=6):
        self.along, self.across = across + (1 - across) * drawn * drawn, across
        s = np.sqrt(1 - nv * nv)
        self.v = np.array([s * np.cos(angle), -s * np.sin(angle), nv])  # T is at `angle` from the eye's side
        l, w, f5 = samples(self.v, self.along, across, fine)
        self.e0, self.e1 = w.sum(), (w * f5).sum()
        self.mean = float(np.linalg.norm(w @ l) / self.e0)
        l, w, _ = samples(self.v, self.along, across, coarse)
        w = w / w.sum()
        at, share, _ = samples(self.v, self.along, across, points)
        side = unit(np.cross(at, [0.3123, 0.9471, 0.0739]))
        other, f = np.cross(at, side), np.pi * np.arange(turns)[None, :, None] / turns
        self.planes = (np.cos(f) * side[:, None] + np.sin(f) * other[:, None]).reshape(-1, 3)
        self.weight = np.sqrt(np.repeat(share / share.sum(), turns) / turns)
        self.held = np.concatenate([w @ (l @ part.T > 0) for part in np.array_split(self.planes, 8)])

    def residual(self, x):
        m = lobe_to_world(x, self.v, self.along, self.across)
        leak = 1 - beyond(m, np.array([0.0, 0.0, 1.0]))
        # The last hold what the light does not: a number that hardly tells stays near its neighbour's and near nothing.
        return np.concatenate([(beyond(m, self.planes) - self.held) * self.weight, [1.5 * leak], HOLDS * (x - self.near), HOLDS * x[2:], 0.1 * np.maximum(np.abs(x) - 0.98 * RANGE, 0)])

    def fit(self, near, starts):
        best = None
        self.near = near
        for start in starts:
            r = least_squares(self.residual, start, method="lm", max_nfev=900)
            cost = 0.5 * np.sum(self.residual(r.x)[:len(self.planes) + 1] ** 2)
            if best is None or cost < best[0] * 0.8:  # the first start, the neighbour's, unless another is clearly better
                best = (cost, r.x)
        return best


def line(at):
    """One line of cells, from the view straight on to the grazing one."""
    f, r, a = at
    nvs, angles, widths, drawn = axes()
    out, last = np.zeros((SHAPE[0], 11)), None
    for i in reversed(range(SHAPE[0])):
        cell = Cell(nvs[i], angles[f], widths[r], drawn[a])
        near = np.zeros(7) if last is None else last
        cost, last = cell.fit(near, [near, np.zeros(7), np.array([0.2, 0.1, 0, 0, 0, 0, 0]), np.array([0.5, 0.2, 0, 0, 0, 0, 0])])
        out[i] = [*last, cell.mean, cell.e0, cell.e1, np.sqrt(2 * cost)]
    return out


def packed(table):
    x = np.clip(np.round(table[..., :7] / RANGE * 32767), -32767, 32767).astype(np.int64) & 0xFFFF
    e = np.clip(np.round(table[..., 7:10] * 65535), 0, 65535).astype(np.int64)
    return np.concatenate([x, e], -1).reshape(-1)


def main():
    here = Path(__file__).resolve()
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--out", type=Path, default=here.parents[2] / "cpp/render/light/src/drawn_lobes.inc")
    p.add_argument("--raw", type=Path, help="also the numbers before rounding, for a study")
    o = p.parse_args()
    _, nf, nr, na = SHAPE
    with multiprocessing.Pool(o.jobs) as pool:
        lines = pool.map(line, [(f, r, a) for a in range(na) for r in range(nr) for f in range(nf)], chunksize=1)
    table = np.stack(lines).reshape(na, nr, nf, SHAPE[0], 11)
    if o.raw:
        np.save(o.raw, table)
    print("largest |x|", np.abs(table[..., :7]).max(axis=(0, 1, 2, 3)), "fits", np.sqrt(np.mean(table[..., 10] ** 2)), table[..., 10].max())
    words = packed(table)
    text = [", ".join(f"0x{w:04x}" for w in words[k:k + 10]) + "," for k in range(0, len(words), 10)]
    o.out.write_text(f"// {' x '.join(map(str, SHAPE))} cells of ten, the first the fastest. Written by shaders/light/fit_drawn_lobes.py.\n" + "\n".join(text) + "\n")


if __name__ == "__main__":
    main()
