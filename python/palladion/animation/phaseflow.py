"""Manim's `PhaseFlow` as a warp (C3 V5, M4; AD8, AD13's table row), on the warp form of
`movement_warp.py`.

Ported from `manim/animation/movement.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim moves the subject one Euler step per frame:
at frame k it applies `p -> p + dt_k · function(p)`, `dt_k = virtual_time · (rate(a_k) -
rate(a_{k-1}))`, `a_k` the play's progress at that frame (`k / fps / run_time`, and 1 at
`finish`), through `VMobject.apply_function`, so each handle is carried with its anchor at
every step. Its frames therefore depend on the frame rate.

Here each drawn member gets one warp clip whose map iterates those steps in a bounded
loop (`expr.loop`) over the play's frames at the scene's frame rate, from the point
captured at the clip's start. The engine carries each handle once through the whole map,
which equals carrying it through each step in turn: the pulled handle `a + 0.01·d`
follows the same Euler recurrence as `a`. Step k of the loop is Manim's step of frame
k, `virtual_time · (rate(a_{k+1}) - rate(a_k))`, times the part of that frame elapsed at
the clip's progress `p`, `clamp((p - a_k) / (a_{k+1} - a_k), 0, 1)`: the steps already
passed are whole, the current one is taken in proportion, the later ones are zero. At a
frame's instant the map is Manim's frame; between two frames it moves straight from one
to the next, so the shutter steps inside a frame see the motion, and a jump or a turn of
the rate inside a frame moves nothing that Manim's frames do not.

- **Cost**: the loop runs every step of the clip for each point it maps, so a frame costs
  in proportion to the clip's length in frames (a whole run costs its frame count squared).
- **A fixed run time of whole frames** at the scene's frame rate: the loop's count is a
  build constant, Manim's frame count. An elastic length is refused at the author's line,
  one that is not whole frames at the compile.
- **In a group**, Manim steps a member at the group's frames. Where the group plays the
  member at its own length from a frame of the group's clock, those are the member's own
  frames; a group that plays it longer or shorter (a run time other than its members',
  or a nested one so retimed), or starts it between two frames, takes other steps, which
  the member's window does not hold yet (the kernel's member clock, V3): refused,
  naming the rewrite.
- **A function that cannot be traced** is refused with the tracer's reason (its form would
  be a stepped bake of the points, AD13); one that moves z is refused, and one that reads
  z reads the point's depth as the clip starts (`_warp.py`). The flow holds each point's
  depth: a z velocity that is not 0 by its form (0 only at z = 0) is refused on a member
  not known to lie on z = 0 when it starts.
- **Handles** follow the subject's settings, for its whole family, as Manim applies each
  step to the subject (`_warp.receiver_smooths`): where it smooths after applying
  functions, every member's handles are smoothed after the map (the warp's
  `smooth_handles`), which equals Manim's smoothing after every step, as a smoothing reads
  only the anchors. A handle factor other than 0.01 is refused, and so is a subject that is
  not a `VMobject` (a `Group`, whose handles Manim maps as points).
- Manim's `suspend_mobject_updating=False` and `rate_func=linear` are the defaults; the
  rate function is applied to the play's progress as Manim's `interpolate_mobject` applies
  it, so `lag_ratio` and `reverse_rate_function` change nothing, as there.
"""

from __future__ import annotations

from fractions import Fraction

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND, to_flicks
from palladion.rate import linear

from ._base import ManimAnimation
from ._warp import Z, bind, check_depth, depth, keeps_z, reads, receiver_smooths

_X, _Y = X.param(0), X.param(1)


def _traced_flow(function, what: str) -> tuple:
    """`function` of a point `[x, y, z]`: `((vx, vy), plane)`, the velocity's two
    expressions of params 0, 1 and the depth 3, and whether its z is not 0 by its form."""
    if not callable(function):
        raise TypeError(f"{what}: the function maps a point to a velocity, not {type(function).__name__}")
    try:
        out = function(np.array([_X, _Y, Z], dtype=object))
        out = [X.lift(o) for o in np.asarray(out, dtype=object).reshape(-1)]
    except Exception as e:  # what the tracer met: its own reason, kept as the cause
        raise TypeError(f"{what}: its function cannot be traced into the warp's map, so it is refused rather than "
                        f"sampled: {str(e).rstrip('.')}. The form for a function that cannot be traced is a stepped "
                        "bake of the points, which does not exist yet; one written with numpy's functions on its "
                        "argument (a branch as np.where) traces") from e
    if len(out) != 3:
        raise ValueError(f"{what}: the function gives a velocity of 3 coordinates, got {len(out)}")
    return (out[0], out[1]), keeps_z(out[2], what, "its velocity", velocity=True)


class PhaseFlow(ManimAnimation):
    """Flows `mobject` along `function` (a point to its velocity) for `virtual_time`, one
    Euler step per frame as Manim takes them. Each frame costs in proportion to the run's
    length in frames."""

    def __init__(self, function, mobject, virtual_time: float = 1, suspend_mobject_updating: bool = False,
                 rate_func=linear, *, run_time=1.0, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, introducer: bool = False, key: str | None = None):
        what = type(self).__name__
        if isinstance(run_time, tuple):
            raise ValueError(f"{what}: an elastic run time has no frame count to step by (Manim takes one step per "
                             "frame): give a fixed run_time")
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.function, self.virtual_time = function, virtual_time
        self._velocity, self._plane_only = _traced_flow(function, what)

    def _set_up(self):
        smooth = receiver_smooths(self.mobject, type(self).__name__)
        return [(m, smooth) for m in self.mobject.family_members_with_points()]

    def _steps(self, compiler) -> int:
        """Manim's frame count for this run at the scene's frame rate, refused unless the
        run is whole frames (the clip's frames are then Manim's)."""
        frame = compiler.core.frame  # Flicks per frame
        fps = Fraction(FLICKS_PER_SECOND, frame)
        n = len(np.arange(0, self.run_time, 1 / float(fps)))
        if to_flicks(self.run_time) != n * frame:  # the clip's length as the kernel rounds it
            raise ValueError(f"{type(self).__name__}: a run time of {self.run_time} s is not whole frames at "
                             f"{fps} fps; Manim's steps are its frames: give a run time of whole frames")
        return n

    def _check(self, compiler) -> None:
        check_depth(self, compiler, type(self).__name__, "its velocity", plane_only=self._plane_only)

    def _refuse_regrouped(self, compiler) -> None:
        """Refuses a member of a lagged group that is retimed, or starts between two of
        the group's frames (the module's docstring)."""
        from palladion.timeline import AnimationGroup

        if id(self) not in compiler.member_span:
            return
        frame = compiler.core.frame
        for g, _ in compiler.leaves:
            if not isinstance(g, AnimationGroup):
                continue
            window = next(((s, e) for a, s, e in g._branches() if a is self), None)
            if window is None:
                continue
            M, R = Fraction(g.max_end_time), Fraction(g.run_time)
            start, length = to_flicks(Fraction(window[0]) / M * R), to_flicks(Fraction(window[1] - window[0]) / M * R)
            if length != to_flicks(self.run_time):
                why = f"plays it over {length / FLICKS_PER_SECOND:g} s, not its {self.run_time} s"
            elif start % frame:
                why = "starts it between two of the group's frames"
            else:
                return
            raise NotImplementedError(
                f"{type(self).__name__}: {type(g).__name__} {why}; Manim steps a member at the group's frames, which "
                "are then not this flow's own, and the member's window cannot hold them yet: play the PhaseFlow on "
                "its own (in a Sequential beside the group), or give the group its members' run time and lags of "
                "whole frames")

    def _map(self, n: int, step: float, member=None):
        """The flow's map of `member` at the clip's progress (params 0 progress, 1 x, 2 y): the
        loop, the velocity reading the depth of the point captured at the clip's start."""
        rt, vt, rate = self.run_time, self.virtual_time, self.rate_func
        vx, vy = self._velocity
        deep = reads((vx, vy), 3)

        def alpha(k):  # Manim's progress at frame k: t_k / run_time, 1 at the end
            return X.where(k >= n, 1.0, (k * step) / rt)

        def fn(p, x, y):
            z = {3: depth(member, x, y, type(self).__name__)} if deep else {}

            def body(k, x, y):
                a0, a1 = alpha(k), alpha(k + 1)
                elapsed = X.minimum(X.maximum((p - a0) / (a1 - a0), 0.0), 1.0)  # of frame k
                dt = vt * (rate(a1) - rate(a0)) * elapsed
                ux, uy = bind((vx, vy), {0: x, 1: y, **z})
                return x + dt * ux, y + dt * uy

            return X.loop(n, (x, y), body)

        return fn

    def _write_clips(self, compiler, interval) -> None:
        self._refuse_regrouped(compiler)
        n = self._steps(compiler)
        step = 1 / float(Fraction(FLICKS_PER_SECOND, compiler.core.frame))
        for member, smooth in self._ready():
            compiler.warp(member.node, self._map(n, step, member), during=interval, smooth_handles=smooth)


__all__ = ["PhaseFlow"]
