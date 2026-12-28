#!/usr/bin/env python3
"""Fits what mirrored.slang's mirroredOpen computes: how a mirroring lobe weighs what is open of the sky, given by direction.

    tools/env python3 shaders/light/fit_open.py          (some seconds; prints the shader's numbers)

What is open comes as eight coefficients over the upper half sphere about the normal, in functions even in z and orthonormal
there: with r = sqrt(2), r*.282095; r*.488603 x; the same y; r*.315392 (3zz-1); r*.546274 (xx-yy); the same 2xy;
r*.457046 x (5zz-1); the same y. A lobe's mean of the first is a constant. With the view over x its means of those in y and
in xy are zero, and the others are here: s P(nv, a) for x and x (5zz-1), P for 3zz-1 and s^2 P for xx-yy, where nv is the
view's cosine, s its sine and a GGX's width; so the view's x and y put in for s turn them to any side. One set of means is
by the lobe that `whole` of fit_shares.py sums, one by that of `edge`, whose errors count as much as there is of it.
"""
import numpy as np

R = np.sqrt(2)


def means(a, nv, n=256, m=192):
    """whole, edge, and the four functions' means by the lobe of each. Slopes are drawn as fit_shares.py draws them."""
    s = ((np.arange(n) + 0.5) / n)[:, None]
    p = np.pi * (np.arange(m) + 0.5) / m
    t = a * np.sqrt(1 - s * s) / s
    c, sv = 1 / np.sqrt(1 + t * t), np.sqrt(1 - nv * nv)
    hx, hy = t * c * np.cos(p), t * c * np.sin(p)
    vh = hx * sv + c * nv
    x, y, z = 2 * vh * hx - sv, 2 * vh * hy, 2 * vh * c - nv
    ok = (z > 0) & (vh > 0)
    z, a2 = np.where(ok, z, 1.0), a * a
    visible = 0.5 / (z * np.sqrt(nv * nv * (1 - a2) + a2) + nv * np.sqrt(z * z * (1 - a2) + a2))
    w = np.where(ok, visible * z * 4 * vh / c * 2 * s, 0.0) / (n * m)
    e = w * np.clip(1 - vh, 0, 1) ** 5
    of = [R * 0.488603 * x, R * 0.315392 * (3 * z * z - 1), R * 0.546274 * (x * x - y * y), R * 0.457046 * x * (5 * z * z - 1)]
    return [w.sum(), e.sum()] + [(k * h).sum() / max(k.sum(), 1e-30) for k in (w, e) for h in of]


def main():
    widths, cosines = np.maximum(np.linspace(0, 1, 41) ** 2, 0.002), np.maximum(np.linspace(0, 1, 41) ** 1.5, 1e-3)
    a, nv = (x.ravel() for x in np.meshgrid(widths, cosines, indexing="ij"))
    got = np.array([means(*x) for x in zip(a, nv)])
    s = np.sqrt(1 - nv * nv)
    powers = np.stack([nv**i * a**j for i in range(4) for j in range(4)], -1)
    for lobe, count in (("whole", np.ones_like(a)), ("edge", np.minimum(1, got[:, 1] / 0.05 + 0.02))):
        fits = []
        for k, before in enumerate((s, np.ones_like(s), s * s, s)):
            want, columns = got[:, 2 + k + 4 * (lobe == "edge")], powers * before[:, None]
            c = np.linalg.lstsq(columns * count[:, None], want * count, rcond=None)[0]
            c = np.array([float(f"{x:.6g}") for x in c])
            off = (columns @ c - want) * count
            print(f"{lobe}, {('x', '3zz-1', 'xx-yy', 'x(5zz-1)')[k]}: off by {off.std():.4f} (rms), at most {np.abs(off).max():.3f}")
            fits.append(c)
        for row in np.array(fits).T:
            print("        float4(" + ", ".join(f"{x:.6g}" for x in row) + "),")


if __name__ == "__main__":
    main()
