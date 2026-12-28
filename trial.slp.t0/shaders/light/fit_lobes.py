#!/usr/bin/env python3
"""Writes the table lamps.slang reads for rough reflection: cpp/render/light/src/lobe_table.inc.

    tools/env python3 shaders/light/fit_lobes.py [--jobs N] [--size 32] [--out FILE]      (about two core minutes)

The model is the renderer's own: GGX with height-correlated Smith visibility and Schlick's Fresnel. For a view at
`nv` from the normal and a width `a` (roughness squared), the reflected lobe D V cos(l) is stood for by a linearly
transformed cosine (Heitz, Dupuy, Hill, Neubelt, "Real-Time Polygonal-Light Shading with Linearly Transformed
Cosines", 2016): the clamped cosine lobe of directions `W l`, W a 3 x 3 matrix.

Two things differ from the published fit, and are why this one is made here:

- W is written in the frame of the mirror direction r, not of the normal, and its small entries are divided by `a`.
  As the surface gets smoother W tends to a constant that the shader knows exactly, so interpolation and 16 bits cost
  a lobe of any width the same relative error. The published table points a narrow lobe by interpolating tan(angle).
- The fit makes the light of half-spaces equal, not the density point by point. The edge of a lamp, seen from the
  surface, is a plane through the eye point, so what the lobe holds on one side of a plane is what a picture shows
  near an edge. It is closed for the cosine lobe. At grazing views, where one cosine lobe cannot follow GGX's tail,
  this lowers the error under a rectangle two to four times against a least-squares fit of the density.

W, with t = the unit tangent towards the eye (v = s t + nv n, s = sin), b across it, r = -s t + nv n, q = nv t + s n:
    row 0 = x0 q + x1 s a r,   row 1 = b,   row 2 = a (x2 r + x3 s q)
For a -> 0: x0 = nv, x1 = 0, x2 = 2 nv, x3 = 2. What s multiplies vanishes with it; divided out, it is smooth there.

A cell holds eight 16-bit numbers: x0..x3 as signed fractions of kLobeRange; then, as unsigned fractions of one,
    e0 = the lobe's whole light, integral of D V cos              (with F = f0 + (1 - f0)(1 - vh)^5 the
    e1 = the same with the weight (1 - vh)^5                       reflected share is f0 (e0 - e1) + e1)
                                                                   nobody reads these two: fit_shares.py's closed form
                                                                   gives them to paths without the table as well
    m  = the length of the lobe's mean direction (1 narrow, 2/3 a whole cosine lobe)
    0.
Columns: sqrt(nv) from 0 to 1. Rows: roughness sqrt(a) from 0 to 1. Cell centres sit on the ends.
"""
import argparse
import multiprocessing
from pathlib import Path

import numpy as np
from scipy.optimize import least_squares

RANGE = 2.5
LEAST_NV = 1e-4   # as the shader clamps it
MOST_NV = 0.9995  # stands for 1, where x1 and x3 are nothing over nothing
LEAST_A = 1e-3    # half the shader's least width: the row under the first it reads


def view(nv):
    return np.array([np.sqrt(1 - nv * nv), 0.0, nv])


def samples(a, nv, n):
    """Directions by h drawn from D cos(h), and the lobe's light each stands for. Sums over them are integrals."""
    u = (np.arange(n) + 0.5) / n
    e, p = (x.ravel() for x in np.meshgrid(u, u, indexing="ij"))
    t2 = a * a * e / (1 - e)
    c = 1 / np.sqrt(1 + t2)
    s = np.sqrt(t2) * c
    h = np.stack([s * np.cos(2 * np.pi * p), s * np.sin(2 * np.pi * p), c], -1)
    v = view(nv)
    vh = h @ v
    l = 2 * vh[:, None] * h - v
    nl = l[:, 2]
    ok = (nl > 0) & (vh > 0)
    nl = np.where(ok, nl, 1.0)
    a2 = a * a
    vis = 0.5 / (nl * np.sqrt(nv * nv * (1 - a2) + a2) + nv * np.sqrt(nl * nl * (1 - a2) + a2))
    return l, np.where(ok, vis * nl * 4 * vh / c, 0.0) / (n * n), np.clip(1 - vh, 0, 1) ** 5


def world_to_lobe(x, a, nv):
    s = np.sqrt(1 - nv * nv)
    r, q = np.array([-s, 0.0, nv]), np.array([nv, 0.0, s])
    return np.stack([x[0] * q + x[1] * s * a * r, np.array([0.0, 1.0, 0.0]), a * (x[2] * r + x[3] * s * q)])


def beyond(lobe_to_world, planes):
    """What the unit lobe holds on the positive side of each plane through the origin."""
    g = planes @ lobe_to_world
    return 0.5 * (1 + g[..., 2] / np.linalg.norm(g, axis=-1))


def planes_through(points, turns):
    """Planes that cut the lobe: through each point, at `turns` angles."""
    t = np.cross(points, [0.0, 1.0, 0.0])
    t /= np.maximum(np.linalg.norm(t, axis=-1, keepdims=True), 1e-9)
    b = np.cross(points, t)
    f = np.pi * np.arange(turns)[None, :, None] / turns
    return (np.cos(f) * t[:, None] + np.sin(f) * b[:, None]).reshape(-1, 3)


class Cell:
    def __init__(self, a, nv, fine=512, coarse=160, points=14, turns=6):
        self.a, self.nv = a, nv
        l, w, f5 = samples(a, nv, fine)
        self.e0, self.e1 = w.sum(), (w * f5).sum()
        self.mean = float(np.linalg.norm(w @ l) / self.e0)
        l, w, _ = samples(a, nv, coarse)
        w = w / w.sum()
        # Planes through points spread as the light is, each counted by the light it stands for: that the choice moves
        # smoothly with a and nv is what makes the table smooth.
        at, share, _ = samples(a, nv, points)
        self.planes = planes_through(at, turns)
        self.weight = np.sqrt(np.repeat(share / share.sum(), turns) / turns)
        self.held = np.concatenate([w @ (l @ part.T > 0) for part in np.array_split(self.planes, 8)])

    def residual(self, x):
        try:
            m = np.linalg.inv(world_to_lobe(x, self.a, self.nv))
        except np.linalg.LinAlgError:
            return np.full(len(self.held) + 1, 10.0)
        # The last one: what the lobe holds below the surface, where nothing is reflected.
        leak = 1 - beyond(m, np.array([0.0, 0.0, 1.0]))
        return np.append((beyond(m, self.planes) - self.held) * self.weight, 1.5 * leak)

    def fit(self, starts):
        best = None
        for start in starts:
            r = least_squares(self.residual, start, method="lm", max_nfev=800)
            if r.x[0] < 0:  # the same lobe, its first axis turned about
                r.x[:2] *= -1
            if best is None or r.cost < best[0] * 0.999:
                best = (r.cost, r.x)
        return best


def smooth(nv):
    return np.array([nv, 0.0, 2 * nv, 2.0])


def grid(n):
    u = np.arange(n) / (n - 1)
    return np.clip(u * u, LEAST_NV, MOST_NV), np.maximum(u * u, LEAST_A)


def row(args):
    n, j = args
    nvs, widths = grid(n)
    a = widths[j]
    out = np.zeros((n, 9))
    last = None
    for i in reversed(range(n)):
        nv = nvs[i]
        cell = Cell(a, nv)
        starts = [last] if last is not None else [smooth(nv)]
        if last is not None:
            starts += [smooth(max(nv, 0.05)), np.array([max(nv, 0.35), -0.6, 1.2 * max(nv, 0.1), 1.6])]
        cost, x = cell.fit(starts)
        last = x
        out[i] = [*x, cell.e0, cell.e1, cell.mean, 0.0, np.sqrt(2 * cost)]
    return out


def build(n, jobs):
    with multiprocessing.Pool(jobs) as pool:
        return np.stack(pool.map(row, [(n, j) for j in range(n)], chunksize=1))


def packed(table):
    x = np.clip(np.round(table[..., :4] / RANGE * 32767), -32767, 32767).astype(np.int64) & 0xFFFF
    e = np.clip(np.round(table[..., 4:8] * 65535), 0, 65535).astype(np.int64)
    return np.concatenate([x, e], -1).reshape(-1)


def main():
    here = Path(__file__).resolve()
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--size", type=int, default=32)
    p.add_argument("--out", type=Path, default=here.parents[2] / "cpp/render/light/src/lobe_table.inc")
    p.add_argument("--raw", type=Path, help="also the numbers before rounding, for a study")
    o = p.parse_args()
    table = build(o.size, o.jobs)
    if o.raw:
        np.save(o.raw, table)
    print("largest |x|", np.abs(table[..., :4]).max(axis=(0, 1)), "worst fit", table[..., 8].max())
    words = packed(table)
    lines = [", ".join(f"0x{w:04x}" for w in words[k:k + 16]) + "," for k in range(0, len(words), 16)]
    o.out.parent.mkdir(parents=True, exist_ok=True)
    o.out.write_text(f"// {o.size} x {o.size} cells of eight. Written by shaders/light/fit_lobes.py.\n" + "\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
