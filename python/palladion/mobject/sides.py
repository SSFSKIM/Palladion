"""How far the camera has gone round and over what stands in the world (`at_distance`), for a thing that is drawn from several sides and
shows another as the camera does: a `P.Head`.

A layer faces the camera wherever that goes (cpp/eval world_layers.h), as a drawing from one side must. One that has its other sides drawn
is seen from where the camera is: by how far the way from it to the camera has turned since it was laid out, about the vertical and up. So an orbit
shows its side, a camera that goes past it a little of that, and one that only turns where it stands, or whose `frame` moves, nothing else than before.

What shows its sides says so by `_shows_sides`, and by `_seen_middle` where its middle is in the layout. It is laid out as the film opens, or at a line
after a play: then the camera is taken as it stands there (`Taken`). What it has shown by the line that makes it flat it goes on showing."""

from __future__ import annotations

import weakref

from palladion import expr as X
from palladion.timeline.animation import Animation, Change

from . import world
from .frame import add, mul
from .tracker import ValueTracker
from .values import fold, is_expr

#: What is kept of the moment a thing is laid out: how far the camera had gone round and over it by then, whether it stands in the world from there on, how far
#: ahead it is, how far the camera had come, and the camera's pose (`_pose`).
_KEPT = 5 + 12


class Taken(Animation):
    """Keeps all that for `thing` from a line after a play on."""

    def __init__(self, thing, stands: bool, distance, came: float):
        kept = thing.__dict__.setdefault("_laid_out", [])
        if not kept:
            kept += [ValueTracker(0.0) for _ in range(_KEPT)]
        super().__init__(*kept, run_time=0.0)
        self._thing, self._stands, self._laid, self._came = thing, float(stands), distance, float(came)

    def changes(self) -> list[Change]:
        thing = self._thing
        if (camera := _camera(thing)) is None:  # nobody has handed the scene over, or it has none that moves
            return []
        from palladion.animation._warp import captured

        kept = [t.node.read("value", 0) for t in thing._laid_out]
        to = (*_gone(thing, camera, kept), self._stands, add(self._laid, -self._came), self._came, *_pose(camera))
        to = captured([X.lift(v) for v in to])
        return [Change(t.node, "value", lambda p, cur, v=v: (v, 0.0)) for t, v in zip(thing._laid_out, to, strict=True)]


def taken(h, stands: bool, distance=0.0, came: float = 0.0) -> list:
    """What a line after a play that lays `h` out, or makes it flat, has kept for each of its parts that shows its sides."""
    return [Taken(m, stands, distance, came) for m in h.get_family() if getattr(m, "_shows_sides", False)]


def gone_round(thing, camera) -> tuple | None:
    """How far round `thing`, to positive as an orbit is, and how far over it the camera has gone since it was laid out, None where it goes nowhere or `thing`
    stands nowhere. Asked as the scene is handed over; `camera` is the scene's, None where it has none."""
    from palladion.three_d.facing import starts

    whole = world.stands_by(thing)
    moves = whole is not None and camera is not None and _moves(camera)
    thing._seen_camera = weakref.ref(camera) if moves else None
    if not moves:
        return None
    first, trackers = whole.__dict__.get("_world_stands"), thing.__dict__.get("_laid_out", ())
    laid = None
    if first is not None and first.at is None:  # as the film opens
        laid = starts([_far(whole, base=True), *_pose(camera)])
        laid = None if laid is None else [0.0, 0.0, 1.0, laid[0], 0.0, *laid[1:]]
    if not trackers:  # laid out for a moment that no line was at, it stays as it was drawn
        return None if laid is None else _gone(thing, camera, laid)
    for t, v in zip(trackers, laid or [0.0] * _KEPT, strict=True):
        t.node.value = v, 0.0
    return _gone(thing, camera, [t.node.read("value", 0) for t in trackers])


def _gone(thing, camera, kept) -> tuple:
    """`gone_round` by what is `kept` of the moment it was laid out at."""
    was, over, stands, laid, came, *pose = kept
    first, back, right, up = (pose[k:k + 3] for k in (0, 3, 6, 9))
    x, y = thing._seen_middle()
    far, size = add(_far(world.stands_by(thing)), mul(-1.0, came)), mul(laid, 1.0 / camera._plane())
    at = [add(add(e, mul(-1.0, mul(far, b))), mul(size, add(mul(x, r), mul(y, u)))) for e, b, r, u in zip(first, back, right, up)]
    a, b = ([X.lift(add(v, mul(-1.0, p))) for v, p in zip(eye, at)] for eye in (first, _pose(camera)[:3]))
    turned = X.arctan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1])
    high = [X.arctan2(v[2], X.sqrt(v[0] * v[0] + v[1] * v[1])) for v in (a, b)]
    return tuple(fold(add(v, mul(stands, more))) for v, more in ((was, turned), (over, high[1] - high[0])))


def _camera(thing):
    seen = thing.__dict__.get("_seen_camera")
    return None if seen is None else seen()


def _far(whole, base: bool = False):
    """How far off it is said to be, now or as the film opens."""
    tracker = None if whole is None else whole.__dict__.get("_world_distance")
    return 0.0 if tracker is None else fold(tracker.base) if base else tracker.node.read("value", 0)


def _pose(camera) -> list:
    """Where the camera stands, and the ways back, right and up of it."""
    return [fold(v) for v in (*camera.node.base("translation"), *(c for axis in camera._axes() for c in axis))]


def _moves(camera) -> bool:
    """Whether the camera itself is ever elsewhere than at first; its `frame` is not asked."""
    return bool(camera._own_moves()) or any(is_expr(fold(t.base)) for t in camera._trackers())


__all__ = ["Taken", "gone_round", "taken"]
