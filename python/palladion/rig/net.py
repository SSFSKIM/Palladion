"""The net under a drawing that bends: triangles whose corners go where the drawing goes, so that a paint can lie on the
drawing as it was at rest and bend with it (the engine's `RestMesh`; a light, a picture, the grain of a paper).

The net never shows. The outline alone is the drawing's edge, so the triangles needn't follow it: they are the squares of a
grid that the drawing touches, smaller where it bends more. A square whose neighbour is smaller has the neighbour's corners
on its sides too, so no side has a gap, whatever the pose."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Callable, Sequence

import numpy as np

from palladion.rig.bend import TOLERANCE
from palladion.rig.light import covered

#: How far off its place a paint may lie: a pixel of a 4K frame. An arm of two bones then takes some 570 triangles; half of it
#: would take twice as many.
SLACK = 10 * TOLERANCE


@dataclass(frozen=True)
class Net:
    """`places` the corners at rest (n x 2), `triangles` three corners each, a later one lying over an earlier, and each
    corner's `weights`, a row a corner, by the way of bending that the drawing has too."""

    places: np.ndarray
    triangles: np.ndarray
    weights: np.ndarray

    def bent(self, moves) -> np.ndarray:
        """The corners in a pose, in numbers."""
        return self.places + self.weights @ np.asarray(moves, dtype=np.float64)

    def at_rest(self, points, moves) -> np.ndarray:
        """Where points of the bent drawing lay at rest: by the last triangle that holds each, and NaN outside of all."""
        now, p = self.bent(moves), np.asarray(points, dtype=np.float64).reshape(-1, 2)
        a, b, c = (now[self.triangles[:, i]] for i in range(3))
        out = np.full(p.shape, np.nan)
        twice = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        good = np.flatnonzero(twice != 0)
        for i, q in enumerate(p):
            u = ((q[0] - a[good, 0]) * (c[good, 1] - a[good, 1]) - (q[1] - a[good, 1]) * (c[good, 0] - a[good, 0])) / twice[good]
            v = ((b[good, 0] - a[good, 0]) * (q[1] - a[good, 1]) - (b[good, 1] - a[good, 1]) * (q[0] - a[good, 0])) / twice[good]
            held = np.flatnonzero((u >= -1e-9) & (v >= -1e-9) & (u + v <= 1 + 1e-9))
            if len(held):
                k = held[-1]
                out[i] = np.array([1 - u[k] - v[k], u[k], v[k]]) @ self.places[self.triangles[good[k]]]
        return out


def net(outlines: Sequence[tuple], way, *, moves: Sequence[np.ndarray], margin: float = 0.0, tolerance: float = SLACK,
        over: Callable[[np.ndarray], np.ndarray] | None = None) -> Net:
    """The net under a part: `outlines` its (verbs, points) at rest, `way` what bends them, `moves` the poses it will take, as
    `bendable` has them. Between its corners a triangle is off the true bend by `tolerance` at most.

    `margin` is how far beyond the outlines something of the part can be drawn: half the width of its widest stroke.
    `over` says for places at rest which lie over which where the part folds onto itself, the greater over the smaller: for
    an arm `lambda p: chain.place(p)[0]`, the forearm over the upper arm."""
    points = np.concatenate([np.asarray(p, float).reshape(-1, 2) for _, p in outlines])
    low, high = points.min(0), points.max(0)
    size = float((high - low).max())
    if not size > 0:
        raise ValueError("net: the outlines enclose nothing")
    fine = 64  # the smallest square there can be, as a share of the part
    unit = size / fine
    pad = int(np.ceil(margin / unit)) + 1
    count = np.ceil((high - low) / unit).astype(int) + 2 * pad
    top = 16
    count = (np.ceil(count / top) * top).astype(int)
    corner = (low + high) / 2 - count * unit / 2
    touched = covered(outlines, (*corner, *(corner + count * unit)), (int(count[1]) * 4, int(count[0]) * 4))[::-1] > 0  # rows from below
    from scipy import ndimage

    near = ndimage.distance_transform_edt(~touched) * unit / 4 <= margin + unit / 2
    near = near.reshape(count[1], 4, count[0], 4).any((1, 3))
    poses = [np.asarray(m, dtype=np.float64) for m in moves]

    def off(x, y, w):
        """For squares: how far their two triangles miss the bend, at the worst of the middles of sides and square."""
        at = np.array([(0, 0), (1, 0), (1, 1), (0, 1), (.5, 0), (1, .5), (.5, 1), (0, .5), (.5, .5)])
        p = corner + (np.stack([x, y], 1)[:, None] + at * w) * unit
        weights = way.weights(p.reshape(-1, 2)).reshape(len(x), 9, -1)
        ends = weights[:, :4]
        middles = np.stack([ends[:, 0] + ends[:, 1], ends[:, 1] + ends[:, 2], ends[:, 2] + ends[:, 3], ends[:, 3] + ends[:, 0], ends[:, 0] + ends[:, 2]], 1) / 2
        miss = weights[:, 4:] - middles
        return np.max([np.linalg.norm(miss @ m, axis=-1).max(1) for m in poses], axis=0) if poses else np.zeros(len(x))

    squares, w = [], top
    y, x = (v.ravel() * top for v in np.mgrid[:count[1] // top, :count[0] // top])
    while len(x):
        has = np.array([near[b:b + w, a:a + w].any() for a, b in zip(x, y)])
        x, y = x[has], y[has]
        split = off(x, y, w) > tolerance if w > 1 and len(x) else np.zeros(len(x), bool)
        squares += [(a, b, w) for a, b in zip(x[~split], y[~split])]
        x, y, w = x[split], y[split], w // 2
        x, y = np.concatenate([x, x + w, x, x + w]), np.concatenate([y, y, y + w, y + w])
    index: dict = {}
    for a, b, w in squares:
        for q in ((a, b), (a + w, b), (a + w, b + w), (a, b + w)):
            index.setdefault((2 * q[0], 2 * q[1]), len(index))
    triangles = []
    for a, b, w in squares:
        ring = []
        for (p, q), (dx, dy) in zip(((a, b), (a + w, b), (a + w, b + w), (a, b + w)), ((1, 0), (0, 1), (-1, 0), (0, -1))):
            ring += [k for i in range(w) if (k := index.get((2 * (p + i * dx), 2 * (q + i * dy)))) is not None]
        if len(ring) == 4:  # the diagonal goes to and fro, so that no pose leans one way
            i, j, k, l = ring if (a // w + b // w) % 2 else ring[1:] + ring[:1]
            triangles += [(i, j, k), (i, k, l)]
        else:
            middle = index.setdefault((2 * a + w, 2 * b + w), len(index))
            triangles += [(middle, ring[i], ring[(i + 1) % len(ring)]) for i in range(len(ring))]
    places = corner + np.array(list(index), dtype=np.float64) / 2 * unit
    triangles = np.array(triangles, dtype=np.uint32)
    if over is not None:
        middle = places[triangles].mean(1)
        cell = np.clip(((middle - corner) / unit * 4).astype(int), 0, np.array(touched.shape)[::-1] - 1)
        inside = touched[cell[:, 1], cell[:, 0]]  # what lies past the outline is over what is behind, and under its own part
        step = np.asarray(over(middle), dtype=float)
        step = np.floor((step - step.min()) / (np.ptp(step) or 1) * 12)
        triangles = triangles[np.lexsort((inside, step))]
    return Net(places, triangles, way.weights(places))
