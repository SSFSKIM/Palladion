"""Colours as numbers: a picture looked up, sRGB as Lab and back, and one step from 0 to 1 that begins and ends softly."""

from __future__ import annotations

import numpy as np


def looked_up(picture: np.ndarray, uv: np.ndarray) -> np.ndarray:
    """A picture's values, 0 to 255, between the four points about each place."""
    h, w = picture.shape[:2]
    x, y = np.clip(uv[..., 0], 0, 1) * w - .5, np.clip(uv[..., 1], 0, 1) * h - .5
    i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    a, b = (x - i)[..., None], (y - j)[..., None]
    p = picture if picture.ndim == 3 else picture[..., None]
    at = lambda j, i: p[np.clip(j, 0, h - 1), np.clip(i, 0, w - 1)].astype(float)  # noqa: E731
    return (at(j, i) * (1 - a) + at(j, i + 1) * a) * (1 - b) + (at(j + 1, i) * (1 - a) + at(j + 1, i + 1) * a) * b


_XYZ = np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]]).T / (.9505, 1, 1.089)


def linear(c):
    c = np.asarray(c, float)
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def lab(c: np.ndarray) -> np.ndarray:
    """sRGB from 0 to 1 as CIE Lab, black to white 100."""
    x = linear(c) @ _XYZ
    f = np.where(x > .008856, np.cbrt(np.maximum(x, 0)), 7.787 * x + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def rgb(v: np.ndarray) -> np.ndarray:
    y = (v[..., 0] + 16) / 116
    f = np.stack([y + v[..., 1] / 500, y, y - v[..., 2] / 200], -1)
    x = np.where(f > 6 / 29, np.maximum(f, 0) ** 3, (f - 4 / 29) * 3 * (6 / 29) ** 2)
    out = np.clip(x @ np.linalg.inv(_XYZ), 0, 1)
    return np.where(out <= .0031308, 12.92 * out, 1.055 * out ** (1 / 2.4) - .055)


def step(x, low=0.0, high=1.0):
    t = np.clip((np.asarray(x, float) - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def tones(mine: np.ndarray, many: int = 24) -> tuple[np.ndarray, np.ndarray]:
    """The colours that a thing has, as ``many`` in Lab at most, and which each place of it (``mine``) has."""
    from scipy.cluster.vq import kmeans2
    from scipy.spatial import cKDTree

    pick = np.random.default_rng(0).choice(len(mine), min(30000, len(mine)), replace=False)
    middle = np.unique(mine[pick], axis=0)
    if len(middle) > many:
        middle, _ = kmeans2(mine[pick], many, minit="++", seed=1)
    return middle, cKDTree(middle).query(mine)[1]


def table(middle: np.ndarray, often: np.ndarray, by: np.ndarray, wide: float = 11.0, else_nearest: float = 0.0) -> np.ndarray:
    """What moves colours ``by`` so much at ``middle`` (Lab), as ``often`` as they are, and what lies between by both: for each of 33 steps of red, green
    and blue the colour there. ``else_nearest``: how much one that is like none of them goes as the nearest does, over staying as it is."""
    c = lab(np.stack(np.meshgrid(*[np.linspace(0, 1, 33)] * 3, indexing="ij"), -1).reshape(-1, 3))
    apart = ((c[:, None] - middle) ** 2).sum(2)
    q = np.exp(-apart / (2 * wide ** 2)) * np.sqrt(often / often.max())
    move = (q[..., None] * by).sum(1)
    if else_nearest:
        move += 1e-4 * else_nearest * by[apart.argmin(1)]
    return (c + move / (q.sum(1, keepdims=True) + 1e-4)).reshape(33, 33, 33, 3)


def through(its: np.ndarray, c: np.ndarray) -> np.ndarray:
    """Colours, sRGB from 0 to 1, by a table."""
    from scipy.ndimage import map_coordinates

    at = c.reshape(-1, 3).T * 32
    return np.stack([map_coordinates(its[..., k], at, order=1, mode="nearest") for k in range(3)], 1).reshape(c.shape)
