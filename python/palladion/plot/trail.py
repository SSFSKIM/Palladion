"""The path a point has traced: Manim's `TracedPath`, over the native form `trail` (C3 V7).

`TracedPath(traced_point_func, ...)` is Manim's: its updater is the release's (`update_path`,
the point read once a frame while the path is on the scene), carried by the updater emitter
(`palladion.animation.updaters`) onto a hidden holder whose stepped value the path draws, so
it builds wherever the emitter builds an updater (not under `Scene(frame_clock="manim")`).
`trail(point, during=...)` is the native form under it, for a core scene's intervals, reachable
from the vocabulary as `TracedPath.trail`.

The point is stepped once a frame onto a hidden holder (a `Tracker`, the trail's child), and the
trail is a `StepTrail` of the holder's value: the build bakes the samples and joins them into one
polyline, and a frame draws its segments up to the frame's time, so no frame depends on the
frames before it.

`dissipation_keep` is the dissipation rule of `TracedPath.update_path` in
`manim/animation/changing.py` of Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown and of the
Manim Community developers, MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file;
NOTICE.md), as a count of segments."""

from __future__ import annotations

import functools
import math
from collections.abc import Callable, Sequence
from fractions import Fraction

from palladion.core import nodes as N
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ComplexValue, ComplexValueTracker
from palladion.theme.colors import WHITE


def dissipation_keep(dissipating_time: float | None, frame_rate: Fraction | float) -> int:
    """How many segments a trail dissipating over `dissipating_time` seconds keeps at
    `frame_rate` (StepTrail's `keep`; 0 keeps all), by the release's float rule.
    `TracedPath.update_path` adds one curve per call and, once dissipating, counts
    `time` from 1.0, adding each call's `dt` in binary64, and drops one curve per call once
    `time - 1 > dissipating_time`.

    The `dt` is what one play or wait of the release gives it. It is not 1 / fps: it is the
    differences of `np.arange(0, run_time, 1 / fps)`, whose k-th value is `k * (1 / fps)`.
    Where `dissipating_time * fps` is whole, the comparison is decided by those bits. At
    1.0 s and 30 fps, for example, the release keeps 30, and a constant `dt` would give 29.

    The calls counted are the ones made once a frame. The release's zero-step calls (at a
    play's first frame, and three at a play-to-wait boundary) each add a curve before the
    first drop and none after it. So a release trail keeps this count plus the number of
    zero-step calls made before its first drop. Those calls are head 1's named difference,
    which head 2 restores.

    A `dissipating_time` that is None, 0, NaN or infinite does not dissipate (Manim tests it
    for truth, and `time - 1` never exceeds NaN or infinity), so this returns 0. One that
    keeps no segment is refused: below one frame, or negative. Manim's trail would then draw
    nothing at every frame."""
    if dissipating_time is None:
        return 0
    d = float(dissipating_time)
    if d == 0 or math.isnan(d) or d == math.inf:
        return 0
    step = 1 / float(frame_rate)  # Manim's 1 / config.frame_rate
    if d / step > 2**24:  # longer than any scene's frames (77 hours at 60 fps): keeping all is the same
        return 0
    time, last, calls = 1.0, 0.0, 0
    while True:
        calls += 1
        t = calls * step  # np.arange's value: start (0) + k * step
        time += t - last
        last = t
        if time - 1 > d:
            break
    if calls == 1:
        raise ValueError(f"dissipating_time {dissipating_time!r} keeps no segment at {float(frame_rate):g} fps "
                         "(the release drops each curve as it adds it and draws nothing): make it at least "
                         "one frame, or drop the trail")
    return calls - 1


def _point_of(point) -> Callable[[], tuple]:
    """The traced point as a function of nothing that gives (x, y), traced in a step: a node's
    world origin, or the function's first two components."""
    if isinstance(point, N.Node):
        return lambda: (point.read_world(12), point.read_world(13))
    if not callable(point):
        raise TypeError(f"a trail traces a node or a function of nothing that gives a point, not "
                        f"{type(point).__name__}")

    def xy() -> tuple:
        p = point()
        if len(p) < 2:
            raise ValueError(f"a traced point has 2 or 3 components, got {len(p)}")
        return p[0], p[1]

    return xy


def trail(point, *, during, keep: int | None = None, dissipating_time: float | None = None,
          updater: N.Updater | None = None, key: str | None = None,
          stroke_color=(1.0, 1.0, 1.0), stroke_width: float = 0.02, stroke_opacity: float = 1.0) -> N.StepTrail:
    """A trail of `point` over `during`, an interval or a sequence of intervals in time order.
    The trail draws nothing outside them and holds what it drew. The gap between two
    intervals is one straight segment.

    `point` is either:
    - a node, traced at its world origin (its world transform's translation), or
    - a function of nothing that gives (x, y) or (x, y, z), traced, as Manim's
      `traced_point_func` is. Reads in it (`node.read(...)`, `node.read_world(...)`) are the
      scene's at each frame.

    The samples are drawn in the trail's local units. Add the trail where its local frame
    is the world (the scene's root, untransformed) for the samples to land where the point
    was.

    `keep` (segments) and `dissipating_time` (seconds, Manim's rule: `dissipation_keep`, at
    the scene's frame rate as the scene is written) are each optional and exclusive. With
    neither, every segment is kept.

    `updater` orders the point's step clips among the frame's (`Updater`). `key` is the
    trail's node key. The stroke is in engine units: Manim's default `stroke_width=2` is 0.02.
    The trail's first sample is drawn twice, as Manim's first update draws a degenerate curve."""
    if keep is not None and dissipating_time is not None:
        raise TypeError("a trail takes keep= (segments) or dissipating_time= (seconds), not both")
    spans: Sequence = tuple(during) if isinstance(during, (list, tuple)) else (during,)
    if not spans:
        raise ValueError("a trail traces its point during at least one interval")
    if updater is not None and not isinstance(updater, N.Updater):
        raise TypeError(f"updater is an Updater or None, not {type(updater).__name__}")
    xy = _point_of(point)
    holder = N.Tracker(type_name="TracedPoint")
    one = updater if updater is not None else N.Updater()
    for span in spans:
        holder.step("value", lambda s: xy(), during=span, updater=one)
    resolver = None if dissipating_time is None else functools.partial(dissipation_keep, dissipating_time)
    out = N.StepTrail(holder, holder, keep=0 if keep is None else keep, resolver=resolver, key=key,
                      type_name="TracedPath")
    out.stroke_color = stroke_color
    out.stroke_width = stroke_width
    out.stroke_opacity = stroke_opacity
    return out


def _update_path(traced_point_func, m) -> None:
    """Manim's `TracedPath.update_path` on the hidden holder: steps it to the point
    `traced_point_func()` gives. Each write is the point alone, so the updater is stateless for
    every rule the emitter applies (a play that suspends the path freezes it as Manim's does),
    and it is marked to step only while the path is on the scene (`steps_on_screen`): its
    samples begin at the path's `add`, as Manim's do. Manim's `dt` is not taken: the trail's
    `keep` is the dissipation. A module function with the traced function bound
    (`functools.partial`): the updater trace rebinds what a partial holds, so a bound method
    reads the trace's view of its object, and an author's function is traced through, its
    captured names rebound."""
    p = traced_point_func()
    m.set_value(ComplexValue(p[0], p[1]))


class _TracedPoint(ComplexValueTracker):
    """A TracedPath's hidden holder, named in a message by the path that holds it."""

    def __repr__(self) -> str:
        path = self.__dict__.get("_path")
        return f"the point {path!r} traces" if path is not None else "a TracedPath's traced point"


class TracedPath(Owner):
    """Manim's `TracedPath` (`animation/changing.py` of Manim CE 0.20.1): the path
    `traced_point_func()` has taken, a line to where it is at each frame, from the frame it
    is on the scene. `dissipating_time` keeps the last that many seconds of it
    (`dissipation_keep`). Drawn as the native trail (`trail`): a `StepTrail` of a hidden
    holder, a member of its own, which an updater (the emitter's) steps to the point. The
    holder draws nothing and takes no paint: a style set on the path, or on a group that
    holds it, reaches the path and the members an author added, never the holder. The samples
    are in the scene's coordinates, so the path is added at the top of the scene, as Manim's
    is. Its stroke is Manim's (`stroke_width=2`, white). `TracedPath.trail` is the native
    form, `trail`."""

    _VECTOR = True  # Manim's TracedPath is a VMobject
    trail = staticmethod(trail)

    def __init__(self, traced_point_func, stroke_width: float = 2, stroke_color=WHITE,
                 dissipating_time: float | None = None, *, stroke_opacity: float = 1.0, key: str | None = None):
        from palladion.animation.updaters import SDK_SITE, steps_on_screen
        from palladion.expr import call_site

        if not callable(traced_point_func):
            raise TypeError(f"TracedPath traces a function of nothing that gives a point, not "
                            f"{type(traced_point_func).__name__}")
        holder = _TracedPoint(0)
        holder.node.type_name = "TracedPoint"
        update_path = steps_on_screen(functools.partial(_update_path, traced_point_func))
        # what a refusal names it by: Manim's name, and the author's line that made the path
        update_path.__name__ = "update_path of the TracedPath"
        update_path.__dict__[SDK_SITE] = call_site()
        holder.add_updater(update_path)
        resolver = None if dissipating_time is None else functools.partial(dissipation_keep, dissipating_time)
        # a path no frame samples (a play holds it for all its time on the scene) draws nothing, as Manim's
        node = N.StepTrail(holder.node, keep=0, resolver=resolver, key=key, type_name="TracedPath",
                           unstepped_is_empty=True)
        super().__init__(node, holder)
        holder.__dict__["_path"] = self
        self._holder = holder
        self.traced_point_func, self.dissipating_time = traced_point_func, dissipating_time
        self.set_fill(opacity=0.0, family=False)
        self.set_stroke(stroke_color, stroke_width, stroke_opacity, family=False)

    def _style_members(self) -> list:
        holder = self.__dict__["_holder"]  # the real one: a view's copy of this handle's record holds it too
        return [m for m in self._submobjects if m.__dict__.get("_real", m) is not holder]


__all__ = ["TracedPath"]
