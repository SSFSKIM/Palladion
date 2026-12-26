"""How near a camera comes to the solids of its scene, on its whole way: what its near end goes by (`Camera._reach_out`)."""

from __future__ import annotations

import numpy as np

from palladion.core import nodes as N
from palladion.core.tables import Copies
from palladion.core.lighting import _Start, _Unknown, preorder
from palladion.ir import schema_fb as fb


def boxes(root: N.Node, moved: set) -> list[tuple[np.ndarray, np.ndarray, np.ndarray]]:
    """Of each solid that stands still: its place, 4 x 4, and the two corners of the box about it as it was made. `moved`: the nodes
    that animations move, by their ids. What moves, what follows a value and what is copied is left out."""
    start, places, out = _Start(), [], []
    for n, parent in preorder(root):
        above = np.eye(4) if parent < 0 else places[parent]
        place = None
        if above is not None and id(n) not in moved and not isinstance(n, Copies) and not any(
                isinstance(v, N.Expr) for p in _PLACES for v in _all(n._props.get(p))):
            try:
                place = above @ start.placed(n)
            except (_Unknown, RecursionError, TypeError):
                pass
        places.append(place)
        if place is None or not isinstance(n, N.Surface) or n.mesh is None or n.domain == fb.RadiometricDomain.DisplayReferred:
            continue
        points = n.mesh[0].reshape(-1, 3)
        if len(points) and np.isfinite(place).all() and abs(np.linalg.det(place[:3, :3])) > 0:
            out.append((place, points.min(0).astype(float), points.max(0).astype(float)))
    return out


_PLACES = (N.P.Translation, N.P.Rotation, N.P.Angle, N.P.Skew, N.P.Scale)


def _all(v) -> tuple:
    return v if isinstance(v, tuple) else () if v is None else (v,)


def nearest(way: np.ndarray, of: list, within: float) -> float:
    """The least distance from the camera's `way`, n x 3, straight from point to point, to any of the boxes `of` that it never
    goes into: infinite where that is over `within`. What it goes into, a room it stands in or a wall it passes through, says nothing of how near
    things may be: such a thing is cut open as the camera passes, and that is how it is meant."""
    least = within
    a, b = (way[:-1], way[1:]) if len(way) > 1 else (way, way)
    for place, low, high in of:
        back = np.linalg.inv(place)
        size = np.linalg.norm(place[:3, :3], axis=0)

        def off(points, back=back, low=low, high=high, size=size):
            at = points @ back[:3, :3].T + back[:3, 3]
            return np.linalg.norm((at - np.clip(at, low, high)) * size, axis=1)

        # The box is convex, so along a straight piece the distance to it falls and then rises.
        ends = np.minimum(off(a), off(b))
        close = ends - np.linalg.norm(b - a, axis=1) < min(least, float(ends.min()))
        if not close.any():
            continue
        p, q = a[close], b[close]
        s, t = np.zeros(len(p)), np.ones(len(p))
        for _ in range(60):
            u, v = s + (t - s) / 3, t - (t - s) / 3
            first = off(p + (q - p) * u[:, None]) <= off(p + (q - p) * v[:, None])
            s, t = np.where(first, s, u), np.where(first, v, t)
        d = min(float(ends.min()), float(off(p + (q - p) * (0.5 * (s + t))[:, None]).min(initial=np.inf)))
        if d > 1e-9 * float(np.abs(way).max(initial=0.0)):
            least = min(least, d)
    return least if least < within else np.inf


__all__ = ["boxes", "nearest"]
