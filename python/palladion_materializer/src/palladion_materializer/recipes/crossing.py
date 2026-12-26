"""Whether a mesh crosses itself: two of its triangles go through each other. Where two only meet, at a corner, along an edge
or lying one on the other, they don't."""

from __future__ import annotations

import numpy as np

from .rays import Rays, across, dot

FINE = 1e-6  # of the mesh's size: nearer than this is a touch
AGAIN = 24  # times a segment goes on behind a triangle that it only touched


def crossings(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """Pairs of triangles that go through each other, (n, 2), each once. Of two that cross, an edge of one goes through the
    other, so it is the edges that are followed; what a ray says in 32 bits is worked out again in 64."""
    points, none = np.asarray(points, float), np.zeros((0, 2), np.int64)
    size = float(np.ptp(points[faces.ravel()], axis=0).max()) if len(faces) else 0
    if not size:
        return none
    fine = size * FINE
    n = across(points, faces)
    long = np.sqrt(dot(n, n))
    of = np.flatnonzero(long > fine * fine)  # a triangle without an area goes through nothing
    faces, n = faces[of], n[of] / long[of][:, None]
    if len(faces) < 2:
        return none
    _, one = np.unique(np.round(points / (size * 1e-7)).astype(np.int64), axis=0, return_inverse=True)
    place = one.reshape(-1)[faces]
    ends = np.sort(np.stack([place, np.roll(place, -1, 1)], 2).reshape(-1, 2), 1)
    _, first = np.unique(ends[:, 0] * (int(place.max()) + 1) + ends[:, 1], return_index=True)
    a, way = points[faces.ravel()[first]], points[np.roll(faces, -1, 1).ravel()[first]]
    way = way - a
    far = np.sqrt(dot(way, way))
    keep = far > 4 * fine
    first, a, far = first[keep], a[keep], far[keep]
    way, mine, ends = way[keep] / far[:, None], first // 3, ends[first]
    rays, at, out = Rays(points, faces), np.full(len(a), fine), []
    for _ in range(AGAIN):
        hit = rays.cast(a + way * at[:, None], way, far - at - fine)
        met = hit.face >= 0
        a, way, far, mine, ends, at, f, go = (v[met] for v in (a, way, far, mine, ends, at, hit.face, hit.far))
        if not len(a):
            break
        p, m = points[faces[f]], n[f]
        above, below = dot(a - p[:, 0], m), dot(a + way * far[:, None] - p[:, 0], m)
        through = (above * below < 0) & (np.minimum(np.abs(above), np.abs(below)) > fine)
        through &= ~(place[f][:, :, None] == ends[:, None, :]).any((1, 2))  # one that shares a corner with the edge
        cut = a + way * (far * above / np.where(through, above - below, 1))[:, None]
        for k in range(3):  # well inside its three sides
            side = p[:, (k + 1) % 3] - p[:, k]
            through &= dot(cut - p[:, k], np.cross(m, side)) > fine * np.sqrt(dot(side, side))
        out.append(np.sort(np.stack([of[mine[through]], of[f[through]]], 1), 1))
        at = at + go + 2 * fine
        on = at < far - fine
        a, way, far, mine, ends, at = (v[on] for v in (a, way, far, mine, ends, at))
        if not len(a):
            break
    return np.unique(np.concatenate(out), axis=0) if out else none
