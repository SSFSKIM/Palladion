"""Stands a thing up and turns it to face us. A model that makes a mesh of a picture keeps the picture's camera: what was seen
from above comes out tipped, and what was seen three quarters comes out turned. All in glTF's axes: y up, the front +z."""

from __future__ import annotations

import numpy as np

from .rays import across, dot

LEAN = 40.0  # degrees that a thing is stood up by, at most
ASIDE = 35.0  # and that it is turned by to face us
CLEARLY = 0.7  # a plane is the better one where the halves lie this much nearer to each other's image
ALIKE = 0.035  # of its size: two sides that are further from each other's mirror image are not alike


def about_up(degrees: float) -> np.ndarray:
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def _onto_up(way: np.ndarray) -> np.ndarray:
    """The least turn that brings a direction upright."""
    k, c = np.cross(way, (0, 1.0, 0)), float(way[1])
    m = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + m + m @ m / (1 + c) if c > -0.999999 else np.diag([1.0, -1.0, -1.0])


def spread(points: np.ndarray, faces: np.ndarray, count: int) -> np.ndarray:
    """Points evenly over the surface, the same each time."""
    f, share = spread_at(points, faces, count)
    f = faces[f]
    return points[f[:, 0]] * share[:, :1] + points[f[:, 1]] * share[:, 1:2] + points[f[:, 2]] * share[:, 2:]


def spread_at(points: np.ndarray, faces: np.ndarray, count: int) -> tuple[np.ndarray, np.ndarray]:
    """Where these are: which triangle each is on, and its share of the three corners."""
    n = across(points, faces)
    area = np.sqrt(dot(n, n))
    rng = np.random.default_rng(0)
    f = rng.choice(len(faces), count, p=area / area.sum())
    u, v = rng.random((2, count, 1))
    over = u + v > 1
    u, v = np.where(over, 1 - u, u), np.where(over, 1 - v, v)
    return f, np.concatenate([1 - u - v, u, v], 1)


def at_rest(points: np.ndarray, faces: np.ndarray, lean: float = LEAN, below: float = np.inf) -> np.ndarray:
    """The turn that lays flat what it would come to rest on: of the planes that touch it from below with its middle above them,
    the one with the widest foot, within ``lean`` of level. Nothing touches it that is higher than ``below``, of its height."""
    from scipy.spatial import ConvexHull, QhullError

    try:
        hull = ConvexHull(points)
    except QhullError:  # as flat as a sheet
        return np.eye(3)
    middle, size = spread(points, faces, 20_000).mean(0), float(np.ptp(points[:, 1]))
    corners, best, turn, tried = points[hull.vertices], 0.0, np.eye(3), []
    for n, d in zip(hull.equations[:, :3], hull.equations[:, 3]):
        if n[1] > -np.cos(np.radians(lean)) or any(n @ t > 0.9995 for t in tried):
            continue
        tried.append(n)
        on = corners[corners @ n + d > -0.012 * size]
        if np.ptp([points[:, 1].min(), *on[:, 1]]) > below * size:
            continue
        x = np.cross(n, (0, 0, 1.0))
        x /= np.linalg.norm(x)
        z = np.cross(n, x)
        try:
            foot = ConvexHull(np.stack([on @ x, on @ z], 1))
        except (QhullError, ValueError):  # it touches at a point or along a line
            continue
        inside = (foot.equations[:, :2] @ [middle @ x, middle @ z] + foot.equations[:, 2]).max()
        if inside < 0.02 * size and foot.volume > best * (1 + 1e-9):
            best, turn = foot.volume, _onto_up(-n)
    return turn


def on_feet(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """The same for what stands on its feet and has something held out that it could also lean on, a wing or its tail: it was drawn from about its
    own height, so that there is little to put right."""
    return at_rest(points, faces, 10.0, 0.1)


def thinnest(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """The turn that brings the way it is thinnest upright, the nearer end up: for a boat, a tray, a fish."""
    p = spread(points, faces, 20_000)
    up = np.linalg.svd(p - p.mean(0), full_matrices=False)[2][2]
    return _onto_up(up if up[1] > 0 else -up)


def aside(points: np.ndarray, faces: np.ndarray, told: float) -> float | None:
    """By how many degrees about up it stands turned, by the plane that it is most alike on both sides of, within ``ASIDE`` of what
    was told: to that side, or to the other where the plane there is clearly the better one, since a thing drawn three quarters may
    look either way. None where it is alike on no side."""
    from scipy.spatial import cKDTree

    p = spread(points, faces, 4000)
    p = p - (p.min(0) + p.max(0)) / 2
    size = float(np.ptp(p, 0).max())

    def odd(degrees: float) -> float:
        q = p @ about_up(-degrees).T
        tree, best = cKDTree(q), np.inf
        for shift in np.linspace(-0.08, 0.08, 9) * size:  # the plane need not go through the middle of its box
            far = np.sort(tree.query(q * (-1, 1, 1) + (2 * shift, 0, 0))[0])[: int(0.8 * len(q))]  # a head that is turned may differ
            best = min(best, float(far.mean()))
        return best

    def beside(near: float) -> tuple[float, float | None]:
        value = {float(d): odd(d) for d in near + np.arange(-ASIDE, ASIDE + 1, 5)}
        d = min(value, key=value.get)
        for step in (2, 0.5):
            around = {float(d + step * k): odd(d + step * k) for k in range(-3, 4)}
            d = min(around, key=around.get)
        # As alike from every side, a vase or a ball has no front to find.
        best, usual = odd(d), float(np.median(list(value.values())))
        good = best < ALIKE * size and best < 0.8 * usual and abs(d - near) <= ASIDE + 1
        return (best, d) if good else (np.inf, None)

    here, other = beside(told), beside(-told) if told else (np.inf, None)
    return other[1] if other[0] < CLEARLY * here[0] else here[1]
