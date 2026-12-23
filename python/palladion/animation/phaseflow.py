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
k, `virtual_time · (rate(a_{k+1}) - rate(a_k))` (`a_k` the flow's progress at frame k),
times the part of that frame elapsed on the clock, `clamp(p · n - k, 0, 1)` at the
clock's progress `p` over its `n` frames: the steps already
passed are whole, the current one is taken in proportion, the later ones are zero. At a
frame's instant the map is Manim's frame; between two frames it moves straight from one
to the next, so the shutter steps inside a frame see the motion, and a jump or a turn of
the rate inside a frame moves nothing that Manim's frames do not.

- **Cost**: the loop runs every step of the clip for each point it maps, so a frame costs
  in proportion to the clip's length in frames (a whole run costs its frame count squared).
- **A fixed run time of whole frames** at the scene's frame rate: the loop's count is a
  build constant, Manim's frame count. An elastic length is refused at the author's line,
  one that is not whole frames at the compile.
- **In a lagged group**, Manim steps a member at the group's frames, its progress the
  member's clamped alpha there (`AnimationGroup.interpolate`): the flow runs on the
  kernel's member clock (`Compiler.clock`), its loop over the outermost group's frames,
  frame k's progress the member's window on the clock at k / N. A group that plays the
  member longer takes more, smaller steps, and one that starts it between two frames a
  partial first step, as Manim's do. The group's run time must be whole frames (its
  frames are then Manim's).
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
  it, so `lag_ratio` and `reverse_rate_function` change nothing, as there. An outline that
  follows a value flows while this plays, and goes back; with `suspend_mobject_updating=False`
  given, it stays with its value.
"""

from __future__ import annotations

from fractions import Fraction

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND, to_flicks
from palladion.rate import linear
from palladion.timeline.compile import Clock

from ._base import ManimAnimation
from ._warp import Z, bind, captured, check_depth, depth, keeps_z, live_reads, reads, receiver_smooths, warped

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
    _refuse_loop_over_the_point((out[0], out[1]), what)
    return (out[0], out[1]), keeps_z(out[2], what, "its velocity", velocity=True)


def _refuse_loop_over_the_point(velocity, what: str) -> None:
    """Refuses a field holding a loop of its own (`expr.loop`, `summation`) whose body reads
    the point: the flow substitutes the state of its frame loop for the point
    (`PhaseFlow._map`), and a loop's body binds only its own variables, so C1's
    `substitute` refuses that state there (ValueError). Tried here, at the author's line,
    in a loop of one step as `_map` builds it."""
    failed = []

    def body(k, x, y):
        try:
            X.substitute(velocity, {0: x, 1: y})
        except ValueError as e:
            failed.append(e)
        return x, y  # the probe's own states: only the substitution is tried

    X.loop(1, (_X, _Y), body)
    if failed:
        raise NotImplementedError(
            f"{what}: its velocity field holds a loop (expr.loop or expr.summation) whose body reads the point, and "
            "the flow takes its Euler steps in a loop of its own, whose state cannot be read inside another loop's "
            "body. Write that loop over the point with Python's own loop (sum() of the terms, a for over a fixed "
            "count), which unrolls into the field; or start the field's loop from the point (its initial value) and "
            "read only its state in the body") from failed[0]


class PhaseFlow(ManimAnimation):
    """Flows `mobject` along `function` (a point to its velocity) for `virtual_time`, one
    Euler step per frame as Manim takes them. Each frame costs in proportion to the run's
    length in frames."""

    _NO_LAG = ("the flow takes one step a frame for the whole subject, as Manim's does, so a lag starts nothing "
               "later; flow the members one after another as `LaggedStart(*(PhaseFlow(function, m) for m in group), "
               "lag_ratio=...)`")

    def __init__(self, function, mobject, virtual_time: float = 1, suspend_mobject_updating: bool | None = None,
                 rate_func=linear, *, run_time=1.0, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, introducer: bool = False, key: str | None = None):
        what = type(self).__name__
        if isinstance(run_time, tuple):
            raise ValueError(f"{what}: an elastic run time has no frame count to step by (Manim takes one step per "
                             "frame): give a fixed run_time")
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=bool(suspend_mobject_updating), introducer=introducer, key=key)
        self._takes_over = suspend_mobject_updating is None
        self.function, self.virtual_time = function, virtual_time
        self._velocity, self._plane_only = _traced_flow(function, what)

    def _set_up(self):
        smooth = receiver_smooths(self.mobject, type(self).__name__, site=self.site)
        return [(m, smooth) for m in warped(self, self.mobject.family_members_with_points())]

    def _check(self, compiler) -> None:
        check_depth(self, compiler, type(self).__name__, "its velocity", reads_z=reads(self._velocity, 3),
                    plane_only=self._plane_only)
        self._refuse_varying_field(compiler)

    def _refuse_varying_field(self, compiler) -> None:
        """Refuses a velocity field whose outside inputs may change while the flow plays:
        Manim reads them afresh at every step, where the loop's every step reads them at
        the clip's start (`_write_clips` captures them). What a read depends on (`_inputs`)
        must be constant: no writer of it that the tree does not order before the flow (for
        a lagged member, before its group, where it captures) or after it, the flow's own
        warp of its geometry included; and each property a number the compile knows when
        the flow starts (`held`)."""
        what = type(self).__name__
        at = compiler.member_group.get(id(self), self)
        for e in live_reads(self._velocity):
            varying = e.op == X.Op.Time
            for node, prop in ([] if varying else _inputs(e.owner)):
                changes = compiler.shapes.changing(node) if prop == "choice" else []
                if any(not (compiler.before(w, at) or compiler.before(self, w)) or w is self
                       for w in (*compiler.writers(node, prop), *changes)):
                    varying = True
                elif prop != "geometry" and not changes and compiler.held(node, prop, at=at) is None:
                    varying = True
                if varying:
                    break
            if varying:
                raise NotImplementedError(
                    f"{what}: its velocity field reads {e!r}, which may change while the flow plays: Manim reads it "
                    "afresh at each frame's step, and the loop of the warp's map reads one value for every step. "
                    "The form for a field that varies over the flow is a stepped bake of the points (AD13), which "
                    "does not exist yet; play the change of what it reads before or after the flow")

    def _frames(self, compiler):
        """`(n, alpha)`: the frames Manim steps this flow at, the clock's (`Clock.frames`),
        and its progress at frame k, `clock.progress(k / n)` (an expression of k; 1 from frame
        n, its finish). Refused where the clock's length is not whole frames (a run time
        that is not, or one solved at build), and on a lagged group's clock where the
        group's run time is not: the kernel rounds that clock to whole frames, where Manim
        steps at k / (its run time · fps)."""
        frame, what = compiler.core.frame, type(self).__name__
        fps = Fraction(FLICKS_PER_SECOND, frame)
        clock = compiler.clock(self)
        group = compiler.member_group.get(id(self))

        def group_refused():
            return ValueError(f"{what}: its {type(group).__name__}'s run time of {group.run_time} s is not whole "
                              f"frames at {fps} fps; Manim steps a member at the group's frames: give the group a "
                              "run time of whole frames")

        # The group's own length decides first: a kernel may leave a lagged member's clock
        # without whole frames (`Clock.frames` None) because its group's are not.
        if group is not None and isinstance(group.run_time, (int, float, Fraction)) \
                and to_flicks(group.run_time) % frame:
            raise group_refused()
        n = clock.frames
        if n is None:
            raise ValueError(f"{what}: a run time of {self.run_time} s is not whole frames at {fps} fps; Manim's "
                             "steps are its frames: give a run time of whole frames")
        if group is not None and to_flicks(group.run_time) != n * frame:
            raise group_refused()
        return n, lambda k: X.where(k >= n, 1.0, clock.progress(k / n))

    def _map(self, n: int, alpha, member=None):
        """The flow's map of `member` at the clock's own progress `p` (`_Frames`), and the
        point `(x, y)` captured at the clock's start: the loop over the clock's `n` frames,
        frame k at the clock's progress k / n and the flow's `alpha(k)`, the velocity reading
        the depth of the captured point. Frame k's step is Manim's, from the flow's progress
        at its two ends, taken in the part of the frame elapsed on the clock: a member that
        starts or ends between two of a group's frames moves straight between Manim's two
        frames there too."""
        vt, rate = self.virtual_time, self.rate_func
        vx, vy = self.__dict__.get("_velocity_now", self._velocity)
        deep = reads((vx, vy), 3)

        def fn(p, x, y):
            z = {3: depth(member, x, y, type(self).__name__)} if deep else {}

            def body(k, x, y):
                a0, a1 = alpha(k), alpha(k + 1)
                elapsed = X.minimum(X.maximum(p * n - k, 0.0), 1.0)  # of frame k, on the clock
                dt = vt * (rate(a1) - rate(a0)) * elapsed
                ux, uy = bind((vx, vy), {0: x, 1: y, **z})
                return x + dt * ux, y + dt * uy

            return X.loop(n, (x, y), body)

        return fn

    def _write_clips(self, compiler, interval) -> None:
        n, alpha = self._frames(compiler)
        clock = _Frames(compiler.clock(self))
        members = self._ready()
        if clock.start > 0 and any(smooth for _, smooth in members):
            raise NotImplementedError(
                f"{type(self).__name__}: its subject smooths its handles after each step "
                "(make_smooth_after_applying_functions), and its lagged group starts it later than the group: Manim "
                "smooths on its first step, the warp from the group's start, rounding the corners while it waits. "
                "Give it no lag (the first member, or a group without one), or a subject that does not smooth")
        # The field's outside inputs are constant over the flow (`_check`): read at the start.
        self._velocity_now = captured(self._velocity)
        for member, smooth in members:
            compiler.warp(member.node, self._map(n, alpha, member), during=clock, smooth_handles=smooth)


_TRANSFORM = ("translation", "rotation", "angle", "scale")
# What else shapes a node's points, as the evaluator's box read depends on it
# (reads.cpp, kGeometryProps): a reveal writes the trim, not the geometry.
_SHAPING = ("trim_start", "trim_end", "dash_offset", "choice")


def _inputs(target) -> list:
    """The `(node, property)` pairs a read depends on: a property, itself; the world
    transform, the transform properties of its node and every node above; a box, those
    and the geometry and transform properties of every node below too (a box is of the
    node and its descendants, in the world), with what else shapes their points (trim,
    dash offset, which of its drawings it shows)."""
    node, above, n = target.node, [], target.node
    while n is not None:
        above.append(n)
        n = n.parent
    if target.channel == "property":
        return [(node, _prop_name(node, target.property))]
    out = [(n, p) for n in above for p in _TRANSFORM if hasattr(type(n), p)]
    if target.channel in ("anchor_box", "points_box"):
        stack = list(node.children)
        below = [node]
        while stack:
            c = stack.pop()
            below.append(c)
            stack.extend(c.children)
        out += [(n, p) for n in below[1:] for p in _TRANSFORM if hasattr(type(n), p)]
        out += [(n, "geometry") for n in below if hasattr(n, "warp")]
        out += [(n, p) for n in below for p in _SHAPING if hasattr(type(n), p)]
    return out


def _prop_name(node, pid: int) -> str:
    """The name of `node`'s animatable property `pid`."""
    from palladion.core.nodes import Prop

    for cls in type(node).__mro__:
        for name, v in vars(cls).items():
            if isinstance(v, Prop) and v.pid == pid:
                return name
    raise AttributeError(f"{type(node).__name__} has no property {pid}")


class _Frames(Clock):
    """The kernel's clock for a flow (`Compiler.clock`), handing the map the clock's own
    progress rather than the member's: a flow steps at the clock's frames, its fraction of a
    frame read on the clock, its Euler increments from the member's progress at the frames
    (`PhaseFlow._map`). Its window stays the member's, for what the kernel checks of it."""

    def __init__(self, clock: Clock):
        super().__init__(clock.interval, clock.start, clock.end)

    def progress(self, p):
        return p


__all__ = ["PhaseFlow"]
