"""`TracedPath`, the line a moving point leaves behind: Manim's class of that name.

The handle holds the paint, the place and what the point is. The line itself is written at the
compile, which knows when the trail is on the scene and what moves its point
(`timeline/trails.py`).

`dissipation_keep` is the dissipation rule of `TracedPath.update_path` in
`manim/animation/changing.py` of Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown and of the
Manim Community developers, MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file;
NOTICE.md), as a count of segments."""

from __future__ import annotations

import math
from fractions import Fraction

from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject, VMobject
from palladion.mobject.values import as_point, fold
from palladion.theme.constants import LineJointType
from palladion.timeline.trails import TraceNode, refuse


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
                         "(the release drops each curve as it adds it and draws nothing): make it longer than "
                         "one frame, or drop the trail")
    return calls - 1


class TracedPath(VMobject):
    """The line a moving point leaves behind, drawn as the point moves::

        trail = TracedPath(dot, stroke_color=YELLOW)
        scene.add(trail, dot)
        scene.play(Rotate(dot, TAU, about_point=ORIGIN))

    `traced_point_func` is the point: an object (its centre), a live point
    (`dot.live.get_right()`, `ax.live.i2gp(t.value, g.live)`), or a function of nothing that returns
    one (`dot.get_center`, Manim's form). `stroke_width` is in the units of every stroke.
    `dissipating_time` keeps only the last that many seconds of the line.

    **When.** The line starts where the trail comes on the scene (`scene.add`, `Add`, `FadeIn`,
    `Create`) and runs to the end of the scene, or to `trail.until(move.end)`. It follows the
    motions, so changing, reordering or replacing them needs no change here. It goes on while
    the trail is faded out: brought back, the trail has its whole path.

    **Where.** On the scene the line stays where the point was. In a group,
    `VGroup(ax, dot, trail)`, moving, turning or scaling the group carries the line drawn so
    far, and the line goes on under the point.

    **Jumps.** A change made at once (`run_time=0`) lifts the pen: no line joins the two places.
    Manim draws a straight one. The same where an animation begins somewhere else, as
    `MoveAlongPath` does for a dot that is not at the path's start.

    There is one point a frame, joined by straight segments, so a circle run in a few frames
    shows corners: raise the scene's `fps`, or draw the circle itself. A trail there from the
    scene's first frame is seen from its third.

    **Its box** (`.live`, `next_to(trail)`) is that of the line drawn. A group that turns or grows
    about its own centre counts a line that dissolves as its point alone.

    The line has no points in Python. Read its box with `.live`; fade it, restyle it, move
    it. `Uncreate`, a change of its shape (`Transform`) and a warp of it are refused, naming what to write."""

    def __init__(self, traced_point_func, stroke_width=2, stroke_color=None, dissipating_time: float | None = None,
                 *, stroke_opacity=None, color=None, cap_style=None, joint_type=None, z_index=0, key: str | None = None):
        point = _point(traced_point_func)
        super().__init__(stroke_width=stroke_width, stroke_opacity=stroke_opacity, z_index=z_index, key=key,
                         cap_style=cap_style, joint_type=joint_type,
                         color=stroke_color if stroke_color is not None else color)
        self.node.__class__ = TraceNode  # a path's node, which the compile knows a trail by
        self.node.components = point
        self.dissipating_time = _duration(dissipating_time)
        self._until = None
        self._guard_plain_read = _guard_plain_read

    def _read_stroke_form(self, name: str):
        if name == "joint_type" and name not in self._stroke_forms:
            return LineJointType.ROUND  # what a line of one segment a frame needs (`timeline/trails.py`)
        return super()._read_stroke_form(name)

    def until(self, point) -> TracedPath:
        """Ends the tracing at `point`: an animation's `.start` or `.end`, a narration cue, or
        seconds from the scene's start, as an animation's `until` takes it. The line drawn so
        far stays. It may be written after the animation has been played. Returns the trail."""
        from palladion.timeline.animation import _point as anchor, told

        if hasattr(point, "end") and hasattr(point, "start"):
            raise TypeError("TracedPath.until takes a point in time: write `trail.until(move.end)`, not "
                            "`trail.until(move)`")
        self._until = (anchor(point, None, "TracedPath.until"), call_site())
        told(self._until[0])
        return self

    # -- Manim's way to end it --------------------------------------------------------------
    def _refuse_updater_verb(self, name: str):
        refuse(call_site(), f"{name} on {self!r}: here a trail has no updater. To end the tracing and keep the line, "
                            "write `trail.until(move.end)`, `move` being the animation it ends with, or "
                            "`trail.until(2.5)`, in seconds from the scene's start")

    @property
    def update_path(self):
        self._refuse_updater_verb("update_path")

    # -- what a handle answers --------------------------------------------------------------
    # It has a drawing, so an edit of a group reaches it; it has no points, so a plain read of
    # a group leaves it out, as Manim's leaves out a path with none.
    def _carries(self) -> bool:
        return True

    def _has_own_points(self) -> bool:
        return True

    def _reduce_across_dimension(self, take_min: bool, dim: int, skip: frozenset = frozenset()):
        return None

    def _reveal(self, start, end) -> list:
        """`Create` brings it on, and the point draws it. A part of it is not shown."""
        return [] if start is None else super()._reveal(start, end)

    def _local_points(self, anchors: bool):
        raise NotImplementedError(_NO_POINTS.format(repr(self)))


    def throw_error_if_no_points(self) -> None:
        raise NotImplementedError(_NO_POINTS.format(repr(self)))

    def _grows_within(self, group, name: str) -> None:
        """The same, of a group that holds the trail, once the scene has played."""
        from palladion.timeline.script_state import _category

        if _category(name) == "box" or name in ("get_all_points", "get_points_defining_boundary",
                                                "get_center_of_mass", "get_boundary_point", "get_midpoint"):
            raise DiagnosticError(
                "PLAY_READ_UNKNOWN", f"{name} of {group!r} is read after a play, and {self!r} in it grows as the "
                "scene plays, so no line of the script knows how far the group reaches. Read it without the trail, "
                f"`VGroup(...).{name}` of the other members, or `.live`, which follows its box", *call_site())


def _guard_plain_read(trail, name: str, state, inside: bool) -> None:
    """`plain_reads`' hook: a read of the line's place or points, which no line of the script has."""
    from palladion.timeline.script_state import _category

    kind = _category(name)
    if kind not in ("paint", "whole") and (kind == "box" or not inside):
        raise DiagnosticError("PLAY_READ_UNKNOWN", f"{name} of {_NO_POINTS.format(repr(trail))}", *call_site())


_NO_POINTS = ("{}, which grows as the scene plays: its line has no place or points in Python. `trail.live.get_center()` "
              "(or `.get_top()`, `.width`, ...) follows its box")


def _point(source) -> tuple:
    """The x and y of what `TracedPath` is given, as expressions of the scene at each frame."""
    from palladion.mobject.handle import is_view
    from palladion.mobject.tracker import ValueTracker

    what = "TracedPath traces an object, a live point (`dot.live.get_center()`), or a function of nothing that returns a point"
    if isinstance(source, ValueTracker):
        raise TypeError(f"{what}: {source!r} is a number with no place. Give the point it drives, "
                        "`TracedPath(ax.c2p(t.value, f(t.value)))`")
    if isinstance(source, Mobject):
        p = (source if is_view(source) else source.live).get_center()
    elif callable(source):
        from palladion.animation.updaters import traced_point

        p = traced_point(source)
    else:
        p = source
    try:
        p = as_point(p, "TracedPath")
    except (TypeError, ValueError) as e:
        raise TypeError(f"{what}, not {type(p).__name__} ({e})") from None
    x, y = fold(p[0]), fold(p[1])
    if not isinstance(x, Expr) and not isinstance(y, Expr):
        raise ValueError(f"{what}: ({x:g}, {y:g}) is one fixed place. A plain read, `dot.get_center()`, is where the "
                         "dot is at this line: pass the dot itself, or `dot.live.get_center()`")
    return x, y


def _duration(seconds) -> float | None:
    if seconds is None:
        return None
    d = float(seconds)
    if not d > 0:
        raise ValueError(f"dissipating_time is a number of seconds above 0, or None to keep the whole line, not {d:g}")
    return d


__all__ = ["TracedPath"]
