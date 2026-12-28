"""Offline linear residual fits. All arrays are H,W or H,W,C; input is pre-look.
Fit the change to a sharp signal, not the signal itself. No reference inputs.
"""

from dataclasses import dataclass

import numpy as np
from scipy.ndimage import map_coordinates, uniform_filter


def luma(x):
    return (0.2627 * x[..., 0] + 0.6780 * x[..., 1] + 0.0593 * x[..., 2]).astype(np.float32)


def mean(x, r):
    if not r:
        return x
    return uniform_filter(x, size=(2 * r + 1, 2 * r + 1) + (1,) * (x.ndim - 2), mode="reflect")


def fit(x, y, w, r, ridge=0.005):
    """Window regression with one design for three outputs.

    A centered covariance for stability. The diagonal penalty follows local
    feature scale. A second window averages *coefficients*, not estimates,
    so a discontinuity the predictors explain is not blurred twice.
    """
    h, b, d = x.shape
    floor = np.float32(1e-7)
    w = w.astype(np.float32)
    z = 1 / np.maximum(mean(w, r), floor)

    def avg(t):
        return mean(w * t, r) * z

    mx = np.stack([avg(x[..., i]) for i in range(d)], axis=-1)
    my = np.stack([avg(y[..., i]) for i in range(3)], axis=-1)
    cov = np.empty((h, b, d, d), np.float32)
    rhs = np.empty((h, b, d, 3), np.float32)
    for i in range(d):
        xi = x[..., i]
        for j in range(i + 1):
            v = avg(xi * x[..., j])
            diff = v - mx[..., i] * mx[..., j]
            if i == j:
                diff = diff.clip(0) + ridge * (v + 0.0001) + floor
            cov[..., i, j] = cov[..., j, i] = diff
        for k in range(3):
            rhs[..., i, k] = avg(xi * y[..., k]) - mx[..., i] * my[..., k]
    beta = np.empty_like(rhs)
    for i in range(0, h, 40):
        region = slice(i, i + 40)
        beta[region] = np.linalg.solve(cov[region], rhs[region])
    del rhs, cov
    bias = my - np.einsum("...d,...dc->...c", mx, beta)
    return mean(bias, r) + np.einsum("...d,...dc->...c", x, mean(beta, r))


def features(base, albedo, metal, normal, z, rough, which):
    # A feature varies across the image, not across rays from one pixel.
    out = [luma(base)]
    if which != "lamp":
        out.extend([luma(albedo), luma(metal)])
    if which == "shape":
        out.extend([*np.moveaxis(normal, -1, 0), np.log1p(z.clip(0)), rough])
    return np.stack(out, axis=-1).astype(np.float32)


def warp(x, yx, nearest=False):
    """yx is a map *from* the target centre to the donor in pixel index space."""

    def fetch(channel):
        return map_coordinates(channel, yx, order=0 if nearest else 1, mode="constant", cval=0.0, prefilter=False)

    if x.ndim == 2:
        return fetch(x)
    return np.stack([fetch(x[..., i]) for i in range(x.shape[-1])], axis=-1)


@dataclass
class Pixel:
    full: np.ndarray  # H,W,4,3 light in the four quarters
    quiet: np.ndarray  # glow + direct, no occlusion
    shaded: np.ndarray  # glow + direct, shadowed
    cover: np.ndarray  # H,W,4
    albedo: np.ndarray  # H,W,3
    metal: np.ndarray
    normal: np.ndarray
    z: np.ndarray  # H,W
    rough: np.ndarray
    variance: np.ndarray  # luminance variance of mean of indirect
    matte: np.ndarray  # integral from the first matte continuation
    reflected: np.ndarray  # and mirror
    own: np.ndarray  # H,W,3 emissive
    direct_var: np.ndarray

    def carry(self, part):
        return getattr(self, part).mean(axis=2)

    def base(self, part):
        return self.carry(part)


def rebuild(p, base, delta):
    """A single fitted correction to the mean, lifting quarters in
    proportion to coverage and darkening in proportion to their light.
    Keep shadow boundaries and glint masks in the sharp base.
    """
    q = getattr(p, base)
    weight = p.cover / np.maximum(p.cover.mean(axis=2, keepdims=True), 1e-6)
    scale = np.maximum(1 + np.minimum(delta, 0.0) / np.maximum(q.mean(axis=2), 1e-7), 0.0)
    return q * scale[:, :, None] + np.maximum(delta, 0.0)[:, :, None] * weight[..., None]


def joint_fit(p, kind, radii, part="shaded", ridge=0.005):
    """Vary the basis at fixed source samples, not the reference."""
    direct = p.base(part)
    ind = p.carry("full") - direct
    x = features(p.base("quiet"), p.albedo, p.metal, p.normal, p.z, p.rough, kind)
    w = (p.cover.mean(axis=-1) > 0).astype(np.float32)
    for r in radii:
        yield r, fit(x, ind, w, r, ridge)
