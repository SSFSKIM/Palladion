"""Where a hand, a foot or a mark is, as poses say it: `{"right hand": {"at": (2, 1)}}` a place of the scene, `{"at": "left hip"}` a point
of the figure itself, `{"at": boy["right hand"]}` one of another figure, on which it stays, `{"at": cup.live.get_center()}` what moves by
itself, `{"at": None}` where its limb has it; `by=` a way beside it.

In a pose these are controls like a joint's turn: "reach", how much it is at a place; "at x" and "at y", the place of the scene; and for
each point it is on, `Follow`ed or named, how much it is on that (`("on", point)`) and how far beside it (`("by x", point)`). Of a hand (`hands`)
"way" is where it points and "points" by how much, "seen" that this is told as it is seen, of a figure that turns (`picture`), ("turns", a way of the scene) by how much it goes on turning with that, ("with", part) what of it is there, ("round", thing) by how much it is closed
round something that it does not carry and "stays" whether only for as long as it is there, "lies" where in its drawing that has it, "elbow" which way its elbow goes, as a pose says it, and "side" and "sided" on which side of the arm that then is, and "bent" by how much the arm goes by the angles of its two bones, "bent up" and "bent on", the second "bent long" of its length (`elbows`), ("tip", a place on what it holds) that this is put there, and "aims" the way that
place then looks; and, said by an act and by no pose, "has", by how much not the hand but the thing it holds goes to a place, "tip x" and "tip y" how far
from the thing's middle what goes there is, and "level", by how much it is held as it took that. A control that shows nothing, the place while the hand is on a hip, has no way to go: it is where it is next needed as that begins (`through`)."""

from __future__ import annotations

from functools import reduce
from typing import Callable, Mapping

import numpy as np

from palladion import expr as X

from .skeleton import Reach

#: What a foot is on that stands where the figure does, whatever its body does (`("on", GROUND)`): beside the place from which the figure was drawn.
GROUND = "the ground it stands on"
#: A foot that goes farther over the ground than this share of the figure's size, in longer than a moment, in seconds, takes a step, and lifts by so much of how far it goes.
STEPS, MOMENT, LIFT = .02, .3, .16
#: How long after a moment a control that shows nothing then is where it is needed next, in seconds.
AT_ONCE = 1e-4
#: The controls of a place that have a name alone, and those that are of a point or a part.
ALONE, OF = ("reach", "at x", "at y", "soft", "has", "tip x", "tip y", "level", "points", "way", "seen", "aims", "lies", "stays", "elbow", "side", "sided", "bent", "bent up", "bent on", "bent long"), ("on", "by x", "by y", "has", "with", "tip", "round", "turns")
#: Those that say by how much something else counts.
AMOUNTS = ("reach", "has", "tip x", "tip y", "level", "points", "seen", "lies", "stays", "sided", "bent", "on", "with", "tip", "round", "turns")
#: The controls of a part that rests on something (`against`), all of them by how much something counts: how much it does, how hard it is pressed, how much it works, how much it rubs and whether that goes along with it; and
#: `("against", thing)`, on which.
RESTS = ("rests", "press", "pushes", "rubs", "moves")
#: How long what changes at once takes to: it is there at its moment.
STEP = 1e-3


class Follow:
    """A point that a hand goes to and stays on: two values that change. Poses that say the same values mean the same point."""

    def __init__(self, x, y):
        self.point = x, y
        self._by = tuple(id(v) if isinstance(v, X.Expr) else float(v) for v in self.point)  # there is one object of an expression

    @property
    def still(self) -> bool:
        """A place of the scene, that nothing moves."""
        return not any(isinstance(v, X.Expr) for v in self.point)

    def __eq__(self, other) -> bool:
        return isinstance(other, Follow) and other._by == self._by

    def __hash__(self) -> int:
        return hash(self._by)

    def __repr__(self) -> str:
        return "({:g}, {:g})".format(*self.point) if self.still else "a point that moves"


class Against:
    """What a part rests on: an object, or a joint of another figure. `side`: which of the sides of it that the part has come to in the film (`against.Rests._sides_come_to`), counted as they came."""

    def __init__(self, of, side: int = 0):
        self.of, self.side = of.__dict__.get("_real", of), side

    def __eq__(self, other) -> bool:
        return isinstance(other, Against) and other.of is self.of and other.side == self.side

    def __hash__(self) -> int:
        return hash((id(self.of), self.side))

    def __repr__(self) -> str:
        return repr(self.of)


def is_place(what) -> bool:
    """Whether a control says where something is; `soft` how near to straight the limb comes that goes there (`Reach`)."""
    return what in ALONE or isinstance(what, tuple) and what[0] in OF


def is_rest(what) -> bool:
    """Whether a control says what a part of a drawn figure rests on. A solid one's `("against", goal)` is a weight by itself, which nothing goes with (`figures/leaning.py`)."""
    return what in RESTS or isinstance(what, tuple) and what[0] == "against" and isinstance(what[1], Against)


def is_amount(what) -> bool:
    """Whether a control of a place is by how much something counts, and no way that anything goes."""
    return is_rest(what) or (what if isinstance(what, str) else what[0]) in AMOUNTS


def target(at, own: Callable):
    """What a pose's `at` means: a point of the posed figure by its name, or a `Follow`, of a place of the scene too. An object is followed wherever
    it goes."""
    from palladion.mobject.handle import Mobject
    from palladion.mobject.values import as_point, fold

    from .points import Place

    if isinstance(at, Place):
        at = at.name if own(at) else at.rig._itself._gone_to(at)
    if isinstance(at, str):
        return at
    if isinstance(at, Mobject):
        at = at.__dict__.get("_real", at)  # the object, not a chain's view of it, which is read as the chain begins
        at = at.live.get_center()
    else:
        at = as_point(at, "at")
    return Follow(*(fold(k) for k in at[:2]))


def told(name: str, at, by, own: Callable) -> dict:
    """The controls that a pose's `{"at": at, "by": by}` says of `name`; `own(point)`: whether a point is the posed figure's, which its poses
    know by its name."""
    from palladion.mobject.values import as_point, fold

    def plain(v, what: str) -> list[float]:
        p = [fold(k) for k in as_point(v, what)[:2]]
        if any(isinstance(k, X.Expr) for k in p):
            raise TypeError(f"{name!r}: `by` is how far beside it is, two plain numbers, not a value that changes")
        return [float(k) for k in p]

    if at is None:
        return {(name, "reach"): 0.0}
    dx, dy = (0.0, 0.0) if by is None else plain(by, "by")
    at = target(at, own)
    if isinstance(at, Follow) and at.still:
        return {(name, "reach"): 1.0, (name, "at x"): float(at.point[0]) + dx, (name, "at y"): float(at.point[1]) + dy}
    return {(name, "reach"): 1.0, (name, ("on", at)): 1.0, (name, ("by x", at)): dx, (name, ("by y", at)): dy}


def through(keys: Mapping[float, Mapping], start: Mapping) -> tuple[dict, dict, dict]:
    """Poses at their seconds and the one before them, each saying of a hand it moves all that says where that is: what the poses leave
    out as it was before, and what shows nothing as it is next needed. With these the controls that go at once, and where to:
    `{control: {seconds: value}}`."""
    keys, start, jumps = {t: dict(p) for t, p in sorted(keys.items())}, dict(start), {}

    def goes_through(name: str, much: str, whats: list, one: str, shows: Callable, says_which: Callable) -> None:
        """What says where a hand is, or on what a part rests, by so `much`: `one` of the things there are of a kind, and what goes with each. A pose that `says_which` is on no other."""
        rows = [start, *(p for p in keys.values() if (name, much) in p)]
        for before, p in zip(rows, rows[1:]):
            says = any((name, w) in p for w in whats if says_which(w))
            for w in whats:
                if (name, w) not in p:
                    p[name, w] = 0.0 if says and w[0] == one else before.get((name, w), 0.0)
        for w in whats:
            start.setdefault((name, w), 0.0)
        start.setdefault((name, much), 0.0)
        for before, p in zip(rows, rows[1:]):  # one that is let go of goes from where it is, whatever the pose, all of the rest maybe, says of its place
            for w in whats if not p[name, much] and before[name, much] else ():
                p[name, w] = before[name, w]
        times = {id(p): t for t, p in keys.items()}
        for p, after in zip(rows[-2::-1], rows[:0:-1]):  # from the last, so that what shows nothing for long is where it is needed at the end
            for w in whats:
                if p[name, w] != after[name, w] and not shows(p, w):
                    if p is start:
                        start[name, w] = after[name, w]
                    else:
                        jumps.setdefault((name, w), {})[times[id(p)]] = after[name, w]

    for name in dict.fromkeys(c[0] for p in keys.values() for c in p if is_rest(c[1])):
        on = dict.fromkeys(c[1] for p in (start, *keys.values()) for c in p if c[0] == name and isinstance(c[1], tuple) and c[1][0] == "against")
        whats, rests = [*on, *RESTS[1:]], start.get((name, "rests"), 0.0)
        for p in keys.values():  # what goes along is said with what the part is against
            if any((name, w) in p for w in on) and any((name, "moves") in q for q in (start, *keys.values())):
                p.setdefault((name, "moves"), 0.0)
        for p in keys.values():  # one that says only how hard it is pressed leaves it where it is
            if any((name, w) in p for w in whats):
                p.setdefault((name, "rests"), rests)
            rests = p.get((name, "rests"), rests)
        goes_through(name, "rests", whats, "against", lambda p, w, name=name: p[name, "rests"] > 0, lambda w: w[0] == "against")
    for name in dict.fromkeys(c[0] for p in keys.values() for c in p if c[1] == "reach"):
        points = list(dict.fromkeys(c[1][1] for p in (start, *keys.values()) for c in p if c[0] == name and isinstance(c[1], tuple) and c[1][0] == "on"))
        has = any(c[0] == name and (c[1] == "has" or c[1][0] == "has") for p in keys.values() for c in p)
        rows = [start, *(p for p in keys.values() if (name, "reach") in p)]
        if any((name, "soft") in p for p in rows):
            for p in rows:
                p.setdefault((name, "soft"), Reach.soft)

        def shows(p, w, name=name, points=points) -> bool:
            on = sum(p[name, ("on", k)] for k in points)
            return p[name, "reach"] > 0 and (w[0] == "on" or (on < 1 - 1e-9 if isinstance(w, str) else p[name, ("on", w[1])] > 0))

        goes_through(name, "reach", ["at x", "at y", *["has"] * has, *((k, on) for on in points for k in ("on", "by x", "by y", *["has"] * has))], "on", shows, lambda w: True)
    return keys, start, jumps


class Share:
    """The way of how much a hand is on one of several points: `own`, of what `all` come to, each other point's and the plain place's
    among them. Each goes from pose to pose by itself, and between two poses they would come to more or less than 1."""

    def __init__(self, own, all):  # noqa: A002
        self.own, self.all = own, all
        self.times, self.values, self.first = own.times, own.values, own.first

    def __call__(self, t):
        return self.own(t) / sum(w(t) for w in self.all)


def shared(ways: dict) -> dict:
    """The ways of how much hands are on points, `{(name, ("on", point)): way}`, with what they come to made 1 wherever it is not."""
    from .pose import Way, _slopes

    out = dict(ways)
    for name in dict.fromkeys(c[0] for c in ways):
        them = {c: w for c, w in ways.items() if c[0] == name}
        t = np.unique(np.concatenate([w.times for w in them.values()]))
        rest = 1 - sum(w(t) for w in them.values())  # what the plain place has
        them[None] = Way(t, rest, _slopes(t, rest))
        fine = np.unique(np.concatenate([t[:-1] + np.diff(t) * u for u in np.linspace(0, 1, 17)]))
        if len(fine) and np.abs(sum(w(fine) for w in them.values()) - 1).max() > 1e-9:
            out.update({c: Share(w, tuple(them.values())) for c, w in them.items() if c is not None})
    return out


#: How far an arc goes from the straight way at most, as a share of that: from one side of the shoulder to the other a hand
#: passes before the chest, and not over the head.
SAG = .2


class Round:
    """The way of a hand's place, one of its two numbers: between two places it goes in an arc round the shoulder, as an arm does, by
    `arc`; at 0 straight. `x` and `y`: the two numbers' own ways. `rests`: the moments until which it stands though no two poses say so."""

    def __init__(self, x, y, about, arc: float, which: int, rests=()):
        from .pose import Way, _slopes

        self.own, self.about, self.which = (x, y), np.asarray(about, float), which
        self.times, self.values, self.first = (getattr(self.own[which], n) for n in ("times", "values", "first"))
        p = np.stack([x.values, y.values], 1) - self.about
        far, turn = np.hypot(*p.T), np.unwrap(np.arctan2(p[:, 1], p[:, 0]))
        self.round = [Way(self.times, v, _slopes(self.times, v)) for v in (far, turn)]
        # How much of the way round the shoulder it takes, at each moment that has a place.
        t = self.times[:-1, None] + np.diff(self.times)[:, None] * np.linspace(0, 1, 17)
        off = np.hypot(*(self._round(t, k) - self.own[k](t) for k in (0, 1))).max(1)
        go = np.hypot(*np.diff(p, axis=0).T)
        much = np.minimum(1.0, SAG * go / np.maximum(off, 1e-12))
        much[(go < 1e-9) & np.array([t in rests for t in self.times[1:].tolist()], bool)] = 1.0  # between two ways, which are whole
        self.much = float(arc) * np.minimum(np.r_[much, 1.0], np.r_[1.0, much])

    def __call__(self, t):
        straight = self.own[self.which](t)
        return straight + np.interp(t, self.times, self.much) * (self._round(t, self.which) - straight)

    def _round(self, t, which: int):
        far, turn = (w(t) for w in self.round)
        return self.about[which] + far * (np.sin(turn) if which else np.cos(turn))


class Step:
    """The way of a control of a foot that is put down elsewhere on the ground: it goes there in a step and doesn't slide. `spans`: of each step from when until when the way to
    the next pose takes, from which share of that until which it is its turn, and how high it lifts what says how high the foot is."""

    def __init__(self, own, spans):
        self.own, self.spans = own, spans
        #: Whether it goes anywhere though it is as it was at every pose: up, and down again.
        self.lifts = any(high for *_, high in spans)
        self.times, self.values, self.first = own.times, own.values, own.first

    def __call__(self, t):
        t = np.asarray(t, float)
        when, up = t, np.zeros_like(t)
        for begins, ends, a, b, high in self.spans:
            v = np.clip(((t - begins) / (ends - begins) - a) / (b - a), 0, 1)
            when = np.where((t > begins) & (t < ends), begins + v * (ends - begins), when)
            up = up + high * np.sin(np.pi * v) ** 2
        return self.own(when) + up


def stepping(out: dict, s, arc: float) -> dict:
    """The ways of the feet that stand elsewhere in the next pose of an act (`GROUND`), `s` the figure's skeleton: each lifts, by how far it goes, and of two that go at one time one
    waits for the other. What is over in less than a moment slides: a fall."""
    size = float(np.ptp(list(s.rest.values()), axis=0).max())
    goes = {}
    for foot in dict.fromkeys(c[0] for c in out if c[1] == ("on", GROUND)):
        ways = [out.get((foot, what)) for what in ("reach", ("on", GROUND), ("by x", GROUND), ("by y", GROUND))]
        if any(w is None for w in ways):
            continue
        times = reduce(np.union1d, (w.times for w in ways))
        much = np.clip(ways[0](times) * ways[1](times), 0, 1)
        x = s.rest[foot][0] + much * (ways[2](times) - s.rest[foot][0])
        goes[foot] = {(float(a), float(b)): float(d) for a, b, d in zip(times, times[1:], np.diff(x)) if abs(d) > STEPS * size and b - a > MOMENT}
    new = {}
    for foot, steps in goes.items():
        side, _, name = foot.partition(" ")
        other = goes.get(f"{ {'left': 'right', 'right': 'left'}.get(side)} {name}", {})
        spans = []
        for (a, b), far in steps.items():
            with_it = next((d for (c, e), d in other.items() if min(b, e) - max(a, c) > .5 * (b - a)), None)
            if with_it is None:
                turn = 0.0, 1.0
            else:  # the one that has farther to go is behind
                turn = (0.0, .58) if (abs(far), side == "left") > (abs(with_it), side != "left") else (.42, 1.0)
            spans.append((a, b, *turn, float(arc) * min(LIFT * abs(far), .06 * size)))
        for c in [c for c in out if c[0] == foot and (is_place(c[1]) or c[1] == "turn")] if spans else ():
            new[c] = Step(out[c], [sp if c[1] == ("by y", GROUND) else (*sp[:4], 0.0) for sp in spans])
    return out | new


__all__ = ["Follow", "is_amount", "is_place", "stepping", "shared", "target", "through", "told"]
