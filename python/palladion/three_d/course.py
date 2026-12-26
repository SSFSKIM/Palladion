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

from . import pace as P
from . import place as L
from .solids import _refuse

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
    mixed: bool = False  # its angles before some move are not what its place gives, but as they were said
    came: object = 0.0  # how far it has come forward (`Camera._coming`)
    said: object = 1.0  # 1 while its angles are what is said, 0 while its place gives them
    north: object = 0.0  # `home` at each moment
    up: tuple | None = None  # what of the world is up in the picture, if that is said in place of a roll
    tilt: object = 0.0  # what its roll still has beside that, on its way there
    seen_x: object = None  # where in the frame it sees what it looks at, if that is said of it at all
    seen_y: object = None
    shifted: tuple = (0.0, 0.0)  # by the lens
    half: float = 4.0  # of the frame's height

    @property
    def back(self) -> tuple:
        ca, sa, ce, se = (L.ratio(f, v) for v in (self.azimuth, self.elevation) for f in (X.cos, X.sin))
        return mul(ce, ca), mul(ce, sa), se

    @property
    def aside(self):
        """How far it is turned aside of what it looks at (`place.beside`); None where that is in the middle."""
        return None if self.seen_x is None else L.beside(L.sub(self.seen_x, self.shifted[0]), L.sub(self.seen_y, self.shifted[1]), self.ahead)

    @property
    def ahead(self):
        return L.ratio(lambda v: self.half / X.tan(0.5 * v), self.fov)

    @property
    def stands(self) -> tuple:
        return self.place or tuple(add(t, mul(self.distance, b)) for t, b in zip(self.target, self.back))

    @property
    def way(self) -> tuple:
        """From what it looks at to where it stands."""
        return tuple(map(L.sub, self.place, self.target))

    @property
    def upright(self):
        """The azimuth that says which way is up."""
        return L.sub(self.azimuth, self.lean if self.elevation >= 0 else -self.lean)


def _numbers(*of) -> bool:
    return not any(map(is_expr, of))


def way_from(s: Pose) -> tuple:
    """From what it looks at to where it stands, also of one that goes round."""
    return s.way if s.place is not None else tuple(mul(s.distance, b) for b in s.back)


def aimed(s: Pose, before=None, way=None, leans=True) -> Pose:
    """`s`, which stands at a place, with its distance and angles from there; `before`: the azimuth it is counted on from;
    `way`: from what it looks at to there, where that is known better than by the two places. Not `leans`: with nothing
    added to its roll."""
    distance, azimuth, elevation = L.seen_from(way or s.way, s.home if before is None else before, s.home)
    if not leans:
        return replace(s, distance=distance, azimuth=azimuth, elevation=elevation, lean=0.0)
    up = L.up_at(azimuth, elevation, s.home)
    return replace(s, distance=distance, azimuth=azimuth, elevation=elevation,
                   lean=0.0 if up is azimuth else L.lean(up, azimuth, elevation))


def _counted_from(s: Pose, by: Pose):
    """The azimuth from which that of its place is counted, of `s`, which goes round: its own, or half a turn on, where its
    elevation went on over the top. `by`: the same in numbers, where they are known."""
    over = not is_expr(by.elevation) and math.cos(by.elevation) < 0
    return add(s.azimuth, math.pi) if over else s.azimuth


def _rolled_from(a: Pose, b: Pose):
    """How far the picture of `a` is rolled from that of `b`, which looks the same way."""
    _, right, _ = camera_axes(a)
    _, level, up = camera_axes(b)
    return L.ratio(X.arctan2, mul(-1.0, L.dot(right, up)), L.dot(right, level))


def turned(s: Pose, q) -> Pose:
    """`s` turned by the four numbers `q`, where it stands."""
    back, azimuth, elevation, roll = L.seen_by_turn(q, s.azimuth, s.home)
    target = tuple(L.sub(p, mul(s.distance, b)) for p, b in zip(s.place, back))
    x, y = (None, None) if s.seen_x is None else s.shifted  # in the middle of what it sees
    return replace(s, target=target, azimuth=azimuth, elevation=elevation, roll=roll, lean=0.0, seen_x=x, seen_y=y, turned=True)


def held_up(s: Pose) -> Pose:
    """`s`, rolled so that what is said to be up is, as near as the way it looks allows; straight along that, the azimuth says it."""
    back, right, up = camera_axes(replace(s, roll=0.0, lean=0.0))
    a, b = L.dot(s.up, right), L.dot(s.up, up)
    roll = L.ratio(X.arctan2, a, b)
    if (aside := s.aside) is not None:  # the horizon that is level goes by this, in place of the scene's
        roll = add(roll, L.sub(L.level(None, aside[0], (L.dot(s.up, back), X.sqrt(a * a + b * b))), L.level(s.elevation, aside[0])))
    return replace(s, roll=add(roll, s.tilt), lean=0.0)


class Course:
    """`first`, then each of `moves`, in the order they start (`order`, None where each is over before the next)."""

    def __init__(self, camera, first: Pose, moves: list, order, leans=True):
        self.camera, self.first, self.moves, self.order = camera, first, moves, order
        # Whether what is added to its roll near straight above is worked out here: `above` says then that it may come there.
        # Else the build finds it (cpp/eval upright.h), from what this says of the camera.
        self.leans, self.above = leans, False

    # -- where it is after all of them ---------------------------------------------------------
    def settled(self) -> Pose:
        s = self.first
        for m in self.moves:
            s = self._step(s, m, float(m.rate_func(1.0)))
        return s

    # -- at each moment --------------------------------------------------------------------------
    def poses(self) -> Pose:
        s = rest = self.first
        if not self.leans:
            s = rest = replace(s, lean=0.0)
        elif s.place is not None and not s.turned and s.up is None:
            s = replace(s, lean=self._over_time(rest, s, rest.lean))
            self._note(s.lean)
        self._final = {}  # by the node of a share: what it ends at
        for i, m in enumerate(self.moves):
            running = [] if self.order is None else [k for k in self.moves[:i] if not self.order.before(k, m)]
            own = m._share("pose")
            there = self._step(rest, m, 1.0, guess=True)
            s = self._step(s, m, own, running, (rest, there))
            rest = self._step(rest, m, float(m.rate_func(1.0)), guess=True)
            self._final[id(m._shares["pose"].node)] = float(m.rate_func(1.0))
        return s

    def _step(self, s: Pose, m, own, running=(), ways=None, guess=False) -> Pose:
        """What the move `m`, `own` of it done, makes of `s`. `ways`: where it goes from and to, where `own` is a share.
        `guess`: a value that follows the time is let go of as it is when the script has `m` start."""
        camera, was = self.camera, s
        keep = self._keeper(m, running) if ways is not None else (lambda v: self._guessed(v, m)) if guess else (lambda v: v)

        def own_part(t):
            """What the move is given of the camera itself: as it is when it starts."""
            if t in camera._target:
                return keep(was.target[camera._target.index(t)])
            if t is camera._leans and not self.leans:
                return keep(settled(was))
            name = "lean" if t is camera._leans else next((n for n, x in camera._values.items() if x is t), None)
            return t.value if name is None else keep(getattr(was, name))

        def given(value):
            return m._filled(value, own_part)

        ends = {n: (given(end), by) for n, t in camera._values.items() if t in m._ends for end, by in [m._ends[t]]}
        looks = [(given(end), by) for end, by in (m._ends[t] for t in camera._target)] if camera._target[0] in m._ends else None
        to_place, to_turn, to_up = (v and tuple(map(given, v)) for v in (m._to_place, m._to_turn, m._to_up))
        to_home, goes = None if m._to_home is None else given(m._to_home), m._by and tuple(map(given, m._by))

        def go(value, given, times=None, share=own):
            """`times`: of what goes with a distance that goes by ratio, the logarithm of that."""
            end, by = given
            if by:
                return add(value, mul(own, end))
            then = m._when_it_ends(value, running) if running else value
            left = 0.0 if then is value else L.sub(value, then)
            way = add(then, mul(share, L.sub(end, then))) if times is None else add(
                end, mul(L.left_by_ratio(own, times), L.sub(then, end)))
            return add(way, left)

        round_it, aim = any(n in ends for n in _ANGLES), False
        if s.turned and to_turn is None and (looks or round_it or to_up or "roll" in ends or "seen_x" in ends):  # it is let go of
            if any(k._to_turn is not None for k in running):
                _refuse("camera: this goes on while another animation turns the camera by data (`turn=...`), which says which way it "
                        "looks and which way is up. Play them one after the other", m.site)
            roll = keep(s.roll)
            if "roll" in ends and not ends["roll"][1]:  # the shorter way round
                roll = add(ends["roll"][0], L.wrapped(L.sub(roll, ends["roll"][0])))
            s = replace(s, turned=False, roll=roll, target=s.target if looks else tuple(map(keep, s.target)))
            aim = True
        elif s.up is not None and "roll" in ends:  # so is that
            roll = keep(s.roll)
            if not ends["roll"][1]:
                roll = add(ends["roll"][0], L.wrapped(L.sub(roll, ends["roll"][0])))
            s = replace(s, up=None, tilt=0.0, roll=roll)
            aim = True
        if s.place is not None and round_it:
            there = {n: keep(getattr(s, n)) for n in _ANGLES}
            s, aim = replace(s, place=None, lean=keep(s.lean), home=keep(s.home), **there), False
        n, before = s, s.azimuth
        back = s.back if (aside := s.aside) is None else L.turned_aside(camera_axes(s), aside)[0]  # the way it looks
        nearer = 1.0 if aside is None else L.dot(back, s.back)
        if s.place is None and (to_place is not None or to_turn is not None):
            before = _counted_from(s, s if ways is None else ways[0])
        if goes:
            axes = camera_axes(s if self.leans else replace(s, lean=settled(s)))
            axes = axes if aside is None else L.turned_aside(axes, aside)
            way = [mul(own, sum_of(goes, axes, k)) for k in range(3)]
            n = replace(n, target=tuple(map(add, n.target, way)), place=n.place and tuple(map(add, n.place, way)),
                        came=add(n.came, mul(own, goes[0])))
        times = None
        if "distance" in ends:
            first = m._when_it_ends(s.distance, running) if running else s.distance
            times = L.nearing(first, ends["distance"][0])
        elif to_place is not None and m._way is None:
            to = tuple(map(L.sub, to_place, [end for end, _ in looks] if looks else s.target))
            near, away = (L.ratio(X.sqrt, L.dot(v, v)) for v in (to, way_from(s)))
            if not is_expr(near) and near < 1e-12 * max(1.0, *(abs(v) for v in map(fold, to_place) if not is_expr(v)), 0.0):
                _refuse("camera.animate.set(at=...): this is the point that the camera looks at, and from there it can't. Stop before "
                        "it, or give `look_at` in the same animation", m.site)
            times = L.nearing(away, near)
        if looks:
            share = own
            if n.place is not None and to_place is None:  # one that stays turns, and evenly, however far the one is and the other
                share = L.turning(own, *(L.ratio(X.sqrt, L.dot(v, v)) for v in (
                    tuple(map(L.sub, to, n.place)) for to in (n.target, [end for end, _ in looks]))))
            n = replace(n, target=tuple(go(t, end, times, share) for t, end in zip(s.target, looks)))
            if s.place is None and to_place is None:
                n = replace(n, came=L.sub(n.came, L.dot(tuple(map(L.sub, n.target, s.target)), back)))
        if to_place is not None or to_turn is not None:
            if s.place is None:
                n = replace(n, place=s.stands, home=keep(s.azimuth) if to_home is None else to_home)
            elif to_home is not None:
                n = replace(n, home=to_home)
        if to_place is not None:
            if m._way is None:
                n = replace(n, place=tuple(go(p, (end, False), times) for p, end in zip(n.place, to_place)))
            else:
                along = self._even(m, s, looks)
                at = np.linspace(0, 1, len(along))
                there = tuple(X.sampled(X.SampledTable(0, 1, along), own, k) for k in range(3)) if is_expr(own) else tuple(
                    float(np.interp(own, at, along[:, k])) for k in range(3))
                n = replace(n, place=there if ways is None else tuple(X.where(X.eq(own, 0.0), p, v) for p, v in zip(n.place, there)))
            by = tuple(map(L.sub, n.place, s.stands))
            n = replace(n, came=L.sub(n.came, L.dot(by, back)))
            if s.turned:
                n = replace(n, target=tuple(map(add, n.target, by)))
        if round_it:
            for name in _ANGLES:
                if name in ends and name != "distance":
                    n = replace(n, **{name: go(getattr(s, name), ends[name])})
            if times is not None:
                left = 0.0 if first is s.distance else L.sub(s.distance, first)
                n = replace(n, distance=add(L.from_by_ratio(first, ends["distance"][0], times, own), left))
            n = replace(n, came=L.sub(n.came, mul(nearer, L.sub(n.distance, s.distance))))
            if "azimuth" in ends or "elevation" in ends:
                n = replace(n, lean=mul(L.wrapped(s.lean), L.sub(1.0, own)), home=n.azimuth)
        for name in ("fov", "roll", "seen_x", "seen_y"):
            if name in ends:
                n = replace(n, **{name: go(getattr(n, name), ends[name])})
        if to_turn is not None:
            # From its turn as that is when this starts: between two that both go on, the shorter way may be another at any moment.
            now = keep(s.azimuth), keep(s.elevation), keep(add(s.roll, s.lean))
            q = L.between_turns(L.quaternion(*now, aside and tuple(map(keep, aside))), to_turn, own)
            n = turned(replace(n, distance=keep(s.distance), azimuth=before), q)
        elif n.place is not None and not n.turned and (looks or to_place is not None or aim):
            still = aimed(replace(n, place=s.stands, target=s.target), before, leans=self.leans)
            others = [k for k in running if any(k._moves(t) for t in (*camera._target, *(camera._values[x] for x in _ANGLES)))]
            way = None
            if to_place is not None and m._way is None and not others:  # as itself: of a near end what is left of two far places is nothing
                a, left = way_from(s), L.left_by_ratio(own, times)
                way = tuple(add(q, mul(left, L.sub(p, q))) for p, q in zip(a, to))
            n, first = aimed(n, before, way, self.leans), still.lean
            if ways is not None and self.leans and s.up is None and to_up is None:
                n, first = self._leaning(m, own, others, ways, n, still)
                self._note(n.lean, first)
            # What it leans by for another reason than where it stands.
            more = 0.0 if not self.leans else _rolled_from(s, replace(still, lean=first)) if s.mixed or s.place is None else L.wrapped(L.sub(s.lean, first))
            more = more if others else keep(more)  # that of the way's first moment: where it began may go on, over the top too
            if is_expr(more) or more:
                n = replace(n, lean=add(n.lean, mul(more, L.sub(1.0, own))))
        if to_turn is not None:
            n = replace(n, up=None, tilt=0.0)
        elif to_up is not None:  # from how it is turned as this starts
            level = held_up(replace(s, up=to_up, tilt=0.0)).roll
            off = keep(L.wrapped(L.sub(add(s.roll, s.lean if self.leans else settled(s)), level)))
            n = replace(n, up=to_up, tilt=mul(off, L.sub(1.0, own)))
        if n.up is not None:
            n = held_up(n)
        if ways is not None and not self.leans:
            n = replace(n, said=0.0 if n.place is not None and not n.turned and n.up is None else 1.0, north=n.home)
            for name in ("said", "north"):
                was, now = getattr(s, name), getattr(n, name)
                if was is not now and (is_expr(was) or is_expr(now) or was != now):
                    n = replace(n, **{name: X.where(X.eq(own, 0.0), was, now)})
        if ways is not None and to_up is not None and n.place is None:
            for name in ("lean", "roll"):
                n = replace(n, **{name: X.where(X.eq(own, 0.0), getattr(s, name), getattr(n, name))})
        if ways is not None and n.place is not None:  # until it starts, what is the way before it
            mixed = s.mixed or s.place is None or to_turn is not None
            n = replace(n, mixed=mixed)
            for name in ("lean", "azimuth", "elevation", "roll", *(("seen_x", "seen_y") if to_turn is not None else ())) if mixed else ("lean", "roll") if to_up is not None else ("lean",):  # no lean where the build finds it
                was, now = getattr(s, name), getattr(n, name)
                same = was is now or not is_expr(now) and not is_expr(was) and was == now
                if not same and (is_expr(was) or name in ("lean", "roll")):
                    n = replace(n, **{name: X.where(X.eq(own, 0.0), was, now)})
        return n

    def _note(self, *leans) -> None:
        self.above = self.above or any(is_expr(v) or v != 0 for v in leans)

    def _guessed(self, value, m):
        found = L.over_time([value], np.array([self.camera._when(m)[0]]), self.camera._animated()) if is_expr(value) else None
        return value if found is None else float(found[0, 0])

    def _keeper(self, m, running=()):
        """`keep(value)`: the value as it is when `m` starts, while `running` may go on, from then on."""
        going = {id(k._shares["pose"].node) for k in running}

        def keep(value):
            if not is_expr(value) or not is_expr(self._at_rest(value, going)):
                return value  # it moves no more by then
            kept = m._kept.get(id(value))
            if kept is None:
                kept = m._kept[id(value)] = value, ValueTracker(value)
            return kept[1].value
        return keep

    def _at_rest(self, value, going=frozenset()):
        """`value` with all moves so far done, but those whose shares are the nodes `going`."""
        def leaf(e):
            node = id(getattr(e.owner, "node", None)) if e.op == X.Op.Read else None
            return None if node in going else self._final.get(node)
        return fold(X.replace_leaves([value], leaf)[0]) if is_expr(value) else value

    # -- near straight above ----------------------------------------------------------------------
    def _leaning(self, m, own, running, ways, n: Pose, still: Pose) -> tuple:
        """`n`, on the way of `m`, with what is added to its roll there, as `place.over_the_top` has it where the way is known;
        and what that is as the way begins, in `still`, where it stands when it goes no way."""
        start, end = ways
        home = end.home
        if m.run_time == 0:  # a cut has no way
            if _numbers(*end.way) and not np.linalg.norm(end.way) > 0:
                _refuse("camera: this has the camera stand at the point that it looks at. Set `look_at` to another, or stand elsewhere", m.site)
            return replace(n, lean=self._over_time(end, n, n.lean)), still.lean
        if is_expr(home) or running:
            return n, still.lean
        start = replace(start, place=start.stands, home=home)
        if not _numbers(*start.way, *end.way):
            return self._onto(m, own, start, end, home, n, still)
        start = aimed(start)
        share = np.linspace(0, 1, _STEPS + 1)
        v = self._way(m, np.array(start.way), np.array(end.way), share) if m._way is None else self._walked(m, share, start, end)
        far = np.linalg.norm(v, axis=1)
        if far.min() < 1e-3 * min(far[0], far[-1]):
            _refuse(f"camera.animate.set({'at' if m._to_place is not None else 'look_at'}=...): the way there goes straight through what "
                    "the camera looks at. Move it in two steps, past that, or give `at` and `look_at` in the same animation", m.site)
        up = L.over_the_top(v, home, start.upright, end.upright)
        if up is None:
            return replace(n, lean=0.0), 0.0
        lean = L.lean(X.sampled(X.SampledTable(0, 1, up), own), n.azimuth, n.elevation)
        return replace(n, lean=lean), L.lean(float(up[0]), still.azimuth, still.elevation)

    def _way(self, m, a: np.ndarray, b: np.ndarray, share: np.ndarray) -> np.ndarray:
        """The way of `m` from `a` to `b`, numbers or n of them, at each `share` of it."""
        far = [np.broadcast_to(np.linalg.norm(x, axis=-1), share.shape) for x in (a, b)]
        if m._to_place is None:  # it stays and turns (`place.turning`)
            whole = share * far[0] + (1 - share) * far[1]
            return a + (b - a) * np.where(whole > 0, share * far[0] / np.where(whole > 0, whole, 1.0), share)[:, None]
        times = np.log(np.maximum(far[1], 1e-3 * far[0] if b.ndim > 1 else 0.0) / np.maximum(far[0], 1e-300))
        same = np.abs(times) < 1e-6
        left = np.where(same, 1 - share, (np.exp(times) - np.exp(share * times)) / np.where(same, 1.0, np.expm1(times)))
        return b + left[:, None] * (a - b)

    def _even(self, m, s: Pose, looks) -> np.ndarray:
        """The places of the way that `m` goes along, evenly for the eye, from `s`, where it starts."""
        played = any(it is m for it in self.camera._own_moves())
        if m._evened is not None and m._evened[0] == played:
            return m._evened[1]
        share = np.linspace(0, 1, 65)
        ends = [*s.target, s.fov, *([end for end, _ in looks] if looks else s.target)]
        begins, lasts = self.camera._when(m) if played and not _numbers(*ends) else (self.camera._now(), 0.0)
        found = L.over_time(ends, begins + lasts * share, self.camera._animated())
        target = None
        if found is not None:
            done = np.maximum.accumulate([float(m.rate_func(p)) for p in share.tolist()])  # what moves of itself goes by the time
            a, b = (np.stack([np.interp(share, done, v) for v in found[:, k:k + 3].T], 1) for k in (0, 4))
            target = a + (b - a) * share[:, None]
        points = P.points_of(m._way, lambda says: _refuse(says, m.site))
        along = P.evenly(points, target, 1.0 if found is None else float(found[0, 3]))
        if along is None:
            _refuse("MoveAlongPath(camera, way): the way goes through what the camera looks at, and from there it can't. Lead it past "
                    "that, or have the camera look elsewhere", m.site)
        m._evened = played, along
        return along

    def _walked(self, m, share: np.ndarray, start: Pose, end: Pose, times=None) -> np.ndarray | None:
        """From what the camera looks at to it, at each `share` of the way that `m` goes along."""
        along, moved = m._evened[1], self.camera._animated()
        a, b = (L.over_time(p.target, np.zeros(len(share)) if times is None else times, moved) for p in (start, end))
        at = np.linspace(0, 1, len(along))
        return None if a is None or b is None else np.stack([np.interp(share, at, along[:, k]) for k in range(3)], 1) - a - (b - a) * share[:, None]

    def _onto(self, m, own, start: Pose, end: Pose, home: float, n: Pose, still: Pose) -> tuple:
        """The same on the way from or to a place that follows the time: as far as the script tells when `m` is, and its last
        tenth goes over into what the place it ends at has by itself."""
        begins, lasts = self.camera._when(m)
        done = np.linspace(0, 1, _STEPS + 1)
        times, moved = begins + lasts * done, self.camera._animated()
        a, b = (L.over_time(p.way, times, moved) for p in (start, end))
        there, lean, first = self._over_time(end, n, n.lean), n.lean, still.lean
        if a is not None and b is not None:
            share = np.array([float(m.rate_func(p)) for p in done.tolist()])
            v = self._way(m, a, b, share) if m._way is None else self._walked(m, share, start, end, times)
            if v is not None and np.linalg.norm(v, axis=1).all():
                up = L.over_the_top(v, home, self._up_then(start, times[0], a[0], home), self._up_then(end, times[-1], b[-1], home))
                lean = first = 0.0
                if up is not None:
                    first = L.lean(float(up[0]), still.azimuth, still.elevation)
                    lean = L.lean(X.sampled(X.SampledTable(0, 1, up), m._share("progress")), n.azimuth, n.elevation)
        return replace(n, lean=add(lean, mul(X.smoothstep(own, over=(0.9, 1.0)), L.wrapped(L.sub(there, lean))))), first

    def _up_then(self, there: Pose, when: float, way, home: float) -> float:
        """The azimuth that says which way is up at the moment `when` in what stands `there`, then `way` from what it looks at."""
        over = None if _numbers(*there.way) or is_expr(there.home) else self._up_over_time(there)
        return float(np.interp(when, *over)) if over is not None else aimed(
            replace(there, place=tuple(way.tolist()), target=(0.0, 0.0, 0.0), home=home)).upright

    def _over_time(self, there: Pose, n: Pose, otherwise):
        """The same of a place that follows the time, `there` once the camera is on it."""
        if _numbers(*there.way) or is_expr(there.home):
            return otherwise
        found = self._up_over_time(there, unknown=())
        if not found:
            return otherwise if found == () else 0.0
        times, up = found
        last = max(1, int(np.flatnonzero(np.append(True, np.diff(up) != 0))[-1]))
        return L.lean(X.sampled(X.SampledTable(0, times[last], up[:last + 1]), X.time()), n.azimuth, n.elevation)

    def _up_over_time(self, there: Pose, unknown=None):
        """(the moments of the film, the azimuth that says which way is up at each), None where that is the place's own, and
        `unknown` where the place is known only as the film plays."""
        times = self.camera._times()
        v = L.over_time(there.way, times, self.camera._animated())
        if v is None or not np.linalg.norm(v, axis=1).all():
            return unknown
        up = L.over_the_top(v, there.home)
        return None if up is None else (times, up)


def settled(s: Pose):
    """What is added to the roll of `s` as it stands (`place.up_at`): nothing where its angles are what is said."""
    if not is_expr(s.said) and s.said == 1:
        return 0.0
    return mul(L.sub(1.0, s.said), L.lean(L.up_at(s.azimuth, s.elevation, s.north), s.azimuth, s.elevation))


def camera_axes(s: Pose) -> tuple:
    from .camera import _axes

    return _axes(s.azimuth, s.elevation, add(s.roll, s.lean))


def sum_of(by, axes, k):
    """Component `k` of the way `by` (forward, aside, up)."""
    back, right, up = axes
    return add(add(mul(-1.0, mul(back[k], by[0])), mul(right[k], by[1])), mul(up[k], by[2]))


__all__ = ["Course", "Pose", "aimed", "held_up", "turned"]
