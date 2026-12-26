"""How near a camera comes to the solids of its scene, on its whole way: what its near end goes by (`Camera._reach_out`)."""

from __future__ import annotations

from collections.abc import Callable
from typing import NamedTuple

import numpy as np

from palladion.core import nodes as N
from palladion.core.lighting import _Start, _Unknown, preorder
from palladion.core.tables import Copies
from palladion.ir import schema_fb as fb


class Way(NamedTuple):
    """A way of the camera: where it is, n x 3, at each of n shares of it; and shares between which it goes smoothly."""

    at: Callable[[np.ndarray], np.ndarray]
    shares: np.ndarray


class Solid(NamedTuple):
    """One that stands still: its place, 4 x 4, and as it was made its points, n x 3, the corners of its triangles, m x 3, and
    the two of the box about it."""

    place: np.ndarray
    points: np.ndarray
    corners: np.ndarray
    low: np.ndarray
    high: np.ndarray


def solids(root: N.Node, moved: set) -> list[Solid]:
    """The solids that stand still. `moved`: the nodes that animations move, by their ids. What moves, what follows a value, what is
    copied and what is a formula is left out."""
    start, places, out = _Start(), [], []
    for n, parent in preorder(root):
        above = np.eye(4) if parent < 0 else places[parent]
        place = None
        if above is not None and id(n) not in moved and not isinstance(n, Copies) and not any(
                isinstance(v, N.Expr) for p in _PLACES for v in _all(n.base(p))):
            try:
                place = above @ start.placed(n)
            except (_Unknown, RecursionError, TypeError):
                pass
        places.append(place)
        if place is None or not isinstance(n, N.Surface) or n.mesh is None or n.domain == fb.RadiometricDomain.DisplayReferred:
            continue
        points = n.mesh[0].reshape(-1, 3)
        if len(points) and np.isfinite(place).all() and abs(np.linalg.det(place[:3, :3])) > 0:
            out.append(Solid(place, points, n.mesh[1].reshape(-1, 3), points.min(0).astype(float), points.max(0).astype(float)))
    return out


_PLACES = ("translation", "rotation", "angle", "skew", "scale")


def _all(v) -> tuple:
    return tuple(v) if isinstance(v, tuple | list) else (v,)


def nearest(ways: list[Way], of: list[Solid], within: float) -> float:
    """The least distance from the camera, on its `ways`, to the box about any of the solids `of`; infinite where that is over
    `within`, and where the camera goes through one of them. That one is cut open as it passes, which is how it is meant, and a
    nearer near end for the sake of another would show more of it. One that has the camera in its box and is not gone through, a
    room or a ring, doesn't count."""
    least, met = within, []
    for solid in of:
        off = min(_off(way, solid, within) for way in ways)
        if off > 0:
            least = min(least, off)
        else:
            met.append(solid)
    return least if least < within and not any(_through(way, solid) for solid in met for way in ways) else np.inf


def _off(way: Way, solid: Solid, within: float) -> float:
    """How far `way` stays off the box about `solid`, no more than that and within a twentieth of it; 0 where it may touch it, and
    infinite where that is over `within`."""
    back = np.linalg.inv(solid.place)
    size, axes = np.linalg.norm(solid.place[:3, :3], axis=0), solid.place[:3, :3].T @ solid.place[:3, :3]
    if np.abs(axes - np.diag(np.diag(axes))).max() > 1e-9 * np.abs(axes).max():  # sheared: no farther than this, then
        size = np.full(3, np.linalg.svd(solid.place[:3, :3], compute_uv=False)[-1])

    def off(points):
        at = points @ back[:3, :3].T + back[:3, 3]
        return np.linalg.norm((at - np.clip(at, solid.low, solid.high)) * size, axis=-1)

    s, p = way.shares, way.at(way.shares)
    for _ in range(_ROUNDS):
        most = float(off(p).min())
        if most == 0:
            return 0.0
        a, b = _pieces(p)
        near = np.minimum(off(a), off(b)) - np.linalg.norm(b - a, axis=1)
        bent, between, q = _bent(way, s, a, b)
        near -= bent
        close = np.flatnonzero(near < min(most, within))
        if not len(close):
            return most if most < within else np.inf
        u, v = np.zeros(len(close)), np.ones(len(close))
        a, b = a[close], b[close]
        for _ in range(60):  # the box is convex, so along a straight piece the distance to it falls and then rises
            x, y = u + (v - u) / 3, v - (v - u) / 3
            first = off(a + (b - a) * x[:, None]) <= off(a + (b - a) * y[:, None])
            u, v = np.where(first, u, x), np.where(first, y, v)
        d = np.minimum(np.minimum(off(a), off(b)), off(a + (b - a) * (0.5 * (u + v))[:, None]))
        most = min(most, float((d + bent[close]).min()))
        least = min(most, float((d - bent[close]).min()))
        if least >= within:
            return np.inf
        if least >= 0.95 * most:
            return least
        if len(s) < 2 or most < 1e-13 * max(float(np.abs(a).max()), float(np.abs(solid.place[:3, 3]).max())):
            return 0.0
        split = np.zeros(len(near), bool)
        split[close[d - bent[close] < 0.95 * most]] = True
        s, p = _split(s, p, between, q, split)
    return 0.0


_ROUNDS = 40


def _pieces(p: np.ndarray) -> tuple:
    return (p[:-1], p[1:]) if len(p) > 1 else (p, p)


def _bent(way: Way, s: np.ndarray, a: np.ndarray, b: np.ndarray) -> tuple:
    """How far `way` leaves the straight pieces from `a` to `b`, at the shares `s`, at most; and three shares inside each, with where
    it is there."""
    if len(s) < 2:
        return np.zeros(1), None, None
    between = s[:-1, None] + (s[1:] - s[:-1])[:, None] * np.array([0.25, 0.5, 0.75])
    q = way.at(between.ravel()).reshape(-1, 3, 3)
    along, off = (b - a)[:, None], q - a[:, None]
    long = np.maximum((along * along).sum(2), 1e-300)
    away = np.linalg.norm(off - along * np.clip((off * along).sum(2) / long, 0, 1)[..., None], axis=2).max(1)
    return 2 * away + 1e-15 * np.maximum(np.abs(a), np.abs(b)).max(1), between, q


def _split(s, p, between, q, which) -> tuple:
    """The shares `s` and the places `p` with those inside the pieces `which` among them."""
    at = np.repeat(np.flatnonzero(which) + 1, 3)
    return np.insert(s, at, between[which].ravel()), np.insert(p, at, q[which].reshape(-1, 3), axis=0)


def _through(way: Way, solid: Solid) -> bool:
    """Whether `way` goes through a side of `solid`. True as well where that would take long to find out."""
    back = np.linalg.inv(solid.place)
    size = float(np.linalg.norm((solid.high - solid.low) * np.linalg.norm(solid.place[:3, :3], axis=0)))

    def close(a, b, by=0.0):
        """Which pieces, `by` thick, may touch the box."""
        a, b = (x @ back[:3, :3].T + back[:3, 3] for x in (a, b))
        by = np.reshape(by, (-1, 1)) * np.linalg.norm(back[:3, :3], axis=1)
        return ((np.minimum(a, b) - by <= solid.high) & (np.maximum(a, b) + by >= solid.low)).all(1)

    s, p = way.shares, way.at(way.shares)
    for _ in range(_ROUNDS):
        a, b = _pieces(p)
        bent, between, q = _bent(way, s, a, b)
        split = (bent > 1e-7 * size) & close(a, b, bent)
        if not split.any():
            break
        if len(s) > 20000:
            return True
        s, p = _split(s, p, between, q, split)
    which = close(a, b) & (a != b).any(1)
    a, b = (x[which] @ back[:3, :3].T + back[:3, 3] for x in (a, b))
    if len(a) * len(solid.corners) > 1e9:
        return True
    corners = solid.points[solid.corners].astype(float)
    low, high = corners.min(1), corners.max(1)
    for p, q in zip(a, b, strict=True):
        at = corners[((np.minimum(p, q) <= high) & (np.maximum(p, q) >= low)).all(1)]
        if not len(at):
            continue
        # On both sides of the triangle's plane, and round the same way seen from each of its three sides.
        e, f, d = at[:, 1] - at[:, 0], at[:, 2] - at[:, 0], q - p
        n = np.cross(e, f)
        down = -(n @ d)
        with np.errstate(divide="ignore", invalid="ignore"):
            t = ((p - at[:, 0]) * n).sum(1) / down
            turn = np.cross(p - at[:, 0], d)
            u, v = (f * turn).sum(1) / down, -(e * turn).sum(1) / down
        if ((t >= 0) & (t <= 1) & (u >= -1e-9) & (v >= -1e-9) & (u + v <= 1 + 1e-9)).any():
            return True
    return False


__all__ = ["Solid", "Way", "nearest", "solids"]
