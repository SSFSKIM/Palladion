"""The cut of a cloth: a flat outline filled with triangles that are even and have no directions of their own. Along straight
rows of triangles a sheet would rather fold, and a stiff one wouldn't fold across them at all."""

from __future__ import annotations

import functools

import numpy as np


def _cross(a, b):
    return a[..., 0] * b[..., 1] - a[..., 1] * b[..., 0]


def along(rim: np.ndarray, spacing: float) -> np.ndarray:
    """The points of a closed line of straight pieces, and between them as many as leave no two further apart than `spacing`."""
    out = []
    for a, b in zip(rim, np.roll(rim, -1, 0), strict=True):
        n = max(1, round(float(np.hypot(*(b - a))) / spacing))
        out.append(a + (b - a) * (np.arange(n) / n)[:, None])
    return np.concatenate(out)


def _inside(p: np.ndarray, rims: list[np.ndarray]) -> np.ndarray:
    """Which places lie within the closed lines, a hole being one within another."""
    out = np.zeros(len(p), bool)
    for rim in rims:
        lines = np.concatenate([rim, np.roll(rim, -1, 0)], 1)
        lines = lines[lines[:, 1] != lines[:, 3]]
        order = np.argsort(p[:, 1], kind="stable")
        y = p[order, 1]
        for x0, y0, x1, y1 in lines:  # each crosses a band of heights alone
            a, b = np.searchsorted(y, sorted((y0, y1)), "right" if y1 > y0 else "right")
            at = order[a:b]
            out[at] ^= p[at, 0] < (x1 - x0) * (p[at, 1] - y0) / (y1 - y0) + x0
    return out


def fill(rims: list[np.ndarray], spacing: float) -> tuple[np.ndarray, np.ndarray]:
    """Points, those of the lines first, and triangles, counter-clockwise. The same for the same lines, everywhere."""
    from scipy.spatial import Delaunay, cKDTree

    edge = np.concatenate(rims)
    low, high = edge.min(0), edge.max(0)
    size = high - low
    ny, nx = max(2, round(size[1] / (spacing * 3**.5 / 2))), max(2, round(size[0] / spacing))
    j, i = np.divmod(np.arange((ny + 1) * (nx + 1)), nx + 1)
    p = np.stack([(i + .5 * (j % 2)) * size[0] / nx, j * size[1] / ny], 1) + low
    p += np.random.default_rng(1).uniform(-.3, .3, p.shape) * spacing
    p = p[_inside(p, rims)]
    p = p[cKDTree(edge).query(p)[0] > .62 * spacing]
    p, own = np.concatenate([edge, p]), len(edge)

    def triangles() -> np.ndarray:
        f = Delaunay(p).simplices.astype(np.int64)
        a = _cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
        f = np.where((a < 0)[:, None], f[:, [0, 2, 1]], f)[np.abs(a) > 1e-3 * spacing * spacing]
        return f[_inside(p[f].mean(1), rims)]

    for step in range(12):  # each point to the middle of the triangles round it
        if step in (0, 1, 3, 6):
            f = triangles()
        a = _cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
        c = p[f].mean(1) * a[:, None]
        weight = np.bincount(f.ravel(), np.repeat(a, 3), len(p))
        q = np.stack([np.bincount(f.ravel(), np.repeat(c[:, k], 3), len(p)) for k in (0, 1)], 1)
        p[own:] = (q / np.maximum(weight, 1e-300)[:, None])[own:]
    f = triangles()
    used = np.zeros(len(p), bool)
    used[f] = True
    lines, start = [], 0
    for rim in rims:
        n = np.arange(start, start + len(rim))
        lines.append(np.stack([n, np.roll(n, -1)], 1))
        start += len(rim)
    lines, sides = np.sort(np.concatenate(lines), 1), np.sort(np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1)
    if not used.all() or not np.isin(lines @ (len(p), 1), sides @ (len(p), 1)).all():
        raise ValueError(f"the outline is too narrow or too winding for points {spacing:g} m apart; give a smaller spacing=")
    return p, f


@functools.lru_cache(maxsize=16)
def _kept(rims: tuple[bytes, ...], spacing: float):
    p, f = fill([along(np.frombuffer(r).reshape(-1, 2), spacing) for r in rims], spacing)
    p.setflags(write=False)
    f.setflags(write=False)
    return p, f


def cut(rims: list[np.ndarray], spacing: float) -> tuple[np.ndarray, np.ndarray]:
    """`fill` of closed lines given by their corners; several cloths of one cut are one."""
    return _kept(tuple(np.ascontiguousarray(r, float).tobytes() for r in rims), float(spacing))


def rim_edges(faces: np.ndarray) -> np.ndarray:
    """The edges that have one triangle alone: n x 2."""
    e = np.sort(np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]]), 1)
    one, n = np.unique(e, axis=0, return_counts=True)
    return one[n == 1]
