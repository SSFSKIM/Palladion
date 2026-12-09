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
on what the last listed writer's `finish()` leaves (Manim finishes every member, in order,
only when the play ends: a member at progress 1 inside the group is not finished). Members are introduced at the group's start and
removed at its end, as Manim's `_setup_scene` and `clean_up_from_scene` do.
"""

from __future__ import annotations

import math
from fractions import Fraction

from palladion import expr as X
from palladion.rate import linear

from .animation import Animation, Change, played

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

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.animations = [a._copy_tree(made) for a in self.animations]
        return new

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

    def replaces(self):
        return [p for a in self.animations for p in a.replaces()]

    def places(self):
        return [p for a in self.animations for p in a.places()]

    def _handles(self) -> list:
        return [m for a in self.animations for m in a._handles()]

    def _played(self) -> list:
        """The members as the compile plays them (`played`: a wrapper's stand-in)."""
        return [played(a) for a in self.animations]

    def _groupable(self) -> bool:
        return all(a._groupable() for a in self._played() if not isinstance(a, Succession))

    def _suspends_nodes(self) -> list:
        """The whole group's nodes (Manim's `AnimationGroup.begin` suspends its group):
        the families of the members' handles, or with `group=` that group and each
        member's own; with suspension off, the members' own. A `Succession` among the
        members at any depth is left out: its members are their own leaves, each
        suspending from its start to its hand-off."""
        from palladion.mobject.handle import family_nodes

        own = [n for a in self._played() if not isinstance(a, Succession) for n in a._suspends_nodes()]
        if not self.suspend_mobject_updating:
            return own
        if self.group is not None:
            return own + family_nodes([self.group], type(self).__name__)
        return family_nodes(_unsequenced(self), type(self).__name__)

    def _branches(self) -> list:
        """Every member this group plays on an interval of its own, through nested lagged
        groups, with its start and end in this group's own time: `(member, start, end)`.
        A `Succession` makes intervals of its own, and a member that writes clips of its
        own (`Animation._write_clips`, a warp; a nested group's own included) writes them
        on its own interval; the compile places both at their lag. A nested group retimed
        uniformly (a linear rate, a run time other than its members') scales its members'
        windows; a Succession inside one is refused (it runs at its own length). Nothing
        here may drop one."""
        out = []
        for (start, end), a in zip(self.timings, self._played(), strict=True):
            if isinstance(a, Succession):
                out.append((a, start, end))
                continue
            if isinstance(a, AnimationGroup):
                inner = a._branches()
                if inner:
                    k = _exact(a.run_time) / a.max_end_time if a.max_end_time else Fraction(0)
                    if not a._linear() or (k != 1 and any(isinstance(x, Succession) for x, _, _ in inner)):
                        raise NotImplementedError(
                            f"a Succession, or a member that writes clips of its own, inside a {type(a).__name__} "
                            "whose rate function is not linear (or a Succession inside one whose run time is not "
                            "its members') is left to Manim's frame sampling, which V5 registers: give that group "
                            "a linear rate (and, around a Succession, its members' run time)")
                    out.extend((x, start + s * k, start + e * k) for x, s, e in inner)
            if a._writes_own_clips():
                out.append((a, start, end))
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
        members = self._played()
        for a in members:
            if isinstance(a, Succession):
                continue
            if not a._groupable():
                raise TypeError(f"{type(a).__name__} cannot be a member of {type(self).__name__}: its motion is not "
                                "a value of its progress (a spring is baked at build); put it beside the group in a "
                                "Parallel")
        writers: dict[tuple, list] = {}
        order: list[tuple] = []
        for k, a in enumerate(members):
            if isinstance(a, Succession):
                continue
            for c in a.changes():
                key = (id(c.node), c.prop)
                if key not in writers:
                    writers[key] = []
                    order.append(key)
                writers[key].append((k, c))
        self._turns_after_stretch(writers)
        out = []
        for key in order:
            ws = writers[key]
            node, prop = ws[0][1].node, ws[0][1].prop
            for k, c in ws:
                self._holds(k, c)
            by = tuple(dict.fromkeys(m for k, c in ws for m in (c.by or (members[k],))))
            out.append(Change(node, prop, self._composed(ws), finish=_finish_of(ws[-1][1]),
                              stretches=any(c.stretches for _, c in ws), from_scene=any(c.from_scene for _, c in ws),
                              deepens=any(c.deepens for _, c in ws),
                              chain=_one_chain_of(ws), by=by))
        return out

    def _turns_after_stretch(self, writers: dict) -> None:
        """Refuses one member stretching a node unevenly and another turning it: inside
        one group the windows interleave (a lag, a rate function), so the stretch is not
        proved to come before the turn, and a stretch along the scene's axes of a turned
        node is a shear."""
        stretch: dict[int, tuple] = {}
        turn: dict[int, set] = {}
        for (nid, prop), ws in writers.items():
            for k, c in ws:
                if c.stretches:
                    stretch.setdefault(nid, (k, c.node))
                if prop in ("angle", "rotation"):
                    turn.setdefault(nid, set()).add(k)
        for nid, (k, node) in stretch.items():
            if turn.get(nid, set()) - {k}:
                raise NotImplementedError(
                    f"{type(self.animations[k]).__name__}, a member of {type(self).__name__}, stretches a node "
                    "unevenly that another member turns: along the scene's axes the stretch of a turned node is a "
                    "shear, which a node's transform cannot hold. Stretch it in an earlier step of a Sequential, or "
                    "before the timeline")

    def _holds(self, k: int, c: Change) -> None:
        """Refuses a member whose value reads live state when the group would show it held:
        in Manim a member that has finished (or not begun) inside the group is not asked
        again, so it keeps what it last wrote, while a clip of the group evaluates its
        reads at every instant. Before its window it holds what its begin() wrote at the
        group's start, likewise. Only a member that begins and ends with the group (under
        a rate function that never turns back) is asked throughout. The scene's time is
        live state too."""
        s, e = (_exact(x) for x in self.timings[k])
        if (s == 0 and e == self.max_end_time and (self._linear() or _inside(self.rate_func))) or not _live(c):
            return
        raise NotImplementedError(
            f"{type(self.animations[k]).__name__}, a member of {type(self).__name__}, writes {c.prop} from state it "
            "reads live, and the group holds what it wrote outside its window (before it begins, what it wrote at "
            "the group's start; after, what it wrote last), which one clip of the group cannot read back: put the "
            "member beside the group in a Parallel, or give it the group's whole window")

    def _composed(self, ws: list):
        """The value of one property under its writers `ws` ((member index, change), in
        listing order), as a function of the group's linear progress and the value at
        its start."""
        timings = self.timings

        def value(p, cur):
            tau = self.group_time(p)
            if len(ws) == 1:  # its own progress (a member at progress 1 is not finished: see finish)
                k, c = ws[0]
                return tuple(c.value(self.member_progress(k, tau), cur))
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
            return tuple(v)

        return value


# The engine's timing limit (cpp/eval timing.h): bounds and the solved timeline within
# +-2^48 Flicks.
ENGINE_FLICKS = 2**48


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
    starting from what the one before it left. Hand-offs fall on the frame grid. Under a
    rate function that stops short of a member it plays as Manim's frames for that,
    a lagged group's (`_stands_for`)."""

    def __init__(self, *animations, lag_ratio: float = 1, **kwargs):
        super().__init__(*animations, lag_ratio=lag_ratio, **kwargs)
        # Below 1 Manim still plays one member at a time: each begins when the one before
        # ends, at its own lagged progress (`member_value` on the group's clock).
        if self.lag_ratio > 1:
            raise NotImplementedError(
                f"Succession(lag_ratio={lag_ratio}): Manim begins each member when the one before ends and asks it "
                "for a progress below 0 until its lagged start, which a member's rate function may carry below 0 "
                "(linear extrapolates). Where each member's rate function holds 0 there (smooth, ...), the frames "
                "are a Succession with the gaps as waits: Succession(a, Wait((lag_ratio - 1) * a.run_time), b, ...) "
                "with the run time scaled as the group's")
        if self.lag_ratio < 0:
            raise NotImplementedError(f"Succession(lag_ratio={lag_ratio}): a member that starts before the one "
                                      "before it is not built; give it a lag_ratio in [0, 1]")

    def removes(self):
        return [m for a in self.animations for m in a.removes()]

    def replaces(self):
        return [p for a in self.animations for p in a.replaces()]

    def places(self):
        return [p for a in self.animations for p in a.places()]

    def _groupable(self) -> bool:
        return False

    def _suspends_nodes(self) -> list:
        """None of its own: Manim's `Succession.begin` begins only its first member, and
        each member suspends its own nodes from its start to its hand-off (its own leaf)."""
        return []

    def _stops_short(self) -> bool:
        """Whether its rate function, never decreasing, ends before the group's time
        reaches the end of a member before the last (Manim never begins the members after
        it while the group plays)."""
        from palladion.core import timing as T

        if len(self.timings) < 2:
            return False
        try:
            ys = [float(self.rate_func(i / 1024)) for i in range(1025)]
        except TypeError:
            return False  # a rate function that does not take numbers: the compile says so
        if any(b < a for a, b in zip(ys, ys[1:])):
            return False  # a rate function that decreases: refused by the clock
        M = T.to_flicks(_exact(self.max_end_time))
        return any(ys[-1] * M < T.to_flicks(_exact(e)) for _, e in self.timings[:-1])

    def _stands_for(self):
        """Where its rate function stops short of a member (`_stops_short`): Manim's frames,
        an `AnimationGroup(lag_ratio=1)` of its members under its rate function and run
        time (Manim's Succession plays the members it reaches on its clock and never
        begins the rest, and its `finish()` puts each member at its end, as the group's
        does; measured bit-identical on Manim 0.20.1). The group begins every member at
        its start, where Manim's Succession begins each when it is reached: the same
        frames while no two members write one property of one object, refused otherwise
        (`_StopsShort`)."""
        if self.lag_ratio != 1 or not self._stops_short():
            return None
        return _StopsShort(*self.animations, group=self.group, lag_ratio=1, rate_func=self.rate_func,
                           run_time=self.run_time, key=self.key)

    def clock(self, frame_flicks: int) -> tuple[int, list[int]]:
        """The group on the frame grid of `frame_flicks`: `N`, its run time in whole frames,
        and the frame at which each member begins, `bounds[k]` (`bounds[-1] == N`): the
        first frame `i` whose group time, `rate_func(i / N) · max_end_time`, reaches the
        end of the member before (Manim moves on when the time is at or past it). Times
        are the emitter's Flicks. A run longer than the engine's timing holds (2^48 Flicks)
        is refused before anything is sampled; under a linear rate function the hand-offs
        are exact from the members' cumulative times, under another found by bisection
        over the frames (never a table of them)."""
        from palladion.core import timing as T

        R = T.to_flicks(_exact(self.run_time))
        N = (2 * R + frame_flicks) // (2 * frame_flicks)
        if N * frame_flicks > ENGINE_FLICKS:
            raise ValueError(f"{type(self).__name__}: a run of {R / T.FLICKS_PER_SECOND:g} s is longer than the "
                             f"engine's timing holds (2^48 Flicks, about {ENGINE_FLICKS / T.FLICKS_PER_SECOND / 86400:.1f} "
                             "days): split it into several Successions")
        M = T.to_flicks(_exact(self.max_end_time))
        ends = [T.to_flicks(_exact(e)) for _, e in self.timings[:-1]]
        bounds = [0]
        if N == 0 or M == 0:
            return N, [0] * len(self.timings) + [N]
        if self._linear():  # i / N · M >= e  <=>  i >= e · N / M, in integers
            for e in ends:
                bounds.append(max(-((-e * N) // M), bounds[-1]))
            return N, bounds + [N]
        rate = self.rate_func
        samples = [float(rate(i / 1024)) for i in range(1025)]
        if any(b < a for a, b in zip(samples, samples[1:])):
            raise NotImplementedError(f"{type(self).__name__}: a rate function that decreases leaves the members' "
                                      "hand-offs to Manim's frame sampling, which V5 registers; write the members "
                                      "in a Sequential, each with its own rate function")
        for e in ends:
            lo, hi = bounds[-1], N
            if float(rate(hi / N)) * M < e:
                raise NotImplementedError(
                    f"{type(self).__name__}(lag_ratio={self.lag_ratio}): its rate function stops short of a member, "
                    "which Manim never begins while it plays and finishes at its end. Write it as "
                    "Sequential(Succession(<the members it reaches>, lag_ratio=..., rate_func=<its rate scaled to "
                    "their time>, run_time=<its run time>), Succession(<the rest>, run_time=0))")
            while lo < hi:  # the first frame at or past the member's end
                mid = (lo + hi) // 2
                if float(rate(mid / N)) * M >= e:
                    hi = mid
                else:
                    lo = mid + 1
            bounds.append(lo)
        return N, bounds + [N]

    def member_value(self, k: int, frames, change: Change):
        """Member k's change over its frames `(b0, b1, N)` of the group's clock: its linear
        progress there is the group's, then the group's time through the rate function,
        and the member's own progress is that time over its window."""
        b0, b1, N = frames
        M = float(self.max_end_time)
        s, e = (float(x) for x in self.timings[k])

        def value(p, cur):
            tau = self.rate_func((b0 + p * (b1 - b0)) / N if N else 1.0) * M
            q = _clip01((tau - s) / (e - s)) if e > s else 1.0
            return tuple(change.value(q, cur))

        return value


class _StopsShort(AnimationGroup):
    """A `Succession` whose rate function stops short of a member, played as Manim's
    frames for it (`Succession._stands_for`)."""

    def changes(self) -> list[Change]:
        seen: dict[tuple, int] = {}
        for k, a in enumerate(self._played()):
            if isinstance(a, Succession):
                continue
            for c in a.changes():
                j = seen.setdefault((id(c.node), c.prop), k)
                if j != k:
                    name = c.node.type_name if c.node.key is None else f"{c.node.type_name} {c.node.key!r}"
                    raise NotImplementedError(
                        f"Succession whose rate function stops short of a member, with members {j + 1} and {k + 1} "
                        f"writing {name}'s {c.prop}: Manim begins each member from what the one before left and its "
                        "finish() puts those it never reaches at their ends, which one clip from the group's start "
                        "does not hold. Write it as Sequential(Succession(<the members it reaches>, rate_func=<its "
                        "rate scaled to their time>, run_time=<its run time>), Succession(<the rest>, run_time=0))")
        return super().changes()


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


def _finish_of(c: Change):
    """What a member's `finish()` leaves: its own finish, else its value at progress 1."""
    if c.finish is not None:
        return c.finish
    return lambda cur: tuple(c.value(1.0, cur))


def _inside(rate) -> bool:
    """Whether a group's rate function keeps a member that spans the group inside its
    window until the end: it never turns back, starts at 0 and stays below 1 before
    progress 1 (where it reaches 1, Manim finishes the member and asks it no more)."""
    ys = [float(rate(i / 1024)) for i in range(1025)]
    return ys[0] >= 0 and all(y < 1 for y in ys[:-1]) and all(b >= a for a, b in zip(ys, ys[1:]))


def _live(c: Change) -> bool:
    """Whether a change's value reads state live: a read not captured at the start, or the
    scene's time."""
    n = getattr(type(c.node), c.prop).components
    out = c.value(X.param(0), tuple(X.param(i + 1) for i in range(n)))
    return _reads_live([x for x in out if isinstance(x, X.Expr)])


def _reads_live(exprs) -> bool:
    """Whether any of `exprs` reads live state: a read not captured at a clip's start, or
    the scene's time."""
    from palladion.ir.schema_fb import ExprOp

    stack, seen = list(exprs), set()
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        if e.op == ExprOp.Time or (e.op == ExprOp.Read and not e.owner.captured):
            return True
        stack.extend(e.args)
    return False


__all__ = ["AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "DEFAULT_LAGGED_START_LAG_RATIO"]


def _unsequenced(g: AnimationGroup) -> list:
    """The handles a group's members animate, less those of a Succession at any depth."""
    out = []
    for a in g._played():
        if isinstance(a, Succession):
            continue
        out.extend(_unsequenced(a) if isinstance(a, AnimationGroup) else a.mobjects)
    return out


def _one_chain_of(ws) -> object:
    """The chain every one of a node's merged changes came from, else None (several)."""
    chain = ws[0][1].chain
    return chain if all(c.chain is chain for _, c in ws) else None

