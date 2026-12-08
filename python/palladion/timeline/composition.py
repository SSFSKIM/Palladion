"""Manim's composition of animations (C3 AD5; owner V3): `AnimationGroup`, `LaggedStart`,
`LaggedStartMap` and `Succession`.

Ported from `manim/animation/composition.py` of Manim CE 0.20.1 (MIT: the licences of
3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; what changed is below): the members'
timings (`build_animations_with_timings`), the group's run time (`init_run_time`), its
progress through its rate function (`interpolate`), and the defaults as executed (a
`LaggedStartMap` gives its keywords to its members, not to itself).

What changed: Manim plays a group frame by frame, mutating its members' objects. Here a
lagged group (`AnimationGroup`, `LaggedStart`, `LaggedStartMap`) makes no intervals of
its own: it is one leaf of the timeline, and per node and property one clip whose value
is piecewise in the group's progress, every member computing its change from the state
at the group's start (Manim's `AnimationGroup.begin` begins every member at once). A
`Succession` is a `Sequential` of its members, each a clip that starts from what the one
before it left, handing off on the frame grid. Two members that write one property of
one object compose as AD5 states (a named difference): the last listed of those inside
their own windows shows, the value last written holds where none is, and the group ends
at the last listed writer's end value. Members are introduced at the group's start and
removed at its end, as Manim's `_setup_scene` and `clean_up_from_scene` do.
"""

from __future__ import annotations

import math
from fractions import Fraction

from palladion import expr as X
from palladion.rate import linear

from .animation import Animation, Change

DEFAULT_LAGGED_START_LAG_RATIO = 0.05


def _flatten(animations) -> list:
    """Manim's `flatten_iterable_parameters`: an iterable among the arguments gives its items."""
    out = []
    for a in animations:
        if isinstance(a, Animation):
            out.append(a)
        elif isinstance(a, (list, tuple)) or (hasattr(a, "__iter__") and not isinstance(a, (str, bytes))):
            out.extend(a)
        else:
            out.append(a)
    return out


class AnimationGroup(Animation):
    """Plays its members as one animation: member k starts at Σ run_time[j] · lag_ratio
    over the members before it, in the group's own time, which the group's rate function
    maps its progress onto. Its run time is the latest member end unless given."""

    def __init__(self, *animations, group=None, run_time=None, rate_func=linear, lag_ratio: float = 0,
                 key: str | None = None):
        anims = _flatten(animations)
        for a in anims:
            if not isinstance(a, Animation):
                raise TypeError(f"{type(self).__name__} plays animations, not {type(a).__name__}: a Sequential or a "
                                "Parallel is a group of the timeline, and an animation group holds animations")
        self.animations = anims
        for a in anims:
            if a.length[0] != "fixed":
                raise ValueError(f"{type(self).__name__}: {type(a).__name__}'s run_time is elastic, and a member of "
                                 "an animation group has a fixed length: put elastic content in a Sequential")
        self.group = group
        self._build_timings(lag_ratio)
        if run_time is None:
            run_time = self.max_end_time
        super().__init__(*self._mobjects(), run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)

    def _mobjects(self) -> list:
        out = []
        for a in self.animations:
            for m in a.mobjects:
                if not any(m is x for x in out):
                    out.append(m)
        return out

    def _build_timings(self, lag_ratio) -> None:
        """Manim's `build_animations_with_timings`: (start, end) of each member in the
        group's own time, exactly (fractions when the run times are)."""
        run_times = [_exact(a.run_time) for a in self.animations]
        lag = _exact(lag_ratio)
        starts, t = [], 0
        for i, r in enumerate(run_times):
            starts.append(t)
            t = t + r * lag
        self.timings = [(s, s + r) for s, r in zip(starts, run_times, strict=True)]
        self.max_end_time = max((e for _, e in self.timings), default=0)

    # -- presence: at the group's start and end (Manim's _setup_scene, clean_up_from_scene)
    def introduces(self):
        return [m for a in self.animations for m in a.introduces()]

    def introduces_at_end(self):
        return [p for a in self.animations for p in a.introduces_at_end()]

    def removes(self):
        return [m for a in self.animations for m in a.removes()]

    def _handles(self) -> list:
        return [m for a in self.animations for m in a._handles()]

    def _groupable(self) -> bool:
        return all(a._groupable() for a in self.animations if not isinstance(a, Succession))

    def _successions(self) -> list:
        """Every `Succession` this group plays, through nested lagged groups, with its start
        in this group's own time: `(succession, offset)`. A `Succession` makes intervals of
        its own, which the compile places; nothing here may drop one."""
        out = []
        for (start, _), a in zip(self.timings, self.animations, strict=True):
            if isinstance(a, Succession):
                out.append((a, start))
            elif isinstance(a, AnimationGroup):
                inner = a._successions()
                if inner and (not a._linear() or _exact(a.run_time) != a.max_end_time):
                    raise NotImplementedError(f"a Succession inside a {type(a).__name__} whose rate function is not "
                                              "linear, or whose run time is not its members', is left to Manim's "
                                              "frame sampling, which V5 registers")
                out.extend((x, start + o) for x, o in inner)
        return out

    def _linear(self) -> bool:
        return self.rate_func is linear

    # -- change: one clip per node and property, piecewise in the group's progress --------
    def group_time(self, p):
        """The group's own time at its linear progress `p` (Manim: rate_func(alpha) · max_end_time)."""
        return self.rate_func(p) * float(self.max_end_time)

    def member_progress(self, k: int, tau):
        """Member k's linear progress at group time `tau`: clipped to [0, 1], as Manim's
        `interpolate` clips a begun member's sub-alpha (1 for a member of no length once begun)."""
        s, e = (float(x) for x in self.timings[k])
        if e == s:
            return _where(_ge(tau, s), 1.0, 0.0)
        return _clip01((tau - s) / (e - s))

    def changes(self) -> list[Change]:
        """The members' changes composed, per node and property, as a function of the
        group's progress. A `Succession` among the members makes intervals of its own,
        which the compile places; its changes are its own clips."""
        for a in self.animations:
            if isinstance(a, Succession):
                continue
            if not a._groupable():
                raise TypeError(f"{type(a).__name__} cannot be a member of {type(self).__name__}: its motion is not "
                                "a value of its progress (a spring is baked at build); put it beside the group in a "
                                "Parallel")
        writers: dict[tuple, list] = {}
        order: list[tuple] = []
        for k, a in enumerate(self.animations):
            if isinstance(a, Succession):
                continue
            for c in a.changes():
                key = (id(c.node), c.prop)
                if key not in writers:
                    writers[key] = []
                    order.append(key)
                writers[key].append((k, c))
        out = []
        for key in order:
            ws = writers[key]
            node, prop = ws[0][1].node, ws[0][1].prop
            out.append(Change(node, prop, self._composed(ws)))
        return out

    def _composed(self, ws: list):
        """The value of one property under its writers `ws` ((member index, change), in
        listing order), as a function of the group's linear progress and the value at
        its start."""
        timings = self.timings

        def value(p, cur):
            tau = self.group_time(p)
            if len(ws) == 1:  # its own progress; at the group's end its own end (Manim's finish())
                k, c = ws[0]
                inside = c.value(self.member_progress(k, tau), cur)
                return tuple(_where(_ge(p, 1.0), a, b) for a, b in zip(c.value(1.0, cur), inside, strict=True))
            last_k, last = ws[-1]
            v = list(last.value(0.0, cur))  # before every window: begin()'s writes, the last listed last
            # where no window is open: the value last written, the latest end (ties: the last listed)
            for k, c in sorted(ws, key=lambda w: (timings[w[0]][1], w[0])):
                done = _gt(tau, float(timings[k][1]))
                v = [_where(done, a, b) for a, b in zip(c.value(1.0, cur), v, strict=True)]
            for k, c in ws:  # inside its own window, the last listed of those open
                s, e = (float(x) for x in timings[k])
                inside = _and(_ge(tau, s), _ge(e, tau))
                v = [_where(inside, a, b) for a, b in zip(c.value(self.member_progress(k, tau), cur), v, strict=True)]
            end = last.value(1.0, cur)  # the group ends at the last listed writer's end value
            return tuple(_where(_ge(p, 1.0), a, b) for a, b in zip(end, v, strict=True))

        return value


class LaggedStart(AnimationGroup):
    """An `AnimationGroup` whose members start `lag_ratio` of a member's run time apart
    (0.05 by default)."""

    def __init__(self, *animations, lag_ratio: float = DEFAULT_LAGGED_START_LAG_RATIO, **kwargs):
        super().__init__(*animations, lag_ratio=lag_ratio, **kwargs)


class LaggedStartMap(LaggedStart):
    """`animation_class` played on each part of `mobject`, lagged: Manim's arguments, and
    its keywords go to the members (the group keeps its linear rate and 2 s)."""

    def __init__(self, animation_class, mobject, arg_creator=None, run_time=2, lag_ratio: float = DEFAULT_LAGGED_START_LAG_RATIO,
                 **kwargs):
        if arg_creator is None:
            def arg_creator(mob):
                return mob
        args_list = [arg_creator(submob) for submob in mobject]
        anim_kwargs = dict(kwargs)
        anim_kwargs.pop("lag_ratio", None)
        key = anim_kwargs.pop("key", None)
        animations = [animation_class(*args, **anim_kwargs) for args in args_list]
        super().__init__(*animations, run_time=run_time, lag_ratio=lag_ratio, key=key)


class Succession(AnimationGroup):
    """Its members one after another (`lag_ratio=1`), as a `Sequential` of them: their
    run times scaled to the group's, the group's rate function across them, each member
    starting from what the one before it left. Hand-offs fall on the frame grid."""

    def __init__(self, *animations, lag_ratio: float = 1, **kwargs):
        super().__init__(*animations, lag_ratio=lag_ratio, **kwargs)
        if self.lag_ratio != 1:
            raise NotImplementedError(f"Succession(lag_ratio={lag_ratio}): members that overlap are left to Manim's "
                                      "frame sampling, which V5 registers; write an AnimationGroup or LaggedStart")

    def removes(self):
        return [m for a in self.animations for m in a.removes()]

    def _groupable(self) -> bool:
        return False

    def plan(self):
        """The members' spans in the group's linear progress, [a, b] each: under a linear
        rate function a member's share of the group's run time; under an increasing one,
        where the rate function reaches the member's start and end (found by bisection)."""
        M = float(self.max_end_time)
        if M == 0:
            return [(0.0, 0.0) for _ in self.animations]
        if self.rate_func is linear:
            return [(float(s) / M, float(e) / M) for s, e in self.timings]
        g = _monotone(self.rate_func, type(self).__name__)
        return [(g(float(s) / M), g(float(e) / M)) for s, e in self.timings]

    def member_value(self, k: int, span, change: Change):
        """Member k's change over its own interval, `span` its share of the group's
        progress: its linear progress inside the member's interval maps to the group's,
        then through the group's rate function to the member's own progress."""
        a, b = span
        M = float(self.max_end_time)
        s, e = (float(x) for x in self.timings[k])

        def value(p, cur):
            tau = self.rate_func(a + p * (b - a)) * M
            q = _clip01((tau - s) / (e - s)) if e > s else 1.0
            return tuple(change.value(q, cur))

        return value


# Expression helpers that fold numbers: a nested group's member is asked for its value
# at progress 0 and 1, where everything is a number.
def _num(v) -> bool:
    return not isinstance(v, X.Expr)


def _where(c, a, b):
    if _num(c):
        return a if c else b
    return X.where(c, a, b)


def _ge(a, b):
    return a >= b if _num(a) and _num(b) else X.lift(a) >= b if _num(a) else a >= b


def _gt(a, b):
    return a > b if _num(a) and _num(b) else X.lift(a) > b if _num(a) else a > b


def _and(a, b):
    if _num(a):
        return b if a else False
    if _num(b):
        return a if b else False
    return a & b


def _clip01(v):
    if _num(v):
        return min(max(float(v), 0.0), 1.0)
    return X.minimum(X.maximum(v, 0.0), 1.0)


def _exact(v):
    if isinstance(v, (int, Fraction)):
        return Fraction(v)
    return Fraction(v) if isinstance(v, float) and math.isfinite(v) else v


def _monotone(rate, what: str):
    """The inverse of an increasing rate function from 0 to 1 over [0, 1], by bisection,
    or NotImplementedError naming V5 when it decreases or stops short."""
    xs = [i / 1000 for i in range(1001)]
    ys = [float(rate(x)) for x in xs]
    if abs(ys[0]) > 1e-12 or abs(ys[-1] - 1) > 1e-12 or any(b < a for a, b in zip(ys, ys[1:])):
        raise NotImplementedError(f"{what}: a rate function that decreases or does not run from 0 to 1 leaves the "
                                  "members' hand-offs to Manim's frame sampling, which V5 registers")

    def inverse(y: float) -> float:
        lo, hi = 0.0, 1.0
        for _ in range(80):
            mid = (lo + hi) / 2
            if float(rate(mid)) < y:
                lo = mid
            else:
                hi = mid
        return hi

    return inverse


__all__ = ["AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "DEFAULT_LAGGED_START_LAG_RATIO"]
