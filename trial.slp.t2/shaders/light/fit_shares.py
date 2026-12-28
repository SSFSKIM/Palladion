#!/usr/bin/env python3
"""Fits what shaders/common/palladion/mirrored.slang computes: how much of a light that is equal on all sides one bounce off a surface mirrors.

    tools/env python3 shaders/light/fit_shares.py [--jobs N]          (about a core minute; prints the shader's numbers)

The model is fit_lobes.py's: GGX with height-correlated Smith visibility and Schlick's Fresnel. For a view at nv from the
normal and a width a (roughness squared),
    whole = the integral of D V cos(l),    edge = the same with the weight (1 - vh)^5,
and a surface of the colour f0 mirrors f0 (whole - edge) + edge. The two are smooth functions of a and of
u = a / (a + nv), which spreads out the corner where both are small; with z = sqrt(1 - u) and r = sqrt(a):
    whole = 1 - u (1 - u) P(z, a),    edge = (1 - nv)^5 / (1 + u Q(u, r)),
so that a polished surface has exactly 1 and Schlick's own (1 - nv)^5. P is a polynomial of degrees 4 and 3, Q of 3 and 3,
fitted for the smallest largest error (Lawson's weights): of whole's as a share of itself, as metal is divided by it.
Views nearer to the edge than nv = 0.002 count less: they are a small part of one pixel.
"""
import argparse
import multiprocessing

import numpy as np


def shares(a, nv, n=512, m=384):
    """whole and edge. Slopes are drawn from D cos(h) with their steepest ones spread out, or grazing views lose 2%."""
    s = ((np.arange(n) + 0.5) / n)[:, None]
    p = np.pi * (np.arange(m) + 0.5) / m
    t = a * np.sqrt(1 - s * s) / s
    c = 1 / np.sqrt(1 + t * t)
    vh = t * c * np.cos(p) * np.sqrt(1 - nv * nv) + c * nv
    nl = 2 * vh * c - nv
    ok = (nl > 0) & (vh > 0)
    nl = np.where(ok, nl, 1.0)
    a2 = a * a
    visible = 0.5 / (nl * np.sqrt(nv * nv * (1 - a2) + a2) + nv * np.sqrt(nl * nl * (1 - a2) + a2))
    w = np.where(ok, visible * nl * 4 * vh / c * 2 * s, 0.0) / (n * m)
    return w.sum(), (w * np.clip(1 - vh, 0, 1) ** 5).sum()


def one(x):
    return shares(*x)


def powers(x, nx, y, ny):
    return np.stack([x**i * y**j for i in range(nx + 1) for j in range(ny + 1)], -1)


def smallest_largest(columns, target, error_of, start, rounds=600):
    """The coefficients whose largest error is least. error_of(sum) is the error that counts, start its slope."""
    size = np.abs(columns).max(0)
    columns = columns / size
    w, slope, best = np.ones(len(target)), start, None
    for _ in range(rounds):
        k = np.sqrt(w) * slope
        c = np.linalg.lstsq(columns * k[:, None], target * k, rcond=None)[0]
        e = np.abs(error_of(columns @ c))
        if best is None or e.max() < best[0]:
            best = e.max(), c / size
        w *= e / e.max() + 1e-3
        w /= w.sum()
    return best[1]


P_DEGREES, Q_DEGREES = (4, 3), (3, 3)


def whole_of(c, a, nv):
    u = a / (a + nv)
    return 1 - u * (1 - u) * (powers(np.sqrt(1 - u), P_DEGREES[0], a, P_DEGREES[1]) @ c)


def edge_of(c, a, nv):
    u = a / (a + nv)
    return (1 - nv) ** 5 / (1 + u * (powers(u, Q_DEGREES[0], np.sqrt(a), Q_DEGREES[1]) @ c))


def main():
    o = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    o.add_argument("--jobs", type=int, default=2)
    o = o.parse_args()
    grid = [(a, n) for a in np.maximum(np.linspace(0, 1, 65) ** 2, 0.002) for n in [1e-4, 2.5e-4, 5e-4, 1e-3, 2e-3, *np.linspace(0, 1, 81)[4:] ** 2]]
    rng = np.random.default_rng(1)
    check = [(max(x * x, 0.002), max(y * y, 1e-4)) for x, y in rng.random((2500, 2))]
    with multiprocessing.Pool(o.jobs) as pool:
        got = np.array(pool.map(one, grid + check, chunksize=16))
    (a, nv), (whole, edge) = np.array(grid).T, got[: len(grid)].T
    u, count = a / (a + nv), np.clip(nv / 0.002, 0.25, 1)

    part = u * (1 - u)
    p = smallest_largest(powers(np.sqrt(1 - u), P_DEGREES[0], a, P_DEGREES[1]) * part[:, None], 1 - whole,
                         lambda x: (x - (1 - whole)) / whole * count, count / whole)
    seen = nv < 0.995
    g5 = np.maximum(1 - nv, 1e-3) ** 5
    full = np.where(seen, g5 / np.maximum(edge, 1e-15), 1.0)  # what 1 + u Q should be
    q = smallest_largest(powers(u, Q_DEGREES[0], np.sqrt(a), Q_DEGREES[1]) * u[:, None], full - 1,
                         lambda x: np.where(seen, g5 / np.maximum(1 + x, 1e-3) - edge, 0) * count, g5 / full**2 * count * seen)
    p, q = np.array([float(f"{x:.7g}") for x in p]), np.array([float(f"{x:.7g}") for x in q])

    for name, points, values in (("fitted at", grid, got[: len(grid)]), ("elsewhere", check, got[len(grid):])):
        (a, nv), (whole, edge) = np.array(points).T, values.T
        for low, high in ((0, 0.002), (0.002, 0.05), (0.05, 1.01)):
            k = (nv >= low) & (nv < high)
            e, f = whole_of(p, a, nv)[k] / whole[k] - 1, edge_of(q, a, nv)[k] - edge[k]
            print(f"{name}, nv {low} to {high}: whole within {np.abs(e).max():.4f} of itself (rms {e.std():.4f}), "
                  f"edge within {np.abs(f).max():.4f} (rms {f.std():.4f})")
    a, nv = (x.ravel() for x in np.meshgrid(np.linspace(0, 1, 801) ** 2 * 0.998 + 0.002, np.linspace(0.01, 1, 801) ** 2, indexing="ij"))
    print("everywhere: whole", whole_of(p, a, nv).min(), "to", whole_of(p, a, nv).max(), "; edge", edge_of(q, a, nv).min(), "to", edge_of(q, a, nv).max(),
          "; whole - edge at least", (whole_of(p, a, nv) - edge_of(q, a, nv)).min())
    for name, c, (n, m) in (("P by z", p, P_DEGREES), ("Q by u", q, Q_DEGREES)):
        print(name)
        for row in c.reshape(n + 1, m + 1):
            print("    float4(" + ", ".join(f"{x:.7g}" for x in row) + "),")


if __name__ == "__main__":
    main()
