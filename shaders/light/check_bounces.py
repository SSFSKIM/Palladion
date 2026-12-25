#!/usr/bin/env python3
"""How near mirrored.slang's manyBounces is to light that really bounces between a rough surface's slopes.

    tools/env python3 shaders/light/check_bounces.py          (a few seconds)

Rays go from the eye to a surface of GGX slopes at random heights and on from slope to slope until they leave (Heitz, Hanika,
d'Eon, Dachsbacher, "Multiple-Scattering Microfacet BSDFs with the Smith Model", 2016), taking Schlick's Fresnel at each.
In a light of one from all sides what a ray is worth as it leaves is what the surface mirrors.
"""
import numpy as np

from fit_shares import shares

RAYS, F0 = 150_000, np.array([0.04, 0.1, 0.3, 0.5, 0.7, 0.9, 1.0])


def smith(w, a):
    c = w[:, 2]
    return 0.5 * (-1 + np.where(c >= 0, 1.0, -1.0) * np.sqrt(1 + a * a * np.maximum(1 - c * c, 0) / np.maximum(c * c, 1e-18)))


def climb(w, height, a, u):
    """The height (evenly spread over -1 to 1) of the next slope a ray along w meets; inf where it leaves."""
    under, lam = np.clip(0.5 * (height + 1), 0, 1), smith(w, a)
    leaves = (w[:, 2] > 0.9999) | (u > 1 - np.where(w[:, 2] > 0, under ** np.maximum(lam, 0), 0))
    with np.errstate(all="ignore"):
        met = 2 * np.minimum(under / (1 - u) ** (1 / lam), 1) - 1
    met = np.where(np.abs(w[:, 2]) < 1e-5, height, np.where(w[:, 2] < -0.9999, 2 * u * under - 1, met))
    return np.where(leaves, np.inf, met)


def slope(wi, a, u, v):
    """The normal of a slope as wi sees them."""
    s = wi * (a, a, 1.0)
    s /= np.linalg.norm(s, axis=1, keepdims=True)
    z = (1 - v) * (1 + s[:, 2]) - s[:, 2]
    r = np.sqrt(np.clip(1 - z * z, 0, 1))
    h = (np.stack([r * np.cos(2 * np.pi * u), r * np.sin(2 * np.pi * u), z], -1) + s) * (a, a, 1.0)
    h[:, 2] = np.maximum(h[:, 2], 1e-12)
    return h / np.linalg.norm(h, axis=1, keepdims=True)


def mirrored(a, nv, rng):
    w, height = np.tile([-np.sqrt(1 - nv * nv), 0.0, -nv], (RAYS, 1)), np.ones(RAYS)
    worth, total = np.ones((RAYS, len(F0))), np.zeros(len(F0))
    for _ in range(64):
        height = climb(w, height, a, rng.random(len(w)))
        on = np.isfinite(height)
        total += worth[~on].sum(0)
        w, height, worth = w[on], height[on], worth[on]
        if not len(w):
            break
        m = slope(-w, a, rng.random(len(w)), rng.random(len(w)))
        c = -(w * m).sum(1)
        w = w + 2 * c[:, None] * m
        w /= np.linalg.norm(w, axis=1, keepdims=True)
        worth = worth * (F0 + (1 - F0) * np.clip(1 - c, 0, 1)[:, None] ** 5)
    return total / RAYS


def main():
    rng = np.random.default_rng(1)
    apart = {"one bounce": [], "Turquin's": [], "manyBounces": []}
    for a in (0.05, 0.15, 0.3, 0.5, 0.7, 0.85, 1.0):
        for nv in (0.05, 0.15, 0.3, 0.5, 0.75, 1.0):
            whole, edge = shares(a, nv)
            once, lost, leaves = F0 * (whole - edge) + edge, 1 / whole - 1, np.sqrt(whole)
            want = mirrored(a, nv, rng)
            apart["one bounce"].append(once - want)
            apart["Turquin's"].append(once * (1 + F0 * lost) - want)
            apart["manyBounces"].append(once * (1 + F0 * lost * leaves / (1 - F0 * (1 - leaves))) - want)
    for name, e in apart.items():
        e = np.array(e)
        print(f"{name:12s} off by {np.sqrt((e**2).mean()):.4f} of the light (rms), at most {np.abs(e).max():.4f}; by f0",
              ", ".join(f"{f:g}: {np.sqrt((x**2).mean()):.4f}" for f, x in zip(F0, e.T)))


if __name__ == "__main__":
    main()
