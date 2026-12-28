"""How fast a camera's picture goes, and the ways and lengths that follow from it (`camera.animate(picture_speed=)`,
`MoveAlongPath(camera, way)`)."""

from __future__ import annotations

import math

import numpy as np

_FINE = 4096  # places a way is looked at
_KEPT = 1024  # pieces it is gone in


def picture_speed(seconds, eye, target, fov, turn=None, aspect: float = 16 / 9) -> np.ndarray:
    """How fast the picture of a camera goes from each moment to the next, in widths of the frame a second.

    `seconds`: the n moments; `eye` and `target`: where the camera stands and what it looks at, n x 3 or one for all;
    `fov`: from the bottom of the picture to its top, in radians, n or one; `turn`: n x 3 x 3, its columns to the right, up and
    back of the camera, where it doesn't look at its target or is rolled.

    It is that of what stands still as far off as the target, in the middle of the picture, or of what is far behind it, whichever
    goes faster: so going round a thing counts as going past it does. Coming nearer, zooming and rolling count by what they
    move at the frame's left and right edge."""
    passes, grows, rolls = _seen(seconds, eye, target, fov, turn)
    lens = 0.5 / (aspect * np.tan(0.5 * np.broadcast_to(np.asarray(fov, float), len(passes) + 1)))  # of the frame's width, one off
    return np.sqrt((np.sqrt(lens[1:] * lens[:-1]) * passes) ** 2 + (0.5 * grows) ** 2 + (0.5 * rolls) ** 2) / np.diff(seconds)


def _seen(seconds, eye, target, fov, turn) -> tuple:
    """From each moment to the next: by what angle things go past, by what share they grow, and how far the picture rolls."""
    eye, target = (np.broadcast_to(np.asarray(v, float), (len(seconds), 3)) for v in (eye, target))
    off = eye - target
    far = np.linalg.norm(off, axis=1)
    back = off / np.maximum(far, 1e-300)[:, None]
    distance = np.sqrt(far[1:] * far[:-1])[:, None]
    along = np.diff(eye, axis=0) / np.maximum(distance, 1e-300)
    if turn is None:  # how the picture is turned is not asked, only which way it looks
        ahead = 0.5 * (back[1:] + back[:-1])
        rolls, turns = np.zeros(len(along)), np.diff(back, axis=0)  # the way the picture of what is far off goes, seen from behind
    else:
        turn = np.asarray(turn, float)
        ahead = 0.5 * (turn[1:, :, 2] + turn[:-1, :, 2])
        turns = np.diff(turn[:, :, 2], axis=0)
        moved = np.einsum("nki,nkj->nij", turn[:-1], turn[1:])
        rolls = np.arctan2(moved[:, 1, 0] - moved[:, 0, 1], moved[:, 0, 0] + moved[:, 1, 1])
    ahead = ahead / np.maximum(np.linalg.norm(ahead, axis=1, keepdims=True), 1e-300)
    across = along - (along * ahead).sum(1, keepdims=True) * ahead
    # Of what is far behind only the turn is seen; of what is at the target's distance the way that the eye goes too.
    passes = np.maximum(np.linalg.norm(turns, axis=1), np.linalg.norm(across - turns, axis=1))
    grows = (along * ahead).sum(1) + np.diff(np.log(np.tan(0.5 * np.broadcast_to(np.asarray(fov, float), len(seconds)))))
    return passes, grows, np.abs(rolls)


def points_of(way, refuse) -> np.ndarray:
    """The points of a way, close to each other, in the scene: of a curve or a line in space, of a flat path, of a list of
    points, or of a function from 0 to 1."""
    from palladion.mobject.frame import frame_of
    from palladion.mobject.handle import Mobject
    from palladion.mobject.membership import to_scene

    from .curve import Curve3D
    from .solids import Line3D

    if not isinstance(way, Mobject):
        way = Curve3D(way)
    if isinstance(way, Line3D):
        found = [np.array([[*way.get_start()], [*way.get_end()]], dtype=object), None]
    elif isinstance(way, Curve3D):
        if way._centre is None:
            refuse("MoveAlongPath(camera, way): this curve changes as the scene plays, so how fast the picture goes along it isn't known. "
                   "Give a way that stands still")
        found = to_scene(way, frame_of(way).map_groups([(way._centre, (None, None, None))]))[0]
    else:
        from palladion.animation.movement import _scene_curves

        found = _scene_curves(way)
    p, off = found
    p = np.asarray(p, dtype=object)
    try:
        p = p.astype(float)
    except (TypeError, ValueError):
        p = None
    if p is None or off is not None and any(v is not None for v in off):
        refuse("MoveAlongPath(camera, way): this way moves as the scene plays, so how fast the picture goes along it isn't known. Give one "
               "that stands still")
    if not isinstance(way, (Curve3D, Line3D)):  # four points a curve
        t = np.linspace(0, 1, 65)[:, None, None]
        a, b, c, d = (p[k::4][None] for k in range(4))
        p = ((1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t**3 * d).transpose(1, 0, 2).reshape(-1, 3)
    step = np.linalg.norm(np.diff(p, axis=0), axis=1)
    p = p[np.append(True, step > 1e-9 * max(step.sum(), 1e-300))]
    if len(p) < 2:
        refuse("MoveAlongPath(camera, way): the way has no length")
    return p


def evenly(points: np.ndarray, target, fov) -> np.ndarray | None:
    """`points` as places that the picture goes past evenly from one to the next, the camera's eye on the `target`, one point for
    each share of the way; None where they come to it. Not knowing the target, evenly in space."""
    gone = np.append(0, np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1)))
    fine = np.linspace(0, 1, _FINE + 1)
    at = np.stack([np.interp(fine * gone[-1], gone, points[:, k]) for k in range(3)], 1)
    share = fine
    for _ in range(0 if target is None else 4 if np.ptp(target, 0).any() else 1):  # what moves is elsewhere once the way is gone otherwise
        seen = np.stack([np.interp(share, np.linspace(0, 1, len(target)), target[:, k]) for k in range(3)], 1)
        far = np.linalg.norm(at - seen, axis=1)
        if far.min() < 1e-3 * far.max():
            return None
        went = np.append(0, np.cumsum(picture_speed(np.arange(_FINE + 1.0), at, seen, fov)))
        share = went / went[-1]
    even = np.interp(np.linspace(0, 1, _KEPT + 1), share, fine)
    return np.stack([np.interp(even, fine, at[:, k]) for k in range(3)], 1)


def natural(eye, target, fov, turn=None) -> float:
    """How many seconds a move takes that nobody gave a time: by how many times wider or narrower the picture gets on the way, and
    by how far it turns, or goes past what the camera looks at (docs/doperpowers/ledgers/2026-12-25-c5-wide-set-read-by-a-director.md)."""
    n = len(eye)
    grows = np.abs(np.diff(np.log(np.maximum(np.linalg.norm(eye - target, axis=1), 1e-300) * np.tan(0.5 * np.broadcast_to(fov, n))))).sum()
    passes, comes, rolls = _seen(np.arange(float(n)), eye, target, fov, turn)  # one that goes on ahead takes what it looks at along
    grows = max(grows, np.abs(comes).sum())
    return float(np.clip(max(2.0 * grows, max(passes.sum(), rolls.sum()) / math.radians(20)), 1.0, 6.0))


def lasts(speed: float, moments, eye, target, fov, turn, aspect: float) -> float | None:
    """How many seconds a move takes whose picture goes at `speed` where it goes fastest; `moments`: from 0 to 1. None where the
    picture stays."""
    fastest = float(picture_speed(moments, eye, target, fov, turn, aspect).max())
    return fastest / speed if fastest > 1e-9 and math.isfinite(fastest) else None


__all__ = ["picture_speed"]
