"""The course of a camera that is put at a place (`Camera.at`) or turned by data (`Camera.turn`): what each of its moves
makes of where it was, one after another, as one value over the whole scene.

A camera either goes round what it looks at, where its distance and its two angles are what is said, or it stands, where
its place is said and they follow. A move between two places goes straight through the world, one of the angles goes round,
and each begins where the one before it ended, whichever that was. So the moves are gone through in the order they start,
each with its share, a value from 0 to 1 that alone is animated, and what the camera goes by is worked out from all of
them. (`Camera._join` does that for a camera of which no place is said, and writes what it always wrote.)

The same steps with the moves' ends in place of their shares say where it is after them, in numbers where the script knows
them (`settled`)."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.mobject.frame import add, mul
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr

from . import place as L

_STEPS = 1024  # along a straight way
_ANGLES = ("distance", "azimuth", "elevation")


@dataclass(frozen=True)
class Pose:
    target: tuple
    distance: object
    azimuth: object
    elevation: object
    fov: object
    roll: object = 0.0
    lean: object = 0.0  # what is added to the roll near straight above, for the picture not to spin (`place.py`)
    home: object = 0.0  # the azimuth stated last
    place: tuple | None = None  # where it stands, if that is what is said
    turned: bool = False  # by data: what it looks at follows
    came: object = 0.0  # how far it has come forward (`Camera._coming`)

    @property
    def back(self) -> tuple:
        ca, sa, ce, se = (L.ratio(f, v) for v in (self.azimuth, self.elevation) for f in (X.cos, X.sin))
        return mul(ce, ca), mul(ce, sa), se

    @property
    def stands(self) -> tuple:
        return self.place or tuple(add(t, mul(self.distance, b)) for t, b in zip(self.target, self.back))

    @property
    def way(self) -> tuple:
        """From what it looks at to where it stands."""
        return tuple(map(L.sub, self.place, self.target))

    @property
    def up(self):
        """The azimuth that says which way is up."""
        return L.sub(self.azimuth, self.lean if self.elevation >= 0 else -self.lean)


def _numbers(*of) -> bool:
    return not any(map(is_expr, of))


def aimed(s: Pose, before=None) -> Pose:
    """`s`, which stands at a place, with its distance and angles from there; `before`: the azimuth it is counted on from."""
    distance, azimuth, elevation = L.seen_from(s.way, s.home if before is None else before, s.home)
    up = L.up_at(azimuth, elevation, s.home)
    return replace(s, distance=distance, azimuth=azimuth, elevation=elevation,
                   lean=0.0 if up is azimuth else L.lean(up, azimuth, elevation))


def turned(s: Pose, q) -> Pose:
    """`s` turned by the four numbers `q`, where it stands."""
    back, azimuth, elevation, roll = L.seen_by_turn(q, s.azimuth, s.home)
    target = tuple(L.sub(p, mul(s.distance, b)) for p, b in zip(s.place, back))
    return replace(s, target=target, azimuth=azimuth, elevation=elevation, roll=roll, lean=0.0, turned=True)


class Course:
    """`first`, then each of `moves`, in the order they start (`order`, None where each is over before the next)."""

    def __init__(self, camera, first: Pose, moves: list, order):
        self.camera, self.first, self.moves, self.order = camera, first, moves, order

    # -- where it is after all of them ---------------------------------------------------------
    def settled(self) -> Pose:
        s = self.first
        for m in self.moves:
            s = self._step(s, m, float(m.rate_func(1.0)))
        return s

    # -- at each moment --------------------------------------------------------------------------
    def poses(self) -> Pose:
        s = rest = self.first
        if s.place is not None and not s.turned:
            s = replace(s, lean=self._over_time(rest, s, rest.lean))
        self._final = {}  # by the node of a share: what it ends at
        for i, m in enumerate(self.moves):
            running = [] if self.order is None else [k for k in self.moves[:i] if not self.order.before(k, m)]
            own = m._share("pose")
            there = self._step(rest, m, 1.0)
            s = self._step(s, m, own, running, (rest, there))
            rest = self._step(rest, m, float(m.rate_func(1.0)))
            self._final[id(m._shares["pose"].node)] = float(m.rate_func(1.0))
        return s

    def _step(self, s: Pose, m, own, running=(), ways=None) -> Pose:
        """What the move `m`, `own` of it done, makes of `s`. `ways`: where it goes from and to, where `own` is a share."""
        camera = self.camera
        ends = {n: m._ends[t] for n, t in camera._values.items() if t in m._ends}
        looks = [m._ends[t] for t in camera._target] if camera._target[0] in m._ends else None
        keep = (lambda v: v) if ways is None else self._keeper(m)

        def go(value, given):
            end, by = given
            if by:
                return add(value, mul(own, end))
            then = m._when_it_ends(value, running) if running else value
            left = 0.0 if then is value else L.sub(value, then)
            return add(add(then, mul(own, L.sub(end, then))), left)

        round_it, aim = any(n in ends for n in _ANGLES), False
        if s.turned and m._turn is None and (looks or round_it or "roll" in ends):  # it is let go of
            s = replace(s, turned=False, roll=keep(s.roll), target=s.target if looks else tuple(map(keep, s.target)))
            aim = True
        if s.place is not None and round_it:
            s, aim = replace(s, place=None, lean=keep(s.lean), home=keep(s.home), **{n: keep(getattr(s, n)) for n in _ANGLES}), False
        n, back = s, s.back
        if m._by:
            axes = camera_axes(s)
            way = [mul(own, sum_of(m._by, axes, k)) for k in range(3)]
            n = replace(n, target=tuple(map(add, n.target, way)), place=n.place and tuple(map(add, n.place, way)),
                        came=add(n.came, mul(own, m._by[0])))
        if looks:
            n = replace(n, target=tuple(map(go, s.target, looks)))
            if s.place is None and m._at is None:
                n = replace(n, came=L.sub(n.came, L.dot(tuple(map(L.sub, n.target, s.target)), back)))
        if m._at is not None or m._turn is not None:
            if s.place is None:
                n = replace(n, place=s.stands, home=keep(s.azimuth) if m._home is None else m._home)
            elif m._home is not None:
                n = replace(n, home=m._home)
        if m._at is not None:
            n = replace(n, place=tuple(go(p, (end, False)) for p, end in zip(n.place, m._at)))
            by = tuple(map(L.sub, n.place, s.stands))
            n = replace(n, came=L.sub(n.came, L.dot(by, back)))
            if s.turned:
                n = replace(n, target=tuple(map(add, n.target, by)))
        if round_it:
            for name in _ANGLES:
                if name in ends:
                    n = replace(n, **{name: go(getattr(s, name), ends[name])})
            n = replace(n, came=L.sub(n.came, L.sub(n.distance, s.distance)))
            if "azimuth" in ends or "elevation" in ends:
                n = replace(n, lean=mul(s.lean, L.sub(1.0, own)), home=n.azimuth)
        for name in ("fov", "roll"):
            if name in ends:
                n = replace(n, **{name: go(getattr(n, name), ends[name])})
        if m._turn is not None:
            q = L.between_turns(L.quaternion(s.azimuth, s.elevation, add(s.roll, s.lean)), m._turn, own)
            n = turned(replace(n, distance=keep(s.distance)), q)
        elif n.place is not None and not n.turned and (looks or m._at is not None or aim):
            lean, n = s.lean, aimed(n, s.azimuth)
            if ways is not None:
                n = replace(n, lean=self._leaning(m, own, running, ways, lean, n))
        return n

    def _keeper(self, m):
        """`keep(value)`: the value as it is when `m` starts, from then on."""
        def keep(value):
            if not is_expr(value) or not is_expr(self._at_rest(value)):
                return value  # it moves no more by then
            kept = m._kept.get(id(value))
            if kept is None:
                kept = m._kept[id(value)] = value, ValueTracker(value)
            return kept[1].value
        return keep

    def _at_rest(self, value):
        """`value` with all moves so far done."""
        def leaf(e):
            return self._final.get(id(getattr(e.owner, "node", None))) if e.op == X.Op.Read else None
        return fold(X.replace_leaves([value], leaf)[0]) if is_expr(value) else value

    # -- near straight above ----------------------------------------------------------------------
    def _leaning(self, m, own, running, ways, lean, n: Pose):
        """What is added to the roll as `m` goes to `n`: `lean` as it starts, and on the way what `place.over_the_top` says."""
        (a, b), at = ways, "at" if m._at is not None else "look_at"
        home = self._at_rest(n.home)
        start, end = replace(a, place=a.stands), b
        if running or is_expr(home) or not _numbers(*start.way, a.azimuth, a.elevation, a.lean):
            return n.lean
        if not _numbers(*end.way):
            return self._over_time(end, n, n.lean, lean, own)
        p, q = np.array(start.way), np.array(end.way)
        v = p + (q - p) * np.linspace(0, 1, _STEPS + 1)[:, None]
        far = np.linalg.norm(v, axis=1)
        if far.min() < 1e-3 * far.max():
            from .solids import _refuse

            _refuse(f"camera.animate.set({at}=...): the way there goes straight through what the camera looks at. Move the place in "
                    "two steps, past it, or give `look_at` in the same animation", m.site)
        up = L.over_the_top(v, home, a.up, b.up)
        return 0.0 if up is None else L.lean(X.sampled(X.SampledTable(0, 1, up), own), n.azimuth, n.elevation)

    def _over_time(self, there: Pose, n: Pose, otherwise, lean=None, own=1.0):
        """The same of a place that follows the time, `there` once the camera is on it."""
        if _numbers(*there.way) or is_expr(there.home):
            return otherwise
        times = self.camera._times()
        v = L.over_time(there.way, times, self.camera._animated())
        if v is None or not np.linalg.norm(v, axis=1).all():
            return otherwise
        up = L.over_the_top(v, there.home)
        if up is None:
            there = 0.0
        else:
            last = max(1, int(np.flatnonzero(np.append(True, np.diff(up) != 0))[-1]))
            there = L.lean(X.sampled(X.SampledTable(0, times[last], up[:last + 1]), X.time()), n.azimuth, n.elevation)
        return there if lean is None else add(lean, mul(own, L.sub(there, lean)))


def camera_axes(s: Pose) -> tuple:
    from .camera import _axes

    return _axes(s.azimuth, s.elevation, add(s.roll, s.lean))


def sum_of(by, axes, k):
    """Component `k` of the way `by` (forward, aside, up)."""
    back, right, up = axes
    return add(add(mul(-1.0, mul(back[k], by[0])), mul(right[k], by[1])), mul(up[k], by[2]))


__all__ = ["Course", "Pose", "aimed", "turned"]
