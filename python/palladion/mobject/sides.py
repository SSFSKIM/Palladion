"""How far the camera has gone round and over what stands in the world (`at_distance`), for a thing that is drawn from several sides and
shows another as the camera does: a `P.Head`.

A layer faces the camera wherever that goes (cpp/eval world_layers.h), as a drawing from one side must. One that has its other sides drawn
is seen from where the camera is: by how far the way from it to the camera has turned since it was laid out, about the vertical and up. So an orbit
shows its side, a camera that goes past it a little of that, and one that only turns where it stands, or whose `frame` moves, nothing else than before.

What shows its sides says so by `_shows_sides`, and by `_seen_middle` where its middle is in the layout. It is laid out as the film opens, or at a line
after a play: then the camera is taken as it stands there (`Taken`). What it has shown by the line that makes it flat it goes on showing. A line of the
script that reads such a thing after the camera has gone finds it as it is seen from there (`gone_by_now`)."""

from __future__ import annotations

import weakref

import numpy as np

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
        thing._laid_now = _kept_now(thing, float(stands), distance, float(came))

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
    first, trackers = whole.__dict__.get("_stands"), thing.__dict__.get("_laid_out", ())
    laid = None
    if first is not None and first.at is None:  # as the film opens
        laid = starts([_far(whole, base=True), *_pose(camera)])
        laid = None if laid is None else [0.0, 0.0, 1.0, laid[0], 0.0, *laid[1:]]
    if not trackers:  # laid out for a moment that no line was at, it stays as it was drawn
        return None if laid is None else _gone(thing, camera, laid)
    for t, v in zip(trackers, laid or [0.0] * _KEPT, strict=True):
        t.node.value = v, 0.0
    return _gone(thing, camera, [t.node.read("value", 0) for t in trackers])


def gone_by_now(thing) -> tuple[float, float] | None:
    """`gone_round` at the line of the script that asks, as numbers: None where the camera has gone nowhere by then, and where the script doesn't know where it is."""
    if (camera := _of_script()) is None or (whole := world.stands_by(thing)) is None or not _moves(camera):
        return None
    first, kept = whole.__dict__.get("_stands"), thing.__dict__.get("_laid_now")
    if first is not None and first.at is None:
        there = _pose_now(camera, first=True)
        kept = None if there is None else [0.0, 0.0, 1.0, _far(whole, base=True), 0.0, *there]
    if kept is None or (eye := _pose_now(camera)) is None:
        return None
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.rig.reads import now

    try:
        return tuple(now(_gone(thing, camera, kept, eye[:3]), "how far the camera has gone round it").tolist())
    except DiagnosticError:  # nor where the thing is
        return None


def _of_script():
    """The camera of the scene whose script is under way, None where that has none, and where no line asks."""
    from palladion.timeline.script_state import current

    state = current()
    return None if state is None or (scene := state._scene()) is None or scene.core.is_compiling else scene.__dict__.get("_camera_handle")


def _pose_now(camera, first: bool = False) -> list[float] | None:
    """`_pose` after its moves so far, or as the film opens, as numbers; None where the script doesn't know them."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.rig.reads import now
    from palladion.three_d import place
    from palladion.three_d.course import Course, camera_axes
    from palladion.three_d.facing import starts

    moves, at = ([], 0.0) if first else (camera._own_moves(), camera._now())
    by, kept = (at, *map(id, moves)), camera.__dict__.setdefault("_poses_now", {})
    if first in kept and kept[first][0] == by:  # each path of a head asks
        return kept[first][1]
    s = Course(camera, camera._pose(camera._levelled_base), moves, None).settled()
    axes = camera_axes(s) if s.aside is None else place.turned_aside(camera_axes(s), s.aside)
    pose = [*s.stands, *(c for axis in axes for c in axis)]
    if first:
        found = starts(pose)
    elif (found := place.over_time(pose, np.array([at]), camera._animated())) is not None:
        found = found.reshape(-1).tolist()
    else:  # it goes by a value that a play has moved
        try:
            return now(pose, "where the camera stands").tolist()
        except DiagnosticError:
            return None
    kept[first] = by, found
    return found


def _kept_now(thing, stands: float, distance, came: float) -> list | None:
    """What `Taken` keeps, as numbers, at the line that has it."""
    if (camera := _of_script()) is None or (there := _pose_now(camera)) is None:
        return None
    return [*(gone_by_now(thing) or (0.0, 0.0)), stands, add(distance, -came), came, *there]


def _gone(thing, camera, kept, eye=None) -> tuple:
    """`gone_round` by what is `kept` of the moment it was laid out at. `eye`: where the camera is, if not where it stands as the film plays."""
    was, over, stands, laid, came, *pose = kept
    first, back, right, up = (pose[k:k + 3] for k in (0, 3, 6, 9))
    x, y = thing._seen_middle()
    far, size = add(_far(world.stands_by(thing)), mul(-1.0, came)), mul(laid, 1.0 / camera._plane())
    at = [add(add(e, mul(-1.0, mul(far, b))), mul(size, add(mul(x, r), mul(y, u)))) for e, b, r, u in zip(first, back, right, up)]
    a, b = ([X.lift(add(v, mul(-1.0, p))) for v, p in zip(e, at)] for e in (first, _pose(camera)[:3] if eye is None else eye))
    turned = X.arctan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1])
    high = [X.arctan2(v[2], X.sqrt(v[0] * v[0] + v[1] * v[1])) for v in (a, b)]
    return tuple(fold(add(v, mul(stands, more))) for v, more in ((was, turned), (over, high[1] - high[0])))


def _camera(thing):
    seen = thing.__dict__.get("_seen_camera")
    return None if seen is None else seen()


def _far(whole, base: bool = False):
    """How far off it is said to be, now or as the film opens."""
    tracker = None if whole is None else whole.__dict__.get("_distance")
    return 0.0 if tracker is None else fold(tracker.base) if base else tracker.node.read("value", 0)


def _pose(camera) -> list:
    """Where the camera stands, and the ways back, right and up of it."""
    return [fold(v) for v in (*camera.node.base("translation"), *(c for axis in camera._axes() for c in axis))]


def _moves(camera) -> bool:
    """Whether the camera itself is ever elsewhere than at first; its `frame` is not asked."""
    return bool(camera._own_moves()) or any(is_expr(fold(t.base)) for t in camera._trackers())


__all__ = ["Taken", "gone_by_now", "gone_round", "taken"]
